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

    template <typename Enum>
    Enum validEnum (Enum v, int count, Enum fallback) noexcept
    {
        const int i = static_cast<int> (v);
        return i >= 0 && i < count ? v : fallback;
    }
} // namespace

//==================================================================================================
void EqProcessor::Chain::configure (const StructureKey& k, const EqParameters& p, const ResolvedBands& r, double fs) noexcept
{
    key = k;
    int s = 0;
    for (int stage = 0; stage < kNumStereoModes; ++stage)
    {
        stageBegin[(std::size_t) stage] = s;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto i = (std::size_t) b;
            if (! key[i].active || key[i].placement != kStageOrder[(std::size_t) stage])
                continue;
            first[i] = s;
            count[i] = bandSectionCount (key[i].shape, key[i].slope);
            s += count[i];
        }
    }
    stageBegin[(std::size_t) kNumStereoModes] = s;
    numSections = s;
    setTargets (p, r);
    logF = logFTarget;
    gain = gainTarget;
    logQ = logQTarget;
    ramping.fill (false);
    resting.fill (false);
    live.fill (false);
    stageRamping.fill (false);
    anyRamping = false;
    for (int b = 0; b < kNumBands; ++b)
        if (key[(std::size_t) b].active)
            designBandSections (b, fs, false);
    pack();
}

void EqProcessor::Chain::setTargets (const EqParameters& p, const ResolvedBands& r) noexcept
{
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto i = (std::size_t) b;
        const auto& s = p.bands[i];
        if (! s.active() && key[i].active)
            continue; // on its way out: it keeps its last values during the cross-fade
        logFTarget[i] = std::log (s.frequency);
        gainTarget[i] = r.gainDb[i];
        logQTarget[i] = std::log (r.q[i]);
    }
}

void EqProcessor::Chain::designBandSections (int band, double fs, bool ramp) noexcept
{
    const auto b = (std::size_t) band;
    BandSettings s;
    s.shape = key[b].shape;
    s.slope = key[b].slope;
    s.frequency = std::exp (logF[b]);
    BandDesign d;
    designBand (s, gain[b], std::exp (logQ[b]), fs, d);
    for (int k = 0; k < count[b]; ++k)
    {
        const auto i = (std::size_t) (first[b] + k);
        const bool rest = k >= d.count; // 0 dB: the identity
        Coefficients next;
        if (rest)
        {
            if (! live[i])
                continue; // already resting
            next = cur[i];
            next.c[3] = 1.0;
            next.c[4] = next.c[5] = 0.0;
        }
        else
        {
            const auto svf = SvfCoefficients::fromBiquad (d.digital[(std::size_t) k]);
            next.c[0] = svf.c1;
            next.c[1] = svf.c2;
            next.c[2] = svf.c3;
            next.c[3] = svf.m0;
            next.c[4] = svf.m1;
            next.c[5] = svf.m2;
        }
        if (! ramp)
        {
            cur[i] = goal[i] = next;
            live[i] = ! rest;
            if (rest)
                state[i] = {};
            continue;
        }
        if (! live[i])
        {
            // Leaves rest: starts as the identity at its own frequency, with clean states.
            cur[i] = next;
            cur[i].c[3] = 1.0;
            cur[i].c[4] = cur[i].c[5] = 0.0;
            state[i] = {};
            live[i] = true;
        }
        goal[i] = next;
        for (int c = 0; c < 6; ++c)
            step[i].c[c] = (next.c[c] - cur[i].c[c]) / kControlInterval;
        ramping[i] = true;
        resting[i] = rest;
    }
}

void EqProcessor::Chain::finishRamps() noexcept
{
    if (! anyRamping)
        return;
    for (int i = 0; i < numSections; ++i)
    {
        const auto s = (std::size_t) i;
        if (! ramping[s])
            continue;
        cur[s] = goal[s]; // land exactly
        ramping[s] = false;
        if (resting[s])
        {
            live[s] = false; // identity sections keep zero state, so skipping them is exact
            resting[s] = false;
            state[s] = {};
        }
    }
    stageRamping.fill (false);
    anyRamping = false;
}

void EqProcessor::Chain::tick (double a, double fs) noexcept
{
    const bool repack = anyRamping;
    finishRamps();
    rampAt = 0;
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto i = (std::size_t) b;
        if (! key[i].active)
            continue;
        bool moving = false;
        auto follow = [a, &moving] (double& value, double wanted, double tolerance) {
            if (value == wanted)
                return;
            value = wanted + a * (value - wanted);
            if (std::abs (value - wanted) < tolerance)
                value = wanted; // lands exactly, so a band returning to 0 dB becomes the identity again
            moving = true;
        };
        follow (logF[i], logFTarget[i], kSnapLog);
        follow (gain[i], gainTarget[i], kSnapDb);
        follow (logQ[i], logQTarget[i], kSnapLog);
        if (moving)
            designBandSections (b, fs, true);
    }
    for (int stage = 0; stage < kNumStereoModes; ++stage)
        for (int s = stageBegin[(std::size_t) stage]; s < stageBegin[(std::size_t) stage + 1]; ++s)
            if (ramping[(std::size_t) s])
            {
                stageRamping[(std::size_t) stage] = true;
                anyRamping = true;
                break;
            }
    if (repack || anyRamping)
        pack();
}

