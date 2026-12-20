#include "DSP/EqProcessor.h"

#include "DSP/Core/Denormals.h"
#include "DSP/Filters/BiquadDesign.h"

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kSnapDb = 1.0e-7;
    constexpr double kSnapLog = 1.0e-9;
    constexpr double kGainTauS = 0.010;
    constexpr double kBypassFadeS = 0.020;
} // namespace

//==================================================================================================
void EqProcessor::Chain::configure (const StructureKey& k, const BandFilterSet& bands, const EqParameters& p) noexcept
{
    key = k;
    numBands = bands.numBands;
    for (int b = 0; b < kMaxBands; ++b)
        centre[(std::size_t) b] = bands.centreHz[(std::size_t) b];
    setTargets (bands, p);
    snap();
    numSections = numBands + (key.hpOn ? (key.hpOrder + 1) / 2 : 0) + (key.lpOn ? (key.lpOrder + 1) / 2 : 0);
}

void EqProcessor::Chain::setTargets (const BandFilterSet& bands, const EqParameters& p) noexcept
{
    for (int b = 0; b < numBands; ++b)
    {
        gainTgt[(std::size_t) b] = bands.gainDb[(std::size_t) b];
        logQTgt[(std::size_t) b] = std::log (bands.q[(std::size_t) b]);
    }
    hpLogTgt = std::log (std::max (p.hpFreq, 1.0));
    lpLogTgt = std::log (std::max (p.lpFreq, 1.0));
    hpSlope = p.hpSlope;
    lpSlope = p.lpSlope;
}

void EqProcessor::Chain::snap() noexcept
{
    gainCur = gainTgt;
    logQCur = logQTgt;
    hpLogCur = hpLogTgt;
    lpLogCur = lpLogTgt;
}

bool EqProcessor::Chain::smooth (double a) noexcept
{
    bool moving = false;
    auto step = [a, &moving] (double& cur, double tgt, double snapTolerance) {
        if (cur == tgt)
            return;
        cur = tgt + a * (cur - tgt);
        if (std::abs (cur - tgt) < snapTolerance)
            cur = tgt; // lands exactly, so a band returning to 0 dB becomes an identity section again
        moving = true;
    };
    for (int b = 0; b < numBands; ++b)
    {
        step (gainCur[(std::size_t) b], gainTgt[(std::size_t) b], kSnapDb);
        step (logQCur[(std::size_t) b], logQTgt[(std::size_t) b], kSnapLog);
    }
    step (hpLogCur, hpLogTgt, kSnapLog);
    step (lpLogCur, lpLogTgt, kSnapLog);
    return moving;
}

void EqProcessor::Chain::design (double fs) noexcept
{
    int s = 0;
    for (int b = 0; b < numBands; ++b, ++s)
        coeffs[(std::size_t) s] = design::peakingMatched (centre[(std::size_t) b], std::exp (logQCur[(std::size_t) b]),
                                                          gainCur[(std::size_t) b], fs);
    if (key.hpOn)
    {
        const auto hp = butterworthHighPass (std::exp (hpLogCur), hpSlope, fs);
        for (int i = 0; i < hp.count; ++i, ++s)
            coeffs[(std::size_t) s] = hp.sections[(std::size_t) i];
    }
    if (key.lpOn)
    {
        const auto lp = butterworthLowPass (std::exp (lpLogCur), lpSlope, fs);
        for (int i = 0; i < lp.count; ++i, ++s)
            coeffs[(std::size_t) s] = lp.sections[(std::size_t) i];
    }
    numSections = s;
    for (int i = 0; i < numSections; ++i)
    {
        const auto& c = coeffs[(std::size_t) i];
        const bool identity = c.b0 == 1.0 && c.b1 == 0.0 && c.b2 == 0.0 && c.a1 == 0.0 && c.a2 == 0.0;
        if (identity && live[(std::size_t) i])
            for (auto& ch : filters)
                ch[(std::size_t) i].reset(); // identity sections keep zero state, so skipping them is exact
        live[(std::size_t) i] = ! identity;
        const auto svf = SvfCoefficients::fromBiquad (c);
        for (auto& ch : filters)
            ch[(std::size_t) i].setCoefficients (svf);
    }
}

void EqProcessor::Chain::resetState() noexcept
{
    for (auto& ch : filters)
        for (auto& f : ch)
            f.reset();
}

double EqProcessor::Chain::section (int channel, double x) noexcept
{
    auto& f = filters[(std::size_t) channel];
    for (int i = 0; i < numSections; ++i)
        if (live[(std::size_t) i])
            x = f[(std::size_t) i].process (x);
    return x;
}

