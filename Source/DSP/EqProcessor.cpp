#include "DSP/EqProcessor.h"

#include "DSP/Core/Denormals.h"
#include "DSP/Core/SimdDot.h"
#include "DSP/Filters/BiquadDesign.h"

#include <algorithm>
#include <emmintrin.h>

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
            state[(std::size_t) i] = {}; // identity sections keep zero state, so skipping them is exact
        live[(std::size_t) i] = ! identity;
        svf[(std::size_t) i] = SvfCoefficients::fromBiquad (c);
    }
    pack();
}

void EqProcessor::Chain::pack() noexcept
{
    numLive = 0;
    for (int i = 0; i < numSections; ++i)
        if (live[(std::size_t) i])
            liveSlot[(std::size_t) numLive++] = i;
    packed.fill (0.0);
    for (int j = 0; j < numLive; ++j)
    {
        const auto& k = svf[(std::size_t) liveSlot[(std::size_t) j]];
        double* g = packed.data() + (j / 4) * 24 + (j % 4);
        g[0] = k.c1;
        g[4] = k.c2;
        g[8] = k.c3;
        g[12] = k.m0;
        g[16] = k.m1;
        g[20] = k.m2;
    }
}

void EqProcessor::Chain::runBlock (const double* const* in, double* const* out, int n) noexcept
{
    if (kernel == nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            double l = in[0][i], r = in[1][i];
            frame (l, r);
            out[0][i] = l;
            out[1][i] = r;
        }
        return;
    }
    static_assert (sizeof (LaneState) == 4 * sizeof (double), "the kernel addresses the states as four doubles per section");
    const simd::SvfCascade cascade { packed.data(), reinterpret_cast<double*> (state.data()), liveSlot.data(), numLive };
    auto copy = [n] (const double* from, double* to) {
        if (from != to)
            std::copy (from, from + n, to);
    };
    if (numChannels < 2)
    {
        kernel (cascade, 1, 0, in, out, n);
        copy (in[1], out[1]);
        return;
    }
    switch (key.stereo)
    {
        case StereoMode::Stereo:
            kernel (cascade, 2, 0, in, out, n);
            break;
        case StereoMode::Left:
            kernel (cascade, 1, 0, in, out, n);
            copy (in[1], out[1]);
            break;
        case StereoMode::Right:
        {
            const double* src[1] = { in[1] };
            double* dst[1] = { out[1] };
            kernel (cascade, 1, 1, src, dst, n);
            copy (in[0], out[0]);
            break;
        }
        case StereoMode::Mid:
        case StereoMode::Side:
        case StereoMode::Count:
        {
            std::array<double, kControlInterval> mid {}, side {};
            for (int i = 0; i < n; ++i)
            {
                mid[(std::size_t) i] = 0.5 * (in[0][i] + in[1][i]);
                side[(std::size_t) i] = 0.5 * (in[0][i] - in[1][i]);
            }
            double* m = key.stereo == StereoMode::Side ? side.data() : mid.data();
            const double* src[1] = { m };
            double* dst[1] = { m };
            kernel (cascade, 1, 0, src, dst, n);
            for (int i = 0; i < n; ++i)
            {
                out[0][i] = mid[(std::size_t) i] + side[(std::size_t) i];
                out[1][i] = mid[(std::size_t) i] - side[(std::size_t) i];
            }
            break;
        }
    }
}

void EqProcessor::Chain::resetState() noexcept
{
    for (auto& s : state)
        s = {};
}

double EqProcessor::Chain::section (int lane, double x) noexcept
{
    for (int i = 0; i < numSections; ++i)
    {
        if (! live[(std::size_t) i])
            continue;
        const auto& k = svf[(std::size_t) i];
        auto& st = state[(std::size_t) i];
        double& s1 = st.s1[lane];
        double& s2 = st.s2[lane];
        // Same expressions, in the same order, as Svf::process.
        const double v3 = x - s2;
        const double v1 = k.c1 * s1 + k.c2 * v3;
        const double v2 = s2 + k.c2 * s1 + k.c3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        x = k.m0 * x + k.m1 * v1 + k.m2 * v2;
    }
    return x;
}