void EqProcessor::Chain::pack() noexcept
{
    int group = 0, n = 0;
    for (int stage = 0; stage < kNumStereoModes; ++stage)
    {
        const auto st = (std::size_t) stage;
        packedAt[st] = group * 24;
        slotAt[st] = n;
        int live4 = 0;
        for (int i = stageBegin[st]; i < stageBegin[st + 1]; ++i)
        {
            if (! live[(std::size_t) i])
                continue;
            double* g = packed.data() + (group + live4 / 4) * 24;
            if (live4 % 4 == 0)
                std::fill (g, g + 24, 0.0);
            for (int c = 0; c < 6; ++c)
                g[c * 4 + live4 % 4] = cur[(std::size_t) i].c[c];
            slot[(std::size_t) n++] = i;
            ++live4;
        }
        liveCount[st] = live4;
        group += (live4 + 3) / 4;
    }
}

void EqProcessor::Chain::resetState() noexcept
{
    state.fill ({});
}

void EqProcessor::Chain::runStage (int stage, const double* const* in, double* const* out, int lanes, int lane, int n) noexcept
{
    const auto st = (std::size_t) stage;
    static_assert (sizeof (LaneState) == 4 * sizeof (double), "the kernel addresses the states as four doubles per section");
    if (! stageRamping[st])
    {
        const simd::SvfCascade cascade { packed.data() + packedAt[st], reinterpret_cast<double*> (state.data()), slot.data() + slotAt[st], liveCount[st] };
        kernel (cascade, lanes, lane, in, out, n);
        return;
    }
    // Something moves: section by section in the same order, coefficients ramped sample by sample.
    for (int l = 0; l < lanes; ++l)
        if (out[l] != in[l])
            std::copy (in[l], in[l] + n, out[l]);
    for (int i = stageBegin[st]; i < stageBegin[st + 1]; ++i)
    {
        const auto s = (std::size_t) i;
        if (! live[s])
            continue;
        for (int l = 0; l < lanes; ++l)
        {
            const int k = lanes == 2 ? l : lane;
            double* x = out[l];
            const double* from = cur[s].c;
            double c0 = from[0], c1 = from[1], c2 = from[2], c3 = from[3], c4 = from[4], c5 = from[5];
            double s1 = state[s].s1[k], s2 = state[s].s2[k];
            const bool moves = ramping[s];
            const double* d = step[s].c;
            for (int t = 0; t < n; ++t)
            {
                if (moves)
                {
                    // Position times step, not a running sum: the same bits however the host cuts its blocks.
                    const double at = (double) (rampAt + t + 1);
                    c0 = from[0] + at * d[0];
                    c1 = from[1] + at * d[1];
                    c2 = from[2] + at * d[2];
                    c3 = from[3] + at * d[3];
                    c4 = from[4] + at * d[4];
                    c5 = from[5] + at * d[5];
                }
                const double v = x[t];
                const double v3 = v - s2;
                const double v1 = c0 * s1 + c1 * v3;
                const double v2 = s2 + c1 * s1 + c2 * v3;
                s1 = 2.0 * v1 - s1;
                s2 = 2.0 * v2 - s2;
                x[t] = c3 * v + c4 * v1 + c5 * v2;
            }
            state[s].s1[k] = s1;
            state[s].s2[k] = s2;
        }
    }
}

void EqProcessor::Chain::run (const double* const* in, double* const* out, int n) noexcept
{
    const int lanes = numChannels > 1 ? 2 : 1;
    for (int l = 0; l < kMaxChannels; ++l)
        if (out[l] != in[l])
            std::copy (in[l], in[l] + n, out[l]);
    auto used = [this] (int stage) { return liveCount[(std::size_t) stage] > 0 || stageRamping[(std::size_t) stage]; };
    // kStageOrder: Stereo, Left, Right, Mid, Side.
    if (used (0))
        runStage (0, out, out, lanes, 0, n);
    if (lanes == 1)
    {
        // Mono: Left, Right and Mid mean the only channel there is; a side signal does not exist.
        for (int stage : { 1, 2, 3 })
            if (used (stage))
                runStage (stage, out, out, 1, 0, n);
        rampAt += n;
        return;
    }
    if (used (1))
        runStage (1, out, out, 1, 0, n);
    if (used (2))
    {
        double* right[1] = { out[1] };
        runStage (2, right, right, 1, 1, n);
    }
    if (used (3) || used (4))
    {
        std::array<double, kControlInterval> mid, side;
        for (int i = 0; i < n; ++i)
        {
            mid[(std::size_t) i] = 0.5 * (out[0][i] + out[1][i]);
            side[(std::size_t) i] = 0.5 * (out[0][i] - out[1][i]);
        }
        double* m[1] = { mid.data() };
        double* s[1] = { side.data() };
        if (used (3))
            runStage (3, m, m, 1, 0, n);
        if (used (4))
            runStage (4, s, s, 1, 0, n);
        for (int i = 0; i < n; ++i)
        {
            out[0][i] = mid[(std::size_t) i] + side[(std::size_t) i];
            out[1][i] = mid[(std::size_t) i] - side[(std::size_t) i];
        }
    }
    rampAt += n;
}