void EqProcessor::Chain::frame (double& left, double& right) noexcept
{
    if (numChannels < 2)
    {
        left = section (0, left);
        return;
    }
    switch (key.stereo)
    {
        case StereoMode::Stereo:
            left = section (0, left);
            right = section (1, right);
            break;
        case StereoMode::Left:
            left = section (0, left);
            break;
        case StereoMode::Right:
            right = section (1, right);
            break;
        case StereoMode::Mid:
        case StereoMode::Side:
        case StereoMode::Count:
        {
            double mid = 0.5 * (left + right), side = 0.5 * (left - right);
            if (key.stereo == StereoMode::Side)
                side = section (0, side);
            else
                mid = section (0, mid);
            left = mid + side;
            right = mid - side;
            break;
        }
    }
}

//==================================================================================================
EqProcessor::StructureKey EqProcessor::keyFor (const EqParameters& p) noexcept
{
    StructureKey k;
    k.layout = p.layout;
    k.hpOn = p.hpOn;
    k.lpOn = p.lpOn;
    k.hpOrder = passOrderFromSlope (p.hpSlope);
    k.lpOrder = passOrderFromSlope (p.lpSlope);
    k.stereo = p.stereo;
    return k;
}

void EqProcessor::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    aSmooth = std::exp (-(double) kControlInterval / (kSmoothingSeconds * fs));
    aGain = onePoleCoefficient (kGainTauS, fs);
    bypassStep = 1.0 / (kBypassFadeS * fs);
    fadeStep = 1.0 / (kCrossfadeSeconds * fs);
    const auto ticks = (std::uint64_t) std::ceil (kSolveIntervalSeconds * fs / kControlInterval);
    solveInterval = std::max<std::uint64_t> (1, ticks) * kControlInterval;
    for (auto& h : history)
        h.assign ((std::size_t) kPreRollSamples, 0.0);
    prepared = true;
    reset();
}

void EqProcessor::reset() noexcept
{
    sampleCounter = 0;
    lastSolveSample = 0;
    historyWrite = 0;
    for (auto& h : history)
        std::fill (h.begin(), h.end(), 0.0);

    // Solve the current target immediately so playback starts with the right curve.
    const auto design = makeDesign (target, fs, solver);
    lastSolution = design.bands;
    everSolved = true;
    parametersDirty = false;
    for (auto& c : chains)
    {
        c.numChannels = preparedChannels;
        c.configure (keyFor (target), design.bands, target);
        c.design (fs);
        c.resetState();
    }
    activeChain = 0;
    fading = false;
    fade = 1.0;
    gIn = gInTarget;
    gOut = gOutTarget;
    bypassMix = target.bypass ? 1.0 : 0.0;
    telemetry = {};
}

void EqProcessor::setParameters (const EqParameters& p) noexcept
{
    EqParameters q = p;
    q.layout = (static_cast<int> (p.layout) >= 0 && static_cast<int> (p.layout) < kNumLayouts) ? p.layout : LayoutId::Third31;
    q.mode = (static_cast<int> (p.mode) >= 0 && static_cast<int> (p.mode) < kNumBandModes) ? p.mode : BandMode::Precision;
    q.stereo = (static_cast<int> (p.stereo) >= 0 && static_cast<int> (p.stereo) < kNumStereoModes) ? p.stereo : StereoMode::Stereo;
    q.phase = PhaseMode::Minimum; // linear / mixed phase arrive with the phase engine (M6)
    q.width = std::clamp (sanitise (p.width), 0.5, 2.0);
    q.scale = std::clamp (sanitise (p.scale), 0.0, 2.0);
    q.hpFreq = std::clamp (sanitise (p.hpFreq), 10.0, 0.45 * fs);
    q.lpFreq = std::clamp (sanitise (p.lpFreq), 20.0, 0.49 * fs);
    q.hpSlope = std::clamp (p.hpSlope, 6, 48);
    q.lpSlope = std::clamp (p.lpSlope, 6, 48);
    q.inputGainDb = std::clamp (sanitise (p.inputGainDb), -36.0, 36.0);
    q.outputGainDb = std::clamp (sanitise (p.outputGainDb), -36.0, 36.0);
    for (auto& set : q.gains)
        for (auto& g : set)
            g = std::clamp (sanitise (g), -kMaxSliderDb, kMaxSliderDb);

    // Only a change that affects the filters triggers a solve.
    const bool filtersChanged = q.layout != target.layout || q.mode != target.mode || q.activeGains() != target.activeGains()
                                || q.width != target.width || q.scale != target.scale || q.hpOn != target.hpOn
                                || q.hpFreq != target.hpFreq || q.hpSlope != target.hpSlope || q.lpOn != target.lpOn
                                || q.lpFreq != target.lpFreq || q.lpSlope != target.lpSlope || q.stereo != target.stereo;
    target = q;
    parametersDirty = parametersDirty || filtersChanged;
    gInTarget = dbToAmplitude (target.inputGainDb);
    gOutTarget = dbToAmplitude (target.outputGainDb);
    if (! prepared)
    {
        gIn = gInTarget;
        gOut = gOutTarget;
    }
}