void EqProcessor::Chain::sectionStereo (double& left, double& right) noexcept
{
    // Both lanes at once (SSE2): element-wise the arithmetic of section(), bit for bit.
    __m128d x = _mm_set_pd (right, left);
    const __m128d two = _mm_set1_pd (2.0);
    for (int i = 0; i < numSections; ++i)
    {
        if (! live[(std::size_t) i])
            continue;
        const auto& k = svf[(std::size_t) i];
        auto& st = state[(std::size_t) i];
        const __m128d s1 = _mm_load_pd (st.s1), s2 = _mm_load_pd (st.s2);
        const __m128d c1 = _mm_set1_pd (k.c1), c2 = _mm_set1_pd (k.c2), c3 = _mm_set1_pd (k.c3);
        const __m128d v3 = _mm_sub_pd (x, s2);
        const __m128d v1 = _mm_add_pd (_mm_mul_pd (c1, s1), _mm_mul_pd (c2, v3));
        const __m128d v2 = _mm_add_pd (_mm_add_pd (s2, _mm_mul_pd (c2, s1)), _mm_mul_pd (c3, v3));
        _mm_store_pd (st.s1, _mm_sub_pd (_mm_mul_pd (two, v1), s1));
        _mm_store_pd (st.s2, _mm_sub_pd (_mm_mul_pd (two, v2), s2));
        x = _mm_add_pd (_mm_add_pd (_mm_mul_pd (_mm_set1_pd (k.m0), x), _mm_mul_pd (_mm_set1_pd (k.m1), v1)),
                        _mm_mul_pd (_mm_set1_pd (k.m2), v2));
    }
    double out[2];
    _mm_storeu_pd (out, x);
    left = out[0];
    right = out[1];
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
            sectionStereo (left, right);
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

EqProcessor::Routing EqProcessor::routingFor (StereoMode mode) noexcept
{
    switch (mode)
    {
        case StereoMode::Left:  return { 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0 };
        case StereoMode::Right: return { 0.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0 };
        case StereoMode::Mid:   return { 0.5, 0.5, 0.5, 0.5, 0.5, -0.5, -0.5, 0.5 };
        case StereoMode::Side:  return { 0.5, -0.5, -0.5, 0.5, 0.5, 0.5, 0.5, 0.5 };
        case StereoMode::Stereo:
        case StereoMode::Count:
        default:                return {};
    }
}

void EqProcessor::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    preparedChannels = std::clamp (numChannels, 1, kMaxChannels);
    aSmooth = std::exp (-(double) kControlInterval / (kSmoothingSeconds * fs));
    aGain = onePoleCoefficient (kGainTauS, fs);
    bypassStep = 1.0 / (kBypassFadeS * fs);
    fadeStep = 1.0 / (kCrossfadeSeconds * fs);
    phaseStep = 1.0 / (kPhaseFadeSeconds * fs);
    auditionStep = 1.0 / (kAuditionFadeSeconds * fs);
    adFadeStep = 1.0 / (kCrossfadeSeconds * fs);
    aGc = onePoleCoefficient (kGainCompTauSeconds, fs);
    aRoute = onePoleCoefficient (0.010, fs);
    gcInterval = (std::uint64_t) std::max (1.0, kGainCompUpdateSeconds * fs);
    const auto ticks = (std::uint64_t) std::ceil (kSolveIntervalSeconds * fs / kControlInterval);
    solveInterval = std::max<std::uint64_t> (1, ticks) * kControlInterval;
    for (auto& h : history)
        h.assign ((std::size_t) kPreRollSamples, 0.0);

    linear.prepare (fs, preparedChannels);
    for (auto& a : adaptive)
        a.prepare (fs);
    dynamics.prepare (fs);
    gainComp.prepare (fs);
    character.prepare (fs);
    int size = 1;
    while (size < LinearPhaseEngine::maxFirLength (fs) / 2 + kControlInterval + 1)
        size <<= 1;
    for (auto& d : rawDelay)
        d.assign ((std::size_t) size, 0.0);
    for (auto& d : scDelay)
        d.assign ((std::size_t) size, 0.0);
    rawMask = size - 1;

    // Wavefront block kernel where AVX2 is available (identical results to the per-sample path).
    for (auto& c : chains)
        c.kernel = simd::hasAvx2() ? &simd::svfBlockAvx2 : nullptr;
    for (auto& layer : layers)
        layer.chain.kernel = chains[0].kernel;
    layerStep = 1.0 / (kCrossfadeSeconds * fs);

    prepared = true;
    target = sanitised (target);
    reset();
    if (isFirPhase (target.phase))
    {
        // No audio runs yet: the first response is designed here, so playback starts in linear (or natural) phase.
        linear.designNow (target, solver, target.linearQuality, target.phase == PhaseMode::Natural);
        phaseLinear = true;
        routeCur = routeTgt = routingFor (linear.playingIsMatrix() ? StereoMode::Stereo : target.stereo);
    }
}

void EqProcessor::reset() noexcept
{
    sampleCounter = 0;
    character.set (target.character, target.driveDb);
    character.reset();
    lastSolveSample = 0;
    historyWrite = 0;
    for (auto& h : history)
        std::fill (h.begin(), h.end(), 0.0);

    // Solve the current target immediately so playback starts with the right curve.
    for (auto& layer : layers)
    {
        layer.used = false;
        layer.presence = layer.presenceTarget = 0.0;
    }
    solveCurves();
    for (auto& layer : layers)
        layer.presence = layer.presenceTarget; // no fade at the start
    everSolved = true;
    parametersDirty = false;
    for (auto& c : chains)
    {
        c.numChannels = preparedChannels;
        c.configure (keyFor (target), chainSolution, target);
        c.design (fs);
        c.resetState();
    }
    activeChain = 0;
    fading = false;
    fade = 1.0;
    gIn = gInTarget;
    gOut = gOutTarget;
    bypassMix = target.bypass ? 1.0 : 0.0;

    linear.reset();
    phaseLinear = linear.isPlaying();
    phaseFade = PhaseFade::None;
    phaseGain = 1.0;
    routeCur = routeTgt = routingFor (linear.playingIsMatrix() ? StereoMode::Stereo : target.stereo);

    for (auto& a : adaptive)
        a.reset();
    updateAdaptive (true);
    dynamics.reset();
    for (int k = 0; k < kNumAdaptiveBands; ++k)
    {
        auto& rt = adRouting[(std::size_t) k];
        rt = {};
        rt.route[0] = preparedChannels > 1 ? target.adaptive[(std::size_t) k].stereo : StereoMode::Stereo;
        adAsleep[(std::size_t) k] = false;
    }

    gainComp.reset();
    gainComp.setMode (static_cast<GainCompensator::Mode> (static_cast<int> (target.gainComp)), target.gainCompLoudness);
    gainComp.setDesign (lastDesign);
    gcDirty = false;
    lastGcUpdate = 0;
    gcLin = gcTargetLin = dbToAmplitude (gainComp.compensationDb());

    for (auto& f : auditionFilters)
        f.reset();
    updateAudition (true);
    updateListenWanted();
    listenCur = listenWanted;
    auditionMix = listenCur.mode != ListenMode::Off ? 1.0 : 0.0;

    for (auto& d : rawDelay)
        std::fill (d.begin(), d.end(), 0.0);
    for (auto& d : scDelay)
        std::fill (d.begin(), d.end(), 0.0);
    rawWrite = 0;
    telemetry = {};
}