void EqProcessor::Chain::runSolo (int band, std::array<std::array<double, 4>, kMaxBandSections>& states, double* const* x, int lanes, int at, int n) const noexcept
{
    const auto b = (std::size_t) band;
    if (! key[b].active)
        return;
    for (int k = 0; k < count[b]; ++k)
    {
        const auto i = (std::size_t) (first[b] + k);
        if (! live[i])
        {
            states[(std::size_t) k] = {}; // at rest it remembers nothing
            continue;
        }
        for (int lane = 0; lane < lanes; ++lane)
        {
            double& s1 = states[(std::size_t) k][(std::size_t) (2 * lane)];
            double& s2 = states[(std::size_t) k][(std::size_t) (2 * lane + 1)];
            for (int t = 0; t < n; ++t)
            {
                double c[6];
                const double p = ramping[i] ? (double) (at + t + 1) : 0.0;
                for (int j = 0; j < 6; ++j)
                    c[j] = cur[i].c[j] + p * step[i].c[j];
                const double v = x[lane][t], v3 = v - s2;
                const double v1 = c[0] * s1 + c[1] * v3;
                const double v2 = s2 + c[1] * s1 + c[2] * v3;
                s1 = 2.0 * v1 - s1;
                s2 = 2.0 * v2 - s2;
                x[lane][t] = c[3] * v + c[4] * v1 + c[5] * v2;
            }
        }
    }
}