void EqProcessor::startCrossfade (const StructureKey& key) noexcept
{
    if (fading)
    {
        // A new structural change during a cross-fade: the incoming chain becomes current at once.
        activeChain = 1 - activeChain;
        fading = false;
    }
    auto& next = chains[(std::size_t) (1 - activeChain)];
    next.numChannels = preparedChannels;
    next.configure (key, lastSolution, target);
    next.design (fs);
    next.resetState();

    // Warm-up on the recent input so the new chain starts with settled filter states.
    for (int i = 0; i < kPreRollSamples; ++i)
    {
        const int idx = (historyWrite + i) % kPreRollSamples;
        double l = history[0][(std::size_t) idx];
        double r = preparedChannels > 1 ? history[1][(std::size_t) idx] : 0.0;
        next.frame (l, r);
    }
    fading = true;
    fade = 0.0;
}

void EqProcessor::controlTick() noexcept
{
    if (parametersDirty && (! everSolved || sampleCounter - lastSolveSample >= solveInterval))
    {
        const auto design = makeDesign (target, fs, solver);
        lastSolution = design.bands;
        lastSolveSample = sampleCounter;
        everSolved = true;
        parametersDirty = false;

        const auto key = keyFor (target);
        const int incoming = fading ? 1 - activeChain : activeChain;
        if (! (chains[(std::size_t) incoming].key == key))
            startCrossfade (key);
        else
            chains[(std::size_t) incoming].setTargets (lastSolution, target);
    }

    for (int c = 0; c < 2; ++c)
    {
        if (c != activeChain && ! fading)
            continue;
        auto& chain = chains[(std::size_t) c];
        if (chain.smooth (aSmooth))
            chain.design (fs);
    }
}

void EqProcessor::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    if (numSamples <= 0 || C <= 0)
        return;
    ScopedFlushDenormals noDenormals;

    telemetry = {};
    double sumIn = 0.0, sumOut = 0.0;
    const double bypassTarget = target.bypass ? 1.0 : 0.0;

    for (int n = 0; n < numSamples; ++n)
    {
        if (sampleCounter % kControlInterval == 0)
            controlTick();
        ++sampleCounter;

        gIn = gInTarget + aGain * (gIn - gInTarget);
        gOut = gOutTarget + aGain * (gOut - gOutTarget);
        if (bypassMix < bypassTarget)
            bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
        else if (bypassMix > bypassTarget)
            bypassMix = std::max (bypassTarget, bypassMix - bypassStep);

        const double u0 = sanitise ((double) channels[0][n]);
        const double u1 = C > 1 ? sanitise ((double) channels[1][n]) : 0.0;
        const double x0 = u0 * gIn, x1 = u1 * gIn;
        history[0][(std::size_t) historyWrite] = x0;
        if (preparedChannels > 1)
            history[1][(std::size_t) historyWrite] = x1;
        historyWrite = (historyWrite + 1) % kPreRollSamples;

        double l = x0, r = x1;
        chains[(std::size_t) activeChain].frame (l, r);
        if (fading)
        {
            double l2 = x0, r2 = x1;
            chains[(std::size_t) (1 - activeChain)].frame (l2, r2);
            fade = std::min (1.0, fade + fadeStep);
            // Equal-gain cross-fade: both chains carry the same signal through similar filters.
            l = l + fade * (l2 - l);
            r = r + fade * (r2 - r);
            if (fade >= 1.0)
            {
                activeChain = 1 - activeChain;
                fading = false;
            }
        }

        double o0 = l * gOut, o1 = r * gOut;
        if (bypassMix >= 1.0)
        {
            o0 = u0;
            o1 = u1;
        }
        else if (bypassMix > 0.0)
        {
            o0 += bypassMix * (u0 - o0);
            o1 += bypassMix * (u1 - o1);
        }
        channels[0][n] = (float) o0;
        if (C > 1)
            channels[1][n] = (float) o1;

        telemetry.inputPeak[0] = std::max (telemetry.inputPeak[0], (float) std::abs (u0));
        telemetry.outputPeak[0] = std::max (telemetry.outputPeak[0], (float) std::abs (o0));
        if (C > 1)
        {
            telemetry.inputPeak[1] = std::max (telemetry.inputPeak[1], (float) std::abs (u1));
            telemetry.outputPeak[1] = std::max (telemetry.outputPeak[1], (float) std::abs (o1));
        }
        sumIn += u0 * u0 + u1 * u1;
        sumOut += o0 * o0 + o1 * o1;
    }
    const double denom = (double) numSamples * C;
    telemetry.inputRmsDb = (float) powerToDb (sumIn / denom);
    telemetry.outputRmsDb = (float) powerToDb (sumOut / denom);
    telemetry.crossfading = fading;
}

} // namespace zygote::eq::dsp