EqParameters EqProcessor::sanitised (const EqParameters& p) const noexcept
{
    EqParameters q = p;
    q.layout = (static_cast<int> (p.layout) >= 0 && static_cast<int> (p.layout) < kNumLayouts) ? p.layout : LayoutId::Third31;
    q.mode = (static_cast<int> (p.mode) >= 0 && static_cast<int> (p.mode) < kNumBandModes) ? p.mode : BandMode::Precision;
    q.stereo = (static_cast<int> (p.stereo) >= 0 && static_cast<int> (p.stereo) < kNumStereoModes) ? p.stereo : StereoMode::Stereo;
    q.phase = isFirPhase (p.phase) ? p.phase : PhaseMode::Minimum; // mixed phase is not offered
    q.linearQuality = (static_cast<int> (p.linearQuality) >= 0 && static_cast<int> (p.linearQuality) < kNumLinearQualities)
                          ? p.linearQuality
                          : LinearQuality::High;
    q.gainComp = (static_cast<int> (p.gainComp) >= 0 && static_cast<int> (p.gainComp) < kNumGainCompModes) ? p.gainComp : GainCompMode::Off;
    q.width = std::clamp (sanitise (p.width), 0.5, 2.0);
    q.scale = std::clamp (sanitise (p.scale), 0.0, 2.0);
    q.hpFreq = std::clamp (sanitise (p.hpFreq), 10.0, 0.45 * fs);
    q.lpFreq = std::clamp (sanitise (p.lpFreq), 20.0, 0.49 * fs);
    q.hpSlope = std::clamp (p.hpSlope, 6, 48);
    q.lpSlope = std::clamp (p.lpSlope, 6, 48);
    q.inputGainDb = std::clamp (sanitise (p.inputGainDb), -36.0, 36.0);
    q.outputGainDb = std::clamp (sanitise (p.outputGainDb), -36.0, 36.0);
    q.character = (static_cast<int> (p.character) >= 0 && static_cast<int> (p.character) < kNumCharacterModes) ? p.character : CharacterMode::Clean;
    q.driveDb = std::clamp (sanitise (p.driveDb), 0.0, 24.0);
    for (auto& set : q.gains)
        for (auto& g : set)
            g = std::clamp (sanitise (g), -kMaxSliderDb, kMaxSliderDb);
    for (auto& a : q.adaptive)
    {
        a.frequency = std::clamp (sanitise (a.frequency), 20.0, 0.45 * fs);
        a.q = std::clamp (sanitise (a.q), 0.5, 20.0);
        a.thresholdDb = std::clamp (sanitise (a.thresholdDb), -80.0, 40.0);
        a.rangeDb = std::clamp (sanitise (a.rangeDb), 0.0, 24.0);
        a.attackMs = std::clamp (sanitise (a.attackMs), 0.5, 100.0);
        a.releaseMs = std::clamp (sanitise (a.releaseMs), 10.0, 2000.0);
        a.sensitivity = std::clamp (sanitise (a.sensitivity), 0.25, 4.0);
        a.stereo = (static_cast<int> (a.stereo) >= 0 && static_cast<int> (a.stereo) < kNumStereoModes) ? a.stereo : StereoMode::Stereo;
    }
    auto& d = q.dynamics;
    d.detection = (static_cast<int> (d.detection) >= 0 && static_cast<int> (d.detection) < kNumDynamicDetections) ? d.detection
                                                                                                             : DynamicDetection::Temporal;
    d.thresholdDb = std::clamp (sanitise (d.thresholdDb), -80.0, 40.0);
    d.attackMs = std::clamp (sanitise (d.attackMs), 0.5, 100.0);
    d.releaseMs = std::clamp (sanitise (d.releaseMs), 10.0, 2000.0);
    d.sensitivity = std::clamp (sanitise (d.sensitivity), 0.25, 4.0);
    for (auto& set : q.dynamicRange)
        for (auto& r : set)
            r = std::clamp (sanitise (r), -kMaxSliderDb, kMaxSliderDb);
    for (int l = 0; l < kNumLayouts; ++l)
        for (int b = 0; b < kMaxBands; ++b)
        {
            auto& route = q.routes[(std::size_t) l][(std::size_t) b];
            const int v = static_cast<int> (route);
            if (v < 0 || v >= kNumFaderRoutes || b >= bandLayout (static_cast<LayoutId> (l)).numBands)
                route = FaderRoute::Global;
        }
    return q;
}