//==================================================================================================
EqProcessor::StructureKey EqProcessor::keyFor (const EqParameters& p) noexcept
{
    StructureKey k {};
    for (std::size_t b = 0; b < k.size(); ++b)
    {
        const auto& s = p.bands[b];
        if (s.active())
            k[b] = { true, s.shape, effectiveSlope (s.shape, s.slope), s.placement };
    }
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
    phaseStep = 1.0 / (kPhaseFadeSeconds * fs);
    listenStep = 1.0 / (kListenFadeSeconds * fs);
    aGc = onePoleCoefficient (kGainCompTauSeconds, fs);
    gcInterval = (std::uint64_t) std::max (1.0, kGainCompUpdateSeconds * fs);
    const auto ticks = (std::uint64_t) std::ceil (kSolveIntervalSeconds * fs / kControlInterval);
    solveInterval = std::max<std::uint64_t> (1, ticks) * kControlInterval;
    for (auto& h : history)
        h.assign ((std::size_t) kPreRollSamples, 0.0);

    linear.prepare (fs, preparedChannels);
    dynamics.prepare (fs);
    dynamicBands.prepare (fs);
    spectral.prepare (fs);
    maxLookAhead = (int) std::lround (0.010 * fs);
    for (auto& a : analytic)
        a.prepare (fs, maxLookAhead);
    gainComp.prepare (fs);
    character.prepare (fs);
    int size = 1;
    while (size < LinearPhaseEngine::maxFirLength (fs) / 2 + kControlInterval + 1)
        size <<= 1;
    for (auto* bank : { &rawDelay, &scDelay, &inDelay })
        for (auto& d : *bank)
            d.assign ((std::size_t) size, 0.0);
    rawMask = size - 1;

    // Wavefront block kernel where AVX2 is available (identical results to the per-sample path).
    for (auto& c : chains)
        c.kernel = simd::hasAvx2() ? &simd::svfBlockAvx2 : &simd::svfBlockScalar;

    prepared = true;
    target = sanitised (target);
    reset();
    if (isFirPhase (target.phase))
    {
        // No audio runs yet: the first response is designed here, so playback starts in the wanted phase.
        linear.designNow (target, target.linearQuality, target.phase == PhaseMode::Natural);
        phaseLinear = true;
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

    // Playback starts with the right curve.
    resolved = resolveBands (target);
    everSolved = true;
    parametersDirty = false;
    const auto key = keyFor (target);
    for (auto& c : chains)
    {
        c.numChannels = preparedChannels;
        c.configure (key, target, resolved, fs);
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

    dynamics.reset();
    dynamicBands.reset();
    spectral.reset();
    analyticLive = { false, false };
    heardLatency = -1;

    gainComp.reset();
    gainComp.setMode (static_cast<GainCompensator::Mode> (static_cast<int> (target.gainComp)), target.gainCompLoudness);
    gainComp.setDesign (makeDesign (target, fs));
    gcDirty = false;
    lastGcUpdate = 0;
    gcLin = gcTargetLin = dbToAmplitude (gainComp.compensationDb());

    listenCur = listenWanted;
    listenMix = listenCur.mode != Listening::Mode::Off ? 1.0 : 0.0;
    for (auto& channel : listenFilters)
        for (auto& f : channel)
            f.reset();
    updateListenFilter (true);
    solo = {};

    for (auto* bank : { &rawDelay, &scDelay, &inDelay })
        for (auto& d : *bank)
            std::fill (d.begin(), d.end(), 0.0);
    rawWrite = 0;
    telemetry = {};
}

EqParameters EqProcessor::sanitised (const EqParameters& p) const noexcept
{
    EqParameters q = p;
    for (auto& b : q.bands)
    {
        b.frequency = std::clamp (sanitise (b.frequency), kMinBandHz, kMaxBandHz);
        b.gainDb = std::clamp (sanitise (b.gainDb), -kMaxBandGainDb, kMaxBandGainDb);
        b.shape = validEnum (b.shape, kNumBandShapes, BandShape::Bell);
        b.q = std::clamp (sanitise (b.q), kMinBandQ, maxQFor (b.shape));
        b.slope = effectiveSlope (b.shape, std::clamp (b.slope, 6, kMaxSlope));
        b.placement = validEnum (b.placement, kNumStereoModes, StereoMode::Stereo);
        b.rangeDb = std::clamp (sanitise (b.rangeDb), -kMaxBandGainDb, kMaxBandGainDb);
        b.detection = validEnum (b.detection, kNumBandDetections, BandDetection::Auto);
        b.thresholdDb = std::clamp (sanitise (b.thresholdDb), -90.0, 24.0);
        b.attackMs = std::clamp (sanitise (b.attackMs), 0.5, 200.0);
        b.releaseMs = std::clamp (sanitise (b.releaseMs), 5.0, 3000.0);
        b.speed = std::clamp (sanitise (b.speed), 0.125, 8.0);
        b.steepness = std::clamp (sanitise (b.steepness), dynamics::kMinSlope, dynamics::kMaxSlope);
        b.offsetDb = std::clamp (sanitise (b.offsetDb), -24.0, 24.0);
        const double end1 = std::clamp (sanitise (b.detectLowHz), kMinBandHz, kMaxBandHz), end2 = std::clamp (sanitise (b.detectHighHz), kMinBandHz, kMaxBandHz);
        b.detectLowHz = std::min (end1, end2); // two ends of one region, whichever is which
        b.detectHighHz = std::max (std::max (end1, end2), b.detectLowHz * 1.06);
        b.spectral = validEnum (b.spectral, kNumBandSpectrals, BandSpectral::Off);
        if (preparedChannels < 2 && b.placement == StereoMode::Side)
            b.on = false; // mono has no side signal
        else if (preparedChannels < 2)
            b.placement = StereoMode::Stereo;
    }
    q.model = validEnum (p.model, kNumGainModels, GainModel::Sum);
    q.scale = std::clamp (sanitise (p.scale), 0.0, 2.0);
    q.phase = isFirPhase (p.phase) ? p.phase : PhaseMode::Minimum; // mixed phase is not offered
    q.linearQuality = validEnum (p.linearQuality, kNumLinearQualities, LinearQuality::High);
    q.gainComp = validEnum (p.gainComp, kNumGainCompModes, GainCompMode::Off);
    q.inputGainDb = std::clamp (sanitise (p.inputGainDb), -36.0, 36.0);
    q.outputGainDb = std::clamp (sanitise (p.outputGainDb), -36.0, 36.0);
    q.character = validEnum (p.character, kNumCharacterModes, CharacterMode::Clean);
    q.driveDb = std::clamp (sanitise (p.driveDb), 0.0, 24.0);
    return q;
}

void EqProcessor::setParameters (const EqParameters& p) noexcept
{
    const EqParameters q = sanitised (p);
    if (! sameCurve (q, target))
        parametersDirty = true;
    target = q;
    gInTarget = dbToAmplitude (target.inputGainDb);
    gOutTarget = dbToAmplitude (target.outputGainDb);
    if (! prepared)
    {
        gIn = gInTarget;
        gOut = gOutTarget;
    }
}

void EqProcessor::setListening (const Listening& l) noexcept
{
    listenWanted = l;
    listenWanted.frequency = std::clamp (sanitise (l.frequency), 20.0, 0.45 * fs);
    listenWanted.q = std::clamp (sanitise (l.q), 0.3, 20.0);
    if ((l.mode == Listening::Mode::Band || l.mode == Listening::Mode::Trigger || l.mode == Listening::Mode::Change) && (l.band < 0 || l.band >= kNumBands))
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

bool EqProcessor::serviceLinearPhase (const EqParameters& p) noexcept
{
    return prepared && linear.service (sanitised (p));
}

void EqProcessor::startCrossfade (const StructureKey& key) noexcept
{
    auto& next = chains[(std::size_t) (1 - activeChain)];
    next.numChannels = preparedChannels;
    next.configure (key, target, resolved, fs);
    next.resetState();
    if (phaseLinear)
    {
        activeChain = 1 - activeChain; // nobody hears it: the new structure takes over at once
        return;
    }
    // Warm-up on the recent input so the new chain starts with settled filter states.
    warmUp (next);
    fading = true;
    fade = 0.0;
}

void EqProcessor::warmUp (Chain& chain) noexcept
{
    // The input history, oldest first (eqBuf2 is free at a control tick).
    for (int done = 0; done < kPreRollSamples; done += kControlInterval)
    {
        for (int i = 0; i < kControlInterval; ++i)
        {
            const auto idx = (std::size_t) ((historyWrite + done + i) % kPreRollSamples);
            eqBuf2[0][(std::size_t) i] = history[0][idx];
            eqBuf2[1][(std::size_t) i] = preparedChannels > 1 ? history[1][idx] : 0.0;
        }
        double* io[kMaxChannels] = { eqBuf2[0].data(), eqBuf2[1].data() };
        chain.run (io, io, kControlInterval);
    }
}

void EqProcessor::updateListenFilter (bool snap) noexcept
{
    double f = listenCur.frequency, q = listenCur.q;
    int kind = 0; // band-pass, low-pass, high-pass
    const auto& own = target.bands[(std::size_t) std::max (0, listenCur.band)];
    const bool elsewhere = own.freeDetection && ! own.classic && own.spectral == BandSpectral::Off, tilt = own.shape == BandShape::Tilt || own.shape == BandShape::FlatTilt;
    if (listenCur.mode == Listening::Mode::Trigger && (elsewhere || (tilt && own.spectral == BandSpectral::Off)))
    {
        // A region of its own: a high-pass and a low-pass. A tilt hears everything.
        const auto& b = own;
        const auto low = SvfCoefficients::fromBiquad (elsewhere ? design::highPass (std::clamp (b.detectLowHz, 10.0, 0.4 * fs), 0.7071, fs) : BiquadCoefficients::identity());
        const auto high = SvfCoefficients::fromBiquad (elsewhere ? design::lowPass (std::clamp (b.detectHighHz, 20.0, 0.45 * fs), 0.7071, fs) : BiquadCoefficients::identity());
        for (auto& channel : listenFilters)
        {
            channel[0].setCoefficients (low);
            channel[1].setCoefficients (high);
        }
        return;
    }
    if (listenCur.mode == Listening::Mode::Band || listenCur.mode == Listening::Mode::Trigger)
    {
        const auto& b = target.bands[(std::size_t) listenCur.band];
        f = std::clamp (b.frequency, 20.0, 0.45 * fs);
        q = std::clamp (b.q, 0.5, 12.0);
        if (b.shape == BandShape::LowShelf || b.shape == BandShape::LowCut)
            kind = 1;
        else if (b.shape == BandShape::HighShelf || b.shape == BandShape::HighCut)
            kind = 2;
        else if (tilt)
            q = 0.5;
    }
    else if (listenCur.mode != Listening::Mode::Region)
        return;
    const double lf = std::log (f), lq = std::log (q);
    listenLogF = snap ? lf : lf + aSmooth * (listenLogF - lf);
    listenLogQ = snap ? lq : lq + aSmooth * (listenLogQ - lq);
    if (std::abs (listenLogF - lf) < 1.0e-6)
        listenLogF = lf;
    if (std::abs (listenLogQ - lq) < 1.0e-6)
        listenLogQ = lq;
    const double fc = std::exp (listenLogF);
    // Two equal sections, 12 dB/oct on each side of a band-pass (0.64 keeps its -3 dB width), 24 dB/oct for the others.
    const auto c = SvfCoefficients::fromBiquad (kind == 0   ? design::bandPass (fc, 0.64 * std::exp (listenLogQ), fs)
                                                : kind == 1 ? design::lowPass (fc, 0.7071, fs)
                                                            : design::highPass (fc, 0.7071, fs));
    for (auto& channel : listenFilters)
        for (auto& s : channel)
            s.setCoefficients (c);
}

void EqProcessor::controlTick() noexcept
{
    const bool due = target.model != GainModel::Exact || sampleCounter - lastSolveSample >= solveInterval;
    if (parametersDirty && (! everSolved || due))
    {
        resolved = resolveBands (target);
        lastSolveSample = sampleCounter;
        everSolved = true;
        parametersDirty = false;
        gcDirty = true;
        for (int c = 0; c < 2; ++c)
            if (c == activeChain || fading)
                chains[(std::size_t) c].setTargets (target, resolved);
    }
    if (! fading)
    {
        // Changes of structure wait for the end of a running cross-fade.
        const auto key = keyFor (target);
        if (! (chains[(std::size_t) activeChain].key == key))
            startCrossfade (key);
    }
    for (int c = 0; c < 2; ++c)
        if (c == activeChain || fading)
            chains[(std::size_t) c].tick (aSmooth, fs);

    // Phase engine: responses arrive from the service thread; latency changes switch at silence.
    const bool wantLinear = isFirPhase (target.phase);
    linear.setTarget (wantLinear, target.linearQuality, target.phase == PhaseMode::Natural);
    linear.setCrossFeeding (wantLinear && target.hasPlacedBands());
    linear.tick();
    if (phaseFade == PhaseFade::None)
    {
        if (switchGate && ((wantLinear && linear.switchPending()) || (! wantLinear && phaseLinear)))
            phaseFade = PhaseFade::Out;
    }
    else if (phaseFade == PhaseFade::Out && phaseGain <= 0.0)
    {
        if (wantLinear && linear.switchPending())
        {
            linear.commitSwitch();
            phaseLinear = true;
            if (fading)
            {
                activeChain = 1 - activeChain;
                fading = false;
            }
        }
        else if (! wantLinear && phaseLinear)
        {
            // The cascades did not run while the FIR played: clean states, warmed up on the recent input.
            linear.stopPlaying();
            phaseLinear = false;
            auto& chain = chains[(std::size_t) activeChain];
            chain.resetState();
            warmUp (chain);
        }
        phaseFade = PhaseFade::In;
    }

    if (listenSwitch)
    {
        // Silent since the last sample: another source, from the start of a control interval on.
        listenSwitch = false;
        listenCur = listenWanted;
        for (auto& channel : listenFilters)
            for (auto& f : channel)
                f.reset();
        updateListenFilter (true);
        solo = {};
    }
    dynamics.configure (target.bands, target.scale);
    if (! dynamics.idle())
        dynamics.tick();
    // While a FIR delays the sound, the detectors of the new bands hear it earlier.
    const int lookAhead = phaseLinear ? std::min (linear.latencySamples(), maxLookAhead) : 0;
    dynamicBands.configure (target.bands, target.scale, lookAhead);
    // With another latency the detectors read another moment from one sample to the next, and after a reset nothing at first.
    const int latencyHeard = phaseLinear ? linear.latencySamples() : 0, empty = heardLatency < 0 ? latencyHeard - lookAhead : 0;
    const bool jumps = latencyHeard != heardLatency;
    heardLatency = latencyHeard;
    if (jumps)
        dynamicBands.distrust (empty);
    if (! dynamicBands.idle())
        dynamicBands.tick();
    spectral.setSolo (listenCur.mode == Listening::Mode::Change ? listenCur.band : -1);
    spectral.configure (target.bands, target.scale, lookAhead);
    if (jumps)
        spectral.distrust (empty);
    if (! spectral.idle())
        spectral.tick();
    updateListenFilter (false);
    character.set (target.character, target.driveDb);

    gainComp.setMode (static_cast<GainCompensator::Mode> (static_cast<int> (target.gainComp)), target.gainCompLoudness);
    if (gcDirty && target.gainComp != GainCompMode::Off && ! gcFollow && sampleCounter - lastGcUpdate >= gcInterval)
    {
        gainComp.setDesign (makeDesign (target, fs));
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

void EqProcessor::runSolo (int band, const double* const* in, int channels, int n) noexcept
{
    // The signal through this band alone; what is heard is its difference from the signal itself.
    const auto place = channels > 1 ? target.bands[(std::size_t) band].placement : StereoMode::Left;
    double part[2][kControlInterval];
    double* x[2] { soloBuf[0].data(), soloBuf[1].data() };
    for (int c = 0; c < channels; ++c)
        std::copy (in[c], in[c] + n, x[c]);
    if (channels < 2)
        std::fill (x[1], x[1] + n, 0.0);
    double* lanes[2] { x[0], x[1] };
    int count = 1;
    switch (place)
    {
        case StereoMode::Stereo: count = 2; break;
        case StereoMode::Mid:
        case StereoMode::Side:
            for (int i = 0; i < n; ++i)
            {
                part[0][i] = 0.5 * (x[0][i] + x[1][i]);
                part[1][i] = 0.5 * (x[0][i] - x[1][i]);
            }
            lanes[0] = place == StereoMode::Mid ? part[0] : part[1];
            break;
        case StereoMode::Right: lanes[0] = x[1]; break;
        case StereoMode::Left:
        case StereoMode::Count: break;
    }
    // Where the ramps of this control interval are (while a FIR plays the chains do not run, so they do not know).
    const auto& chain = chains[(std::size_t) (fading ? 1 - activeChain : activeChain)];
    chain.runSolo (band, solo.curve, lanes, count, (int) (sampleCounter % kControlInterval), n);
    if (dynamics.gainDb (band) == 0.0 && ! dynamics.isRunning (band))
        solo.classic = {};
    dynamics.processSolo (band, solo.classic, lanes, count, n);
    dynamicBands.processSolo (band, solo.moving, lanes, count, n);
    spectral.processSolo (lanes, count, n);
    if (place == StereoMode::Mid || place == StereoMode::Side)
        for (int i = 0; i < n; ++i)
        {
            x[0][i] = part[0][i] + part[1][i];
            x[1][i] = part[0][i] - part[1][i];
        }
}

void EqProcessor::process (float* const* channels, int numChannels, int numSamples, const float* const* sidechain,
                           int sidechainChannels) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    const int scChannels = sidechain != nullptr ? std::clamp (sidechainChannels, 0, kMaxChannels) : 0;
    if (numSamples <= 0 || C <= 0)
        return;
    ScopedFlushDenormals noDenormals;

    telemetry = {};
    double scPeak = 0.0, sumIn = 0.0, sumOut = 0.0;
    double peakIn[2] { 0.0, 0.0 }, peakOut[2] { 0.0, 0.0 };
    const double bypassTarget = target.bypass ? 1.0 : 0.0;

    int pos = 0;
    while (pos < numSamples)
    {
        if (sampleCounter % kControlInterval == 0)
            controlTick();
        const int len = std::min ((int) (kControlInterval - (int) (sampleCounter % kControlInterval)), numSamples - pos);
        const int latencyNow = phaseLinear ? linear.latencySamples() : 0; // changes only at control ticks

        // Input, history, and the raw input and sidechain aligned with what plays.
        for (int i = 0; i < len; ++i)
        {
            const auto k = (std::size_t) i;
            gIn = gIn == gInTarget ? gIn : gInTarget + aGain * (gIn - gInTarget);
            const double u0 = sanitise ((double) channels[0][pos + i]);
            const double u1 = C > 1 ? sanitise ((double) channels[1][pos + i]) : 0.0;
            const double s0 = scChannels > 0 ? sanitise ((double) sidechain[0][pos + i]) : 0.0;
            const double s1 = scChannels > 1 ? sanitise ((double) sidechain[1][pos + i]) : s0;
            xBuf[0][k] = u0 * gIn;
            xBuf[1][k] = u1 * gIn;
            history[0][(std::size_t) historyWrite] = xBuf[0][k];
            if (preparedChannels > 1)
                history[1][(std::size_t) historyWrite] = xBuf[1][k];
            historyWrite = (historyWrite + 1) % kPreRollSamples;
            rawDelay[0][(std::size_t) rawWrite] = u0;
            rawDelay[1][(std::size_t) rawWrite] = u1;
            scDelay[0][(std::size_t) rawWrite] = s0;
            scDelay[1][(std::size_t) rawWrite] = s1;
            inDelay[0][(std::size_t) rawWrite] = xBuf[0][k];
            inDelay[1][(std::size_t) rawWrite] = xBuf[1][k];
            const auto from = (std::size_t) ((rawWrite - latencyNow) & rawMask);
            rawBuf[0][k] = rawDelay[0][from];
            rawBuf[1][k] = rawDelay[1][from];
            scBuf[0][k] = scDelay[0][from];
            scBuf[1][k] = scDelay[1][from];
            rawWrite = (rawWrite + 1) & rawMask;
            scPeak = std::max (scPeak, std::max (std::abs (s0), std::abs (s1)));
            peakIn[0] = std::max (peakIn[0], std::abs (xBuf[0][k])); // with the input gain: what goes into the curve
            peakIn[1] = std::max (peakIn[1], std::abs (xBuf[1][k]));
            sumIn += u0 * u0 + u1 * u1;
        }

        // The static curve.
        const double* xin[kMaxChannels] = { xBuf[0].data(), xBuf[1].data() };
        double* wet[kMaxChannels] = { wetBuf[0].data(), wetBuf[1].data() };
        double* dry[kMaxChannels] = { dryBuf[0].data(), dryBuf[1].data() };
        double* eq[kMaxChannels] = { eqBuf[0].data(), eqBuf[1].data() };
        // The FIR receives the input whenever it is wanted, so its history is warm before it takes over.
        linear.process (xin, wet, dry, C, len);
        if (phaseLinear)
            for (int c = 0; c < C; ++c)
                std::copy (wet[c], wet[c] + len, eq[c]);
        else
        {
            chains[(std::size_t) activeChain].run (xin, eq, len);
            if (fading)
            {
                double* other[kMaxChannels] = { eqBuf2[0].data(), eqBuf2[1].data() };
                chains[(std::size_t) (1 - activeChain)].run (xin, other, len);
                // Equal-gain cross-fade: both chains carry the same signal through similar filters.
                for (int i = 0; i < len; ++i)
                {
                    fade = std::min (1.0, fade + fadeStep);
                    for (int c = 0; c < C; ++c)
                        eq[c][i] += fade * (other[c][i] - eq[c][i]);
                }
                if (fade >= 1.0)
                {
                    activeChain = 1 - activeChain;
                    fading = false;
                }
            }
        }
        const double* aligned[kMaxChannels] = { phaseLinear ? dry[0] : xin[0], phaseLinear ? dry[1] : xin[1] };

        // The moving part of the dynamic bands.
        const bool change = listenCur.mode == Listening::Mode::Change && listenCur.band >= 0;
        if (change)
            runSolo (listenCur.band, aligned, C, len); // before the bands themselves: their ramps start here
        if (! dynamics.idle())
        {
            const double* sc[kMaxChannels] = { scBuf[0].data(), scBuf[1].data() };
            dynamics.process (aligned, sc, eq, C, len);
        }
        if (! dynamicBands.idle() || ! spectral.idle())
        {
            const int early = latencyNow - (phaseLinear ? std::min (latencyNow, maxLookAhead) : 0);
            for (int source = 0; source < 2; ++source)
            {
                auto& a = analytic[(std::size_t) source];
                const bool used = dynamicBands.uses (source == 1) || spectral.uses (source == 1);
                if (used && ! analyticLive[(std::size_t) source])
                    a.reset();
                analyticLive[(std::size_t) source] = used;
                if (! used)
                    continue;
                const auto& from = source == 1 ? scDelay : inDelay;
                for (int c = 0; c < C; ++c)
                    for (int i = 0; i < len; ++i)
                        earlyBuf[(std::size_t) c][(std::size_t) i] = std::clamp (from[(std::size_t) c][(std::size_t) ((rawWrite - len + i - early) & rawMask)], -64.0, 64.0); // a wild sample must not outlast itself
                a.push (earlyBuf[0].data(), C > 1 ? earlyBuf[1].data() : nullptr, len);
            }
            if (! dynamicBands.idle())
                dynamicBands.process (analytic[0], analytic[1], eq, C, len);
            if (! spectral.idle())
                spectral.process (analytic[0], analytic[1], eq, C, len);
        }
        else
            analyticLive = { false, false };
        if (gainComp.analysing())
            for (int i = 0; i < len; ++i)
                gainComp.analyse (C > 1 ? 0.5 * (xBuf[0][(std::size_t) i] + xBuf[1][(std::size_t) i]) : xBuf[0][(std::size_t) i]);

        const bool characterOn = character.active();
        const bool plain = ! characterOn && phaseFade == PhaseFade::None && phaseGain >= 1.0 && listenMix <= 0.0
                           && listenCur.mode == Listening::Mode::Off && listenWanted.mode == Listening::Mode::Off
                           && bypassMix == bypassTarget && bypassMix <= 0.0 && gcLin == gcTargetLin && gOut == gOutTarget;
        if (plain)
        {
            const double g = gcLin * gOut;
            for (int c = 0; c < C; ++c)
                for (int i = 0; i < len; ++i)
                {
                    const double o = eq[c][i] * g;
                    channels[c][pos + i] = (float) o;
                    peakOut[c] = std::max (peakOut[c], std::abs (o));
                    sumOut += o * o;
                }
        }
        else
            for (int i = 0; i < len; ++i)
            {
                const auto k = (std::size_t) i;
                const double l = eq[0][i], r = C > 1 ? eq[1][i] : 0.0;
                gcLin = std::abs (gcLin - gcTargetLin) < 1.0e-9 ? gcTargetLin : gcTargetLin + aGc * (gcLin - gcTargetLin);
                gOut = std::abs (gOut - gOutTarget) < 1.0e-9 ? gOutTarget : gOutTarget + aGain * (gOut - gOutTarget);
                const double g = gcLin * gOut;
                double o0 = l * g, o1 = r * g;
                if (characterOn)
                    character.process (o0, o1, C); // saturation after the curve and the gains

                // Bypass: the raw input, delayed by the playing latency.
                if (bypassMix < bypassTarget)
                    bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
                else if (bypassMix > bypassTarget)
                    bypassMix = std::max (bypassTarget, bypassMix - bypassStep);
                if (bypassMix >= 1.0)
                {
                    o0 = rawBuf[0][k];
                    o1 = rawBuf[1][k];
                }
                else if (bypassMix > 0.0)
                {
                    o0 += bypassMix * (rawBuf[0][k] - o0);
                    o1 += bypassMix * (rawBuf[1][k] - o1);
                }

                // Listening replaces the output (10 ms fades; another source fades out completely before it switches).
                if (listenMix > 0.0 || listenCur.mode != Listening::Mode::Off || listenWanted.mode != Listening::Mode::Off)
                {
                    const bool source = listenCur.mode != listenWanted.mode || listenCur.band != listenWanted.band;
                    if (! source)
                        listenCur = listenWanted; // a region follows the mouse
                    const double want = source || listenCur.mode == Listening::Mode::Off ? 0.0 : 1.0;
                    listenMix = listenMix < want ? std::min (want, listenMix + listenStep) : std::max (want, listenMix - listenStep);
                    if (listenMix > 0.0)
                    {
                        double a0 = aligned[0][i], a1 = C > 1 ? aligned[1][i] : 0.0;
                        if (listenCur.mode == Listening::Mode::Delta)
                        {
                            a0 = l - a0;
                            a1 = r - a1;
                        }
                        else if (listenCur.mode == Listening::Mode::Change)
                        {
                            a0 = soloBuf[0][k] - a0;
                            a1 = soloBuf[1][k] - a1;
                        }
                        else
                        {
                            const bool trigger = listenCur.mode == Listening::Mode::Trigger;
                            if (trigger && target.bands[(std::size_t) listenCur.band].sidechain)
                            {
                                a0 = scBuf[0][k];
                                a1 = C > 1 ? scBuf[1][k] : 0.0;
                            }
                            if (C > 1 && (trigger || listenCur.mode == Listening::Mode::Band))
                                switch (target.bands[(std::size_t) std::max (0, listenCur.band)].placement)
                                {
                                    case StereoMode::Mid: a0 = a1 = 0.5 * (a0 + a1); break;
                                    case StereoMode::Side:
                                        a0 = 0.5 * (a0 - a1);
                                        a1 = -a0;
                                        break;
                                    case StereoMode::Left: a1 = a0; break;
                                    case StereoMode::Right: a0 = a1; break;
                                    case StereoMode::Stereo:
                                    case StereoMode::Count: break;
                                }
                            a0 = listenFilters[0][1].process (listenFilters[0][0].process (a0));
                            if (C > 1)
                                a1 = listenFilters[1][1].process (listenFilters[1][0].process (a1));
                        }
                        o0 += listenMix * (a0 - o0);
                        o1 += listenMix * (a1 - o1);
                    }
                    else if (source)
                        listenSwitch = true; // silent: the next control tick switches the source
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
                peakOut[0] = std::max (peakOut[0], std::abs (o0));
                sumOut += o0 * o0;
                if (C > 1)
                {
                    channels[1][pos + i] = (float) o1;
                    peakOut[1] = std::max (peakOut[1], std::abs (o1));
                    sumOut += o1 * o1;
                }
            }
        sampleCounter += (std::uint64_t) len;
        pos += len;
    }

    const double denominator = (double) numSamples * C;
    for (int c = 0; c < C; ++c)
    {
        telemetry.inputPeak[c] = (float) peakIn[c];
        telemetry.outputPeak[c] = (float) peakOut[c];
    }
    telemetry.inputRmsDb = (float) powerToDb (sumIn / denominator);
    telemetry.outputRmsDb = (float) powerToDb (sumOut / denominator);
    telemetry.crossfading = fading;
    for (int b = 0; b < kNumBands; ++b)
    {
        // A band is in one of the three engines (in two for the moment it changes over).
        const double whole = dynamics.gainDb (b) + dynamicBands.gainDb (b), fine = spectral.gainDb (b);
        telemetry.bandGainDb[(std::size_t) b] = (float) whole;
        telemetry.bandActionDb[(std::size_t) b] = (float) (std::abs (fine) > std::abs (whole) ? fine : whole);
        telemetry.bandLevelDb[(std::size_t) b] = (float) (spectral.awake (b) ? spectral.levelDb (b) : (dynamicBands.awake (b) ? dynamicBands.levelDb (b) : dynamics.levelDb (b)));
        telemetry.bandThresholdDb[(std::size_t) b] = (float) (spectral.awake (b) ? spectral.thresholdDb (b) : (dynamicBands.awake (b) ? dynamicBands.thresholdDb (b) : dynamics.thresholdDb (b)));
    }
    telemetry.dynamicsActive = ! dynamics.idle() || ! dynamicBands.idle() || ! spectral.idle();
    if (! spectral.idle())
        for (int m = 0; m < kNumStereoModes; ++m)
            if (const float* g = spectral.gainsOf (static_cast<StereoMode> (m)))
            {
                telemetry.spectralActing[(std::size_t) m] = true;
                std::copy (g, g + SpectralGrid::kMaxChannels, telemetry.spectralGainDb[(std::size_t) m].begin());
            }
    if (watchedBand >= 0 && spectral.awake (watchedBand))
    {
        telemetry.watchedBand = watchedBand;
        spectral.look (watchedBand, telemetry.watchedLevelDb.data(), telemetry.watchedThresholdDb.data(), telemetry.watchedLow, telemetry.watchedHigh);
    }
    telemetry.gainCompDb = (float) amplitudeToDb (gcLin);
    telemetry.sidechainPeak = (float) scPeak;
    telemetry.sidechainPresent = scChannels > 0;
    telemetry.latencySamples = getPlayingLatencySamples();
    telemetry.linearPlaying = phaseLinear;
    telemetry.naturalPlaying = phaseLinear && linear.playingNatural();
    telemetry.phaseSwitching = phaseFade != PhaseFade::None;
}

} // namespace zygote::eq::dsp