void EqProcessor::setParameters (const EqParameters& p) noexcept
{
    const EqParameters q = sanitised (p);

    // Only a change that affects the filters triggers a solve.
    const bool filtersChanged = q.layout != target.layout || q.mode != target.mode || q.activeGains() != target.activeGains()
                                || q.width != target.width || q.scale != target.scale || q.hpOn != target.hpOn
                                || q.hpFreq != target.hpFreq || q.hpSlope != target.hpSlope || q.lpOn != target.lpOn
                                || q.lpFreq != target.lpFreq || q.lpSlope != target.lpSlope || q.stereo != target.stereo
                                || q.routes[(std::size_t) static_cast<int> (q.layout)] != target.routes[(std::size_t) static_cast<int> (q.layout)];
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

void EqProcessor::setAudition (bool on, double frequencyHz, double q) noexcept
{
    auditionOn = on;
    auditionFreq = std::clamp (sanitise (frequencyHz), 20.0, 0.45 * fs);
    auditionQ = std::clamp (sanitise (q), 0.5, 20.0);
    updateListenWanted();
}

void EqProcessor::setAdaptiveListen (int band, bool delta) noexcept
{
    adaptiveListenBand = (band >= 0 && band < kNumAdaptiveBands) ? band : -1;
    adaptiveListenDelta = delta;
    updateListenWanted();
}

void EqProcessor::updateListenWanted() noexcept
{
    if (adaptiveListenBand >= 0)
        listenWanted = { adaptiveListenDelta ? ListenMode::AdaptiveDelta : ListenMode::AdaptiveDetector, adaptiveListenBand };
    else if (auditionOn)
        listenWanted = { ListenMode::BandPass, -1 };
    else
        listenWanted = {};
}

int EqProcessor::getLatencySamples() const noexcept
{
    return isFirPhase (target.phase) ? LinearPhaseEngine::latencyFor (fs, target.linearQuality, target.phase == PhaseMode::Natural) : 0;
}

int EqProcessor::getPlayingLatencySamples() const noexcept
{
    return phaseLinear ? linear.latencySamples() : 0;
}

bool EqProcessor::serviceLinearPhase (const EqParameters& p, GraphicSolver& serviceSolver) noexcept
{
    return prepared && linear.service (sanitised (p), serviceSolver);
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
    next.configure (key, chainSolution, target);
    next.design (fs);
    next.resetState();

    // Warm-up on the recent input so the new chain starts with settled filter states.
    warmUp (next);
    fading = true;
    fade = 0.0;
}

void EqProcessor::warmUpActiveChain() noexcept
{
    // The minimum-phase chain does not run while linear phase plays; before it is heard again it is
    // reset and run over the recent input, like a chain built for a structural change.
    if (fading)
    {
        activeChain = 1 - activeChain;
        fading = false;
    }
    auto& chain = chains[(std::size_t) activeChain];
    chain.resetState();
    warmUp (chain);
    for (auto& layer : layers)
        if (layer.used)
        {
            // The placement layers did not run either: clean states, at their target presence (silent point).
            layer.chain.resetState();
            layer.presence = layer.presenceTarget;
        }
}

void EqProcessor::solveCurves() noexcept
{
    lastDesign = makeDesign (target, fs, solver);
    lastSolution = lastDesign.bands;
    const bool routed = target.hasRoutedFaders();
    chainSolution = routed ? makeDesign (placementGroup (target, target.stereo), fs, solver).bands : lastSolution;
    for (int r = 0; r < kNumStereoModes; ++r)
    {
        auto& layer = layers[(std::size_t) r];
        const auto route = static_cast<StereoMode> (r);
        bool present = false;
        if (routed && route != target.stereo)
            for (int b = 0; b < bandLayout (target.layout).numBands && ! present; ++b)
                present = target.routeOf (b) == route;
        layer.presenceTarget = present ? 1.0 : 0.0;
        if (! present)
            continue;
        const auto gp = placementGroup (target, route);
        layer.solution = makeDesign (gp, fs, solver).bands;
        StructureKey key;
        key.layout = target.layout;
        key.stereo = route;
        if (! layer.used || ! (layer.chain.key == key))
        {
            layer.chain.numChannels = preparedChannels;
            layer.chain.kernel = chains[0].kernel;
            layer.chain.configure (key, layer.solution, gp);
            layer.chain.design (fs);
            layer.chain.resetState();
            if (! layer.used)
                layer.presence = 0.0;
            layer.used = true;
        }
        else
            layer.chain.setTargets (layer.solution, gp);
    }
}

bool EqProcessor::anyLayerUsed() const noexcept
{
    for (const auto& layer : layers)
        if (layer.used)
            return true;
    return false;
}

void EqProcessor::runLayersBlock (int n) noexcept
{
    double* io[kMaxChannels] = { chainOut[0][0].data(), chainOut[0][1].data() };
    for (auto& layer : layers)
    {
        if (! layer.used)
            continue;
        double* tmp[kMaxChannels] = { layerTmp[0].data(), layerTmp[1].data() };
        const double* in[kMaxChannels] = { io[0], io[1] };
        layer.chain.runBlock (in, tmp, n);
        for (int i = 0; i < n; ++i)
        {
            layer.presence = layer.presenceTarget > layer.presence ? std::min (layer.presenceTarget, layer.presence + layerStep)
                                                                  : std::max (layer.presenceTarget, layer.presence - layerStep);
            for (int c = 0; c < kMaxChannels; ++c)
                io[c][i] = io[c][i] + layer.presence * (tmp[c][i] - io[c][i]);
        }
        if (layer.presence <= 0.0 && layer.presenceTarget <= 0.0)
            layer.used = false;
    }
}

void EqProcessor::runLayersFrame (double& l, double& r) noexcept
{
    for (auto& layer : layers)
    {
        if (! layer.used)
            continue;
        double ll = l, rr = r;
        layer.chain.frame (ll, rr);
        layer.presence = layer.presenceTarget > layer.presence ? std::min (layer.presenceTarget, layer.presence + layerStep)
                                                              : std::max (layer.presenceTarget, layer.presence - layerStep);
        l = l + layer.presence * (ll - l);
        r = r + layer.presence * (rr - r);
        if (layer.presence <= 0.0 && layer.presenceTarget <= 0.0)
            layer.used = false;
    }
}

void EqProcessor::warmUp (Chain& chain) noexcept
{
    // The input history, oldest first, through the chain in blocks (chainOut is free between blocks).
    auto& scratch = chainOut[0];
    for (int done = 0; done < kPreRollSamples; done += kControlInterval)
    {
        const int n = std::min (kControlInterval, kPreRollSamples - done);
        for (int i = 0; i < n; ++i)
        {
            const int idx = (historyWrite + done + i) % kPreRollSamples;
            scratch[0][(std::size_t) i] = history[0][(std::size_t) idx];
            scratch[1][(std::size_t) i] = preparedChannels > 1 ? history[1][(std::size_t) idx] : 0.0;
        }
        const double* in[kMaxChannels] = { scratch[0].data(), scratch[1].data() };
        double* out[kMaxChannels] = { scratch[0].data(), scratch[1].data() };
        chain.runBlock (in, out, n);
    }
}

void EqProcessor::updateAdaptive (bool snapValues) noexcept
{
    for (int k = 0; k < kNumAdaptiveBands; ++k)
    {
        const auto& want = target.adaptive[(std::size_t) k];
        if (! snapValues && adSettled[(std::size_t) k] && want == adApplied[(std::size_t) k])
            continue; // identical result: same settings, same coefficients
        AdaptiveSettings s = want;
        const double lf = std::log (s.frequency), lq = std::log (s.q);
        auto& cf = adLogF[(std::size_t) k];
        auto& cq = adLogQ[(std::size_t) k];
        if (snapValues)
        {
            cf = lf;
            cq = lq;
        }
        else
        {
            cf = lf + aSmooth * (cf - lf);
            cq = lq + aSmooth * (cq - lq);
            if (std::abs (cf - lf) < 1.0e-6)
                cf = lf;
            if (std::abs (cq - lq) < 1.0e-6)
                cq = lq;
        }
        s.frequency = std::exp (cf);
        s.q = std::exp (cq);
        adaptive[(std::size_t) k].setSettings (s);
        adApplied[(std::size_t) k] = want;
        adSettled[(std::size_t) k] = cf == lf && cq == lq;
    }
}

void EqProcessor::updateAudition (bool snapValues) noexcept
{
    const double lf = std::log (auditionFreq), lq = std::log (auditionQ);
    const bool moving = auditionLogF != lf || auditionLogQ != lq;
    if (! moving && ! snapValues)
        return;
    auditionLogF = snapValues ? lf : lf + aSmooth * (auditionLogF - lf);
    auditionLogQ = snapValues ? lq : lq + aSmooth * (auditionLogQ - lq);
    if (std::abs (auditionLogF - lf) < 1.0e-6)
        auditionLogF = lf;
    if (std::abs (auditionLogQ - lq) < 1.0e-6)
        auditionLogQ = lq;
    const auto svf = SvfCoefficients::fromBiquad (design::bandPass (std::exp (auditionLogF), std::exp (auditionLogQ), fs));
    for (auto& f : auditionFilters)
        f.setCoefficients (svf);
}

void EqProcessor::controlTick() noexcept
{
    if (parametersDirty && (! everSolved || sampleCounter - lastSolveSample >= solveInterval))
    {
        solveCurves();
        lastSolveSample = sampleCounter;
        everSolved = true;
        parametersDirty = false;
        gcDirty = true;

        const auto key = keyFor (target);
        const int incoming = fading ? 1 - activeChain : activeChain;
        if (! (chains[(std::size_t) incoming].key == key))
            startCrossfade (key);
        else
            chains[(std::size_t) incoming].setTargets (chainSolution, target);
    }
    for (auto& layer : layers)
        if (layer.used && layer.chain.smooth (aSmooth))
            layer.chain.design (fs);

    for (int c = 0; c < 2; ++c)
    {
        if (c != activeChain && ! fading)
            continue;
        auto& chain = chains[(std::size_t) c];
        if (chain.smooth (aSmooth))
            chain.design (fs);
    }

    // Phase engine: responses arrive from the service thread; latency changes switch at silence.
    const bool wantLinear = isFirPhase (target.phase);
    linear.setTarget (wantLinear, target.linearQuality, target.phase == PhaseMode::Natural);
    linear.setCrossFeeding (wantLinear && target.hasRoutedFaders());
    linear.tick();
    if (phaseFade == PhaseFade::None)
    {
        if (switchGate && ((wantLinear && linear.switchPending()) || (! wantLinear && phaseLinear)))
        {
            phaseFade = PhaseFade::Out;
            if (phaseLinear && ! wantLinear)
                warmUpActiveChain();
        }
    }
    else if (phaseFade == PhaseFade::Out && phaseGain <= 0.0)
    {
        if (wantLinear && linear.switchPending())
        {
            linear.commitSwitch();
            phaseLinear = true;
            routeCur = routingFor (linear.playingIsMatrix() ? StereoMode::Stereo : target.stereo);
        }
        else if (! wantLinear && phaseLinear)
        {
            linear.stopPlaying();
            phaseLinear = false;
        }
        phaseFade = PhaseFade::In;
    }
    routeTgt = routingFor (linear.playingIsMatrix() ? StereoMode::Stereo : target.stereo); // a 2 x 2 response holds its routing

    updateAdaptive (false);
    updateAudition (false);
    dynamics.configure (target.layout, target.dynamics, target.dynamicRange[(std::size_t) static_cast<int> (target.layout)]);
    dynamics.tick();
    character.set (target.character, target.driveDb);

    gainComp.setMode (static_cast<GainCompensator::Mode> (static_cast<int> (target.gainComp)), target.gainCompLoudness);
    if (gcDirty && sampleCounter - lastGcUpdate >= gcInterval)
    {
        gainComp.setDesign (lastDesign);
        gcDirty = false;
        lastGcUpdate = sampleCounter;
    }
    gcTargetLin = dbToAmplitude (gcFollow ? gcFollowDb : gainComp.compensationDb());
}

bool EqProcessor::phaseTargetReady() const noexcept
{
    if (! isFirPhase (target.phase))
        return true; // leaving the FIR needs no design
    if (linear.switchPending())
        return true;
    return phaseLinear && phaseFade == PhaseFade::None
           && linear.latencySamples() == LinearPhaseEngine::latencyFor (fs, target.linearQuality, target.phase == PhaseMode::Natural);
}

void EqProcessor::process (float* const* channels, int numChannels, int numSamples, const float* const* sidechain,
                           int sidechainChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    const int scChannels = sidechain != nullptr ? std::clamp (sidechainChannels, 0, kMaxChannels) : 0;
    double scPeak = 0.0;
    if (numSamples <= 0 || C <= 0)
        return;
    ScopedFlushDenormals noDenormals;

    telemetry = {};
    double sumIn = 0.0, sumOut = 0.0;
    const double bypassTarget = target.bypass ? 1.0 : 0.0;
    const double* xin[kMaxChannels] = { xBuf[0].data(), xBuf[1].data() };
    double* wet[kMaxChannels] = { wetBuf[0].data(), wetBuf[1].data() };
    double* dry[kMaxChannels] = { dryBuf[0].data(), dryBuf[1].data() };

    int pos = 0;
    while (pos < numSamples)
    {
        if (sampleCounter % kControlInterval == 0)
            controlTick();
        const int len = std::min ((int) (kControlInterval - (int) (sampleCounter % kControlInterval)), numSamples - pos);

        for (int i = 0; i < len; ++i)
        {
            gIn = gInTarget + aGain * (gIn - gInTarget);
            const double u0 = sanitise ((double) channels[0][pos + i]);
            const double u1 = C > 1 ? sanitise ((double) channels[1][pos + i]) : 0.0;
            uBuf[0][(std::size_t) i] = u0;
            uBuf[1][(std::size_t) i] = u1;
            xBuf[0][(std::size_t) i] = u0 * gIn;
            xBuf[1][(std::size_t) i] = u1 * gIn;
            history[0][(std::size_t) historyWrite] = u0 * gIn;
            if (preparedChannels > 1)
                history[1][(std::size_t) historyWrite] = u1 * gIn;
            historyWrite = (historyWrite + 1) % kPreRollSamples;
        }
        // The FIR always receives the input, so its history is warm whenever linear phase is chosen.
        linear.process (xin, wet, dry, C, len);
        const int latencyNow = phaseLinear ? linear.latencySamples() : 0;

        // Minimum-phase chains, run over the block ahead of the per-sample loop (each section sees the same
        // samples in the same order). They run while minimumNeeded holds, which can end inside a block only
        // when a phase fade-in completes with linear phase playing; during a cross-fade both chains run until
        // the ramp reaches 1, then only the incoming one.
        int nMin = len;
        if (phaseLinear)
        {
            if (phaseFade == PhaseFade::None)
                nMin = 0;
            else if (phaseFade == PhaseFade::In)
            {
                double g = phaseGain;
                for (int i = 0; i < len; ++i)
                {
                    g = std::min (1.0, g + phaseStep);
                    if (g >= 1.0)
                    {
                        nMin = i + 1;
                        break;
                    }
                }
            }
        }
        const int startChain = activeChain;
        int nStart = nMin, nOther = 0;
        if (fading && nMin > 0)
        {
            nOther = nMin;
            double f = fade;
            for (int i = 0; i < nMin; ++i)
            {
                f = std::min (1.0, f + fadeStep);
                if (f >= 1.0)
                {
                    nStart = i + 1;
                    break;
                }
            }
        }
        if (nStart > 0)
        {
            double* out[kMaxChannels] = { chainOut[0][0].data(), chainOut[0][1].data() };
            chains[(std::size_t) startChain].runBlock (xin, out, nStart);
        }
        if (nOther > 0)
        {
            double* out[kMaxChannels] = { chainOut[1][0].data(), chainOut[1][1].data() };
            chains[(std::size_t) (1 - startChain)].runBlock (xin, out, nOther);
        }
        // Per-fader placement layers (minimum phase): on the block when one chain plays it whole, otherwise
        // sample by sample after the cross-fade (same arithmetic either way).
        const bool layersOn = ! phaseLinear && anyLayerUsed();
        const bool characterOn = character.active();
        const bool layersInBlock = layersOn && ! fading && nStart == len;
        if (layersInBlock)
            runLayersBlock (len);

        // Steady state (nothing fades, listens, adapts or moves): the per-sample loop below reduces to the
        // output gain, the delay lines and the telemetry; the same operations, without the branches.
        bool steady = ! phaseLinear && phaseFade == PhaseFade::None && phaseGain >= 1.0 && ! fading && dynamics.idle()
                      && auditionMix <= 0.0 && listenCur.mode == ListenMode::Off && listenWanted.mode == ListenMode::Off
                      && bypassMix == bypassTarget && bypassMix <= 0.0 && gcLin == gcTargetLin && gOut == gOutTarget
                      && ! gainComp.analysing() && (! layersOn || layersInBlock) && ! characterOn;
        for (int k = 0; k < kNumAdaptiveBands && steady; ++k)
            steady = adaptive[(std::size_t) k].isIdle() && listenCur.band != k && ! adRouting[(std::size_t) k].fading;
        if (steady)
        {
            for (int k = 0; k < kNumAdaptiveBands; ++k)
            {
                auto& rt = adRouting[(std::size_t) k];
                adAsleep[(std::size_t) k] = true;
                rt.route[(std::size_t) rt.active] = C > 1 ? adaptive[(std::size_t) k].getSettings().stereo : StereoMode::Stereo;
            }
            const double g = gcLin * gOut;
            const auto& o = chainOut[0];
            for (int i = 0; i < len; ++i)
            {
                const double u0 = uBuf[0][(std::size_t) i], u1 = uBuf[1][(std::size_t) i];
                const double in0 = scChannels > 0 ? sanitise ((double) sidechain[0][pos + i]) : 0.0;
                const double in1 = scChannels > 1 ? sanitise ((double) sidechain[1][pos + i]) : in0;
                scDelay[0][(std::size_t) rawWrite] = in0;
                scDelay[1][(std::size_t) rawWrite] = in1;
                scPeak = std::max (scPeak, std::max (std::abs (in0), std::abs (in1)));
                const double o0 = o[0][(std::size_t) i] * g, o1 = o[1][(std::size_t) i] * g;
                rawDelay[0][(std::size_t) rawWrite] = u0;
                rawDelay[1][(std::size_t) rawWrite] = u1;
                rawWrite = (rawWrite + 1) & rawMask;
                channels[0][pos + i] = (float) o0;
                if (C > 1)
                    channels[1][pos + i] = (float) o1;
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
        }
        else
        for (int i = 0; i < len; ++i)
        {
            const double x0 = xBuf[0][(std::size_t) i], x1 = xBuf[1][(std::size_t) i];
            const double u0 = uBuf[0][(std::size_t) i], u1 = uBuf[1][(std::size_t) i];

            // Minimum-phase graphic equalizer (not run while linear phase plays steadily).
            double l = x0, r = x1;
            const bool minimumNeeded = ! phaseLinear || phaseFade != PhaseFade::None;
            if (minimumNeeded)
            {
                const auto& o = chainOut[activeChain == startChain ? 0u : 1u];
                l = o[0][(std::size_t) i];
                r = o[1][(std::size_t) i];
            }
            else if (fading)
            {
                activeChain = 1 - activeChain; // nobody hears it: the new structure takes over at once
                fading = false;
            }
            if (minimumNeeded && fading)
            {
                const double l2 = chainOut[1][0][(std::size_t) i], r2 = chainOut[1][1][(std::size_t) i];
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

            if (layersOn && ! layersInBlock)
                runLayersFrame (l, r);

            // Linear-phase graphic equalizer, routed for the stereo mode.
            const double dl = dry[0][i], dr = C > 1 ? dry[1][i] : 0.0;
            if (phaseLinear)
            {
                auto& m = routeCur;
                const auto& t = routeTgt;
                m.ll = t.ll + aRoute * (m.ll - t.ll);
                m.lr = t.lr + aRoute * (m.lr - t.lr);
                m.rl = t.rl + aRoute * (m.rl - t.rl);
                m.rr = t.rr + aRoute * (m.rr - t.rr);
                m.dll = t.dll + aRoute * (m.dll - t.dll);
                m.dlr = t.dlr + aRoute * (m.dlr - t.dlr);
                m.drl = t.drl + aRoute * (m.drl - t.drl);
                m.drr = t.drr + aRoute * (m.drr - t.drr);
                const double wl = wet[0][i];
                if (C < 2)
                {
                    l = wl;
                }
                else
                {
                    const double wr = wet[1][i];
                    l = m.ll * wl + m.lr * wr + m.dll * dl + m.dlr * dr;
                    r = m.rl * wl + m.rr * wr + m.drl * dl + m.drr * dr;
                }
            }

            // Sidechain, delayed by the playing latency (aligned with what the bands process).
            double sc0 = 0.0, sc1 = 0.0;
            {
                const double in0 = scChannels > 0 ? sanitise ((double) sidechain[0][pos + i]) : 0.0;
                const double in1 = scChannels > 1 ? sanitise ((double) sidechain[1][pos + i]) : in0;
                scDelay[0][(std::size_t) rawWrite] = in0;
                scDelay[1][(std::size_t) rawWrite] = in1;
                const auto si = (std::size_t) ((rawWrite - latencyNow) & rawMask);
                sc0 = scDelay[0][si];
                sc1 = scDelay[1][si];
                scPeak = std::max (scPeak, std::max (std::abs (in0), std::abs (in1)));
            }

            // Dynamic faders: band-passes at the fader centres in parallel on the equalizer output, detecting on
            // the latency-aligned input (or sidechain), routed like the equalizer's stereo mode.
            if (! dynamics.idle())
            {
                const bool sc = target.dynamics.sidechain;
                const double i0 = sc ? sc0 : (phaseLinear ? dl : x0);
                const double i1 = sc ? sc1 : (phaseLinear ? dr : x1);
                switch (C > 1 ? target.stereo : StereoMode::Left)
                {
                    case StereoMode::Mid:
                    case StereoMode::Side:
                    {
                        double mid = 0.5 * (l + r), side = 0.5 * (l - r);
                        if (target.stereo == StereoMode::Side)
                            dynamics.process (0.5 * (i0 - i1), &side, 1);
                        else
                            dynamics.process (0.5 * (i0 + i1), &mid, 1);
                        l = mid + side;
                        r = mid - side;
                        break;
                    }
                    case StereoMode::Left:
                        dynamics.process (i0, &l, 1);
                        break;
                    case StereoMode::Right:
                        dynamics.process (i1, &r, 1);
                        break;
                    case StereoMode::Stereo:
                    case StereoMode::Count:
                    default:
                    {
                        double lr[2] = { l, r };
                        dynamics.process (0.5 * (i0 + i1), lr, 2);
                        l = lr[0];
                        r = lr[1];
                        break;
                    }
                }
            }

            // Adaptive bands, in series. Each detects on its routed input (or the routed sidechain) and
            // acts on its stereo route; a route change cross-fades (30 ms) from the active routing slot to
            // the other, whose band-pass states start clean. Idle bands are skipped unless listened to.
            double listen0 = 0.0, listen1 = 0.0;
            for (int k = 0; k < kNumAdaptiveBands; ++k)
            {
                auto& band = adaptive[(std::size_t) k];
                const auto& s = band.getSettings();
                const bool listened = listenCur.band == k;
                const StereoMode want = C > 1 ? s.stereo : StereoMode::Stereo;
                auto& rt = adRouting[(std::size_t) k];
                if (band.isIdle() && ! listened)
                {
                    adAsleep[(std::size_t) k] = true;
                    rt.route[(std::size_t) rt.active] = want;
                    rt.fading = false;
                    continue;
                }
                if (adAsleep[(std::size_t) k])
                {
                    band.reset(); // waking: no stale filter or detector state
                    adAsleep[(std::size_t) k] = false;
                    rt.route[(std::size_t) rt.active] = want;
                }
                if (! rt.fading && rt.route[(std::size_t) rt.active] != want)
                {
                    const int incoming = 1 - rt.active;
                    rt.route[(std::size_t) incoming] = want;
                    band.resetAudio (incoming);
                    rt.fading = true;
                    rt.pos = 0.0;
                }
                const int detSlot = rt.fading ? 1 - rt.active : rt.active;
                const StereoMode detRoute = rt.route[(std::size_t) detSlot];

                const double da = s.sidechain ? sc0 : l;
                const double db = s.sidechain ? sc1 : (C > 1 ? r : l);
                double det = 0.5 * (da + db); // Stereo and Mid: the mono sum
                if (detRoute == StereoMode::Side)
                    det = 0.5 * (da - db);
                else if (detRoute == StereoMode::Left)
                    det = da;
                else if (detRoute == StereoMode::Right)
                    det = db;
                band.detect (det);

                // The band's change on a route; exactly 0 at 0 dB, so a released band is bit-transparent.
                auto routeDelta = [&] (StereoMode route, int slot, double& cl, double& cr) {
                    const int lane = 2 * slot;
                    cl = cr = 0.0;
                    switch (route)
                    {
                        case StereoMode::Mid:   cl = cr = band.delta (lane, 0.5 * (l + r)); break;
                        case StereoMode::Side:  cl = band.delta (lane, 0.5 * (l - r)); cr = -cl; break;
                        case StereoMode::Left:  cl = band.delta (lane, l); break;
                        case StereoMode::Right: cr = band.delta (lane + 1, r); break;
                        case StereoMode::Stereo:
                        case StereoMode::Count:
                        default:
                            cl = band.delta (lane, l);
                            if (C > 1)
                                cr = band.delta (lane + 1, r);
                            break;
                    }
                };
                double cl = 0.0, cr = 0.0;
                routeDelta (rt.route[(std::size_t) rt.active], rt.active, cl, cr);
                if (rt.fading)
                {
                    double nl = 0.0, nr = 0.0;
                    routeDelta (rt.route[(std::size_t) (1 - rt.active)], 1 - rt.active, nl, nr);
                    rt.pos = std::min (1.0, rt.pos + adFadeStep);
                    cl += rt.pos * (nl - cl);
                    cr += rt.pos * (nr - cr);
                    if (rt.pos >= 1.0)
                    {
                        rt.active = 1 - rt.active;
                        rt.fading = false;
                    }
                }
                l += cl;
                r += cr;
                if (listened)
                {
                    if (listenCur.mode == ListenMode::AdaptiveDelta)
                    {
                        listen0 = cl;
                        listen1 = cr;
                    }
                    else
                    {
                        listen0 = band.detectorBandSample();
                        listen1 = listen0;
                    }
                }
            }
            // Gain compensation (programme analysis on the equalizer input) and output gain.
            gainComp.analyse (C > 1 ? 0.5 * (x0 + x1) : x0);
            gcLin = gcTargetLin + aGc * (gcLin - gcTargetLin);
            gOut = gOutTarget + aGain * (gOut - gOutTarget);
            const double g = gcLin * gOut;
            double o0 = l * g, o1 = r * g;
            if (characterOn)
                character.process (o0, o1, C); // Character (0.6.0): saturation after the curve and the gains

            // Bypass: the raw input, delayed by the playing latency.
            rawDelay[0][(std::size_t) rawWrite] = u0;
            rawDelay[1][(std::size_t) rawWrite] = u1;
            const auto ri = (std::size_t) ((rawWrite - latencyNow) & rawMask);
            const double b0 = rawDelay[0][ri], b1 = rawDelay[1][ri];
            rawWrite = (rawWrite + 1) & rawMask;
            if (bypassMix < bypassTarget)
                bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
            else if (bypassMix > bypassTarget)
                bypassMix = std::max (bypassTarget, bypassMix - bypassStep);
            if (bypassMix >= 1.0)
            {
                o0 = b0;
                o1 = b1;
            }
            else if (bypassMix > 0.0)
            {
                o0 += bypassMix * (b0 - o0);
                o1 += bypassMix * (b1 - o1);
            }

            // Listening: the output is replaced by the band-pass audition of the (latency-aligned) input,
            // or by what an adaptive band's detector hears or changes. 10 ms fades; a change of source
            // fades out completely before switching.
            if (auditionMix > 0.0 || listenCur.mode != ListenMode::Off || listenWanted.mode != ListenMode::Off)
            {
                const bool change = ! (listenCur == listenWanted);
                const double want = (change || listenCur.mode == ListenMode::Off) ? 0.0 : 1.0;
                if (auditionMix < want)
                    auditionMix = std::min (want, auditionMix + auditionStep);
                else if (auditionMix > want)
                    auditionMix = std::max (want, auditionMix - auditionStep);
                double a0 = listen0, a1 = listen1;
                if (listenCur.mode == ListenMode::BandPass)
                {
                    a0 = auditionFilters[0].process (phaseLinear ? dl : x0);
                    a1 = C > 1 ? auditionFilters[1].process (phaseLinear ? dr : x1) : 0.0;
                }
                if (auditionMix > 0.0)
                {
                    o0 += auditionMix * (a0 - o0);
                    o1 += auditionMix * (a1 - o1);
                }
                else if (change)
                {
                    listenCur = listenWanted; // silent: switch the source
                    for (auto& f : auditionFilters)
                        f.reset();
                }
            }

            // Phase switch: fade out, switch at silence (control tick), fade in.
            if (phaseFade == PhaseFade::Out)
                phaseGain = std::max (0.0, phaseGain - phaseStep);
            else if (phaseFade == PhaseFade::In)
            {
                phaseGain = std::min (1.0, phaseGain + phaseStep);
                if (phaseGain >= 1.0)
                    phaseFade = PhaseFade::None;
            }
            if (phaseGain < 1.0)
            {
                o0 *= phaseGain;
                o1 *= phaseGain;
            }

            channels[0][pos + i] = (float) o0;
            if (C > 1)
                channels[1][pos + i] = (float) o1;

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
        sampleCounter += (std::uint64_t) len;
        pos += len;
    }
    const double denom = (double) numSamples * C;
    telemetry.inputRmsDb = (float) powerToDb (sumIn / denom);
    telemetry.outputRmsDb = (float) powerToDb (sumOut / denom);
    telemetry.crossfading = fading;
    for (int k = 0; k < kNumAdaptiveBands; ++k)
    {
        telemetry.adaptiveGainDb[(std::size_t) k] = (float) adaptive[(std::size_t) k].gainDb();
        telemetry.adaptiveLevelDb[(std::size_t) k] = (float) adaptive[(std::size_t) k].detectorDb();
    }
    telemetry.gainCompDb = (float) amplitudeToDb (gcLin);
    for (int k = 0; k < kMaxBands; ++k)
        telemetry.dynamicGainDb[(std::size_t) k] = (float) dynamics.gainDb (k);
    telemetry.dynamicsActive = ! dynamics.idle();
    telemetry.sidechainPeak = (float) scPeak;
    telemetry.sidechainPresent = scChannels > 0;
    telemetry.latencySamples = getPlayingLatencySamples();
    telemetry.linearPlaying = phaseLinear;
    telemetry.naturalPlaying = phaseLinear && linear.playingNatural();
    telemetry.phaseSwitching = phaseFade != PhaseFade::None;
}

} // namespace zygote::eq::dsp