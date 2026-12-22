#pragma once

#include "DSP/Character/Saturator.h"
#include "DSP/AdaptiveEQ/AdaptiveBand.h"
#include "DSP/Core/SvfBlock.h"
#include "DSP/Dynamics/DynamicFaders.h"
#include "DSP/Filters/Svf.h"
#include "DSP/GainCompensation/GainCompensator.h"
#include "DSP/PhaseEngine/LinearPhaseEngine.h"
#include "DSP/ZPBA/EqDesign.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::eq::dsp
{
/** Per-block values for the GUI (plain data; the plugin publishes them through atomics). */
struct EqBlockTelemetry
{
    float inputPeak[2] {}, outputPeak[2] {};
    float inputRmsDb = -120.0f, outputRmsDb = -120.0f;
    bool crossfading = false;
    std::array<float, kNumAdaptiveBands> adaptiveGainDb {}, adaptiveLevelDb {};
    float gainCompDb = 0.0f;
    float sidechainPeak = 0.0f;
    bool sidechainPresent = false;
    int latencySamples = 0;
    bool linearPlaying = false, naturalPlaying = false, phaseSwitching = false;
    std::array<float, kMaxBands> dynamicGainDb {}; // dynamic faders: current change of each fader of the layout
    bool dynamicsActive = false;
};

/** ZYGOTE EQ top-level processor (docs/ARCHITECTURE.md section 2).

    Signal flow per sample: input gain -> graphic equalizer (minimum phase: SVF chains; linear phase:
    partitioned FIR of the same magnitude, routed for the stereo mode) -> adaptive bands -> gain
    compensation -> output gain -> bypass (dry aligned with the latency) -> audition -> phase-switch
    fade.

    Real-time contract: no allocation, lock or I/O in process(); all buffers are allocated in
    prepare(). Control decisions (ZPBA solves, smoothing steps, coefficient updates, structural
    cross-fades, phase switches) happen at control ticks on a global sample counter, so the output
    does not depend on how the host splits the stream into blocks. Linear-phase responses are
    designed off the audio thread (serviceLinearPhase, see LinearPhaseEngine).

    Smoothing (docs/FILTER_DESIGN.md section 5): band gains (dB), Q (log) and pass-filter cutoffs
    (log) follow their targets with a 20 ms one-pole at the control rate (every 32 samples);
    coefficients of moving sections are recomputed at each tick. Structural changes (band layout,
    pass-filter order or on/off, stereo mode) build a second chain, warm it up on the last 2048
    input samples and cross-fade to it in 30 ms. A ZPBA solve runs at most once every ~8 ms.
    Changing between minimum and linear phase (or the linear quality) changes the latency: the
    output fades out in 10 ms, switches at silence and fades in in 10 ms. */
class EqProcessor
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kControlInterval = 32;
    static constexpr int kPreRollSamples = 2048;
    static constexpr double kSmoothingSeconds = 0.020;
    static constexpr double kCrossfadeSeconds = 0.030;
    static constexpr double kSolveIntervalSeconds = 0.008;
    static constexpr double kPhaseFadeSeconds = 0.010;
    static constexpr double kGainCompTauSeconds = 0.250;
    static constexpr double kGainCompUpdateSeconds = 0.050;
    static constexpr double kAuditionFadeSeconds = 0.010;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    void setParameters (const EqParameters& p) noexcept;
    [[nodiscard]] const EqParameters& getParameters() const noexcept { return target; }
    /** p clamped and cleaned exactly as setParameters() does (also for the service thread). */
    [[nodiscard]] EqParameters sanitised (const EqParameters& p) const noexcept;

    /** Spectral audition: the output becomes a band-pass (0 dB peak) of the input around frequencyHz,
        aligned with the latency, with a 10 ms fade. */
    void setAudition (bool on, double frequencyHz, double q) noexcept;

    /** Listening to adaptive band and (-1: off): delta = what the band changes (output minus input
        of the band, on its stereo route), otherwise what its detector hears (the detector band-pass of
        its routed input or sidechain, on both channels). Takes precedence over setAudition. */
    void setAdaptiveListen (int band, bool delta) noexcept;

    enum class ListenMode
    {
        Off,
        BandPass,
        AdaptiveDetector,
        AdaptiveDelta
    };

    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        process (channels, numChannels, numSamples, nullptr, 0);
    }
    /** sidechain: optional external detector input (1 or 2 channels, may be null), used by adaptive
        bands set to sidechain detection; it is delayed by the playing latency like the main signal. */
    void process (float* const* channels, int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels) noexcept;

    /** Latency the host should compensate for the current settings. */
    [[nodiscard]] int getLatencySamples() const noexcept;
    /** Latency of what is heard now (differs from the above only around a phase switch). */
    [[nodiscard]] int getPlayingLatencySamples() const noexcept;
    [[nodiscard]] const EqBlockTelemetry& getBlockTelemetry() const noexcept { return telemetry; }

    /** Service thread, or the host thread when rendering offline: designs and loads linear-phase
        responses when needed. serviceSolver must not be used by any other thread. */
    bool serviceLinearPhase (const EqParameters& p, GraphicSolver& serviceSolver) noexcept;

    /** Band filter set produced by the last ZPBA solve. */
    [[nodiscard]] const BandFilterSet& getLastSolution() const noexcept { return lastSolution; }
    [[nodiscard]] double getSampleRate() const noexcept { return fs; }
    [[nodiscard]] bool isCrossfading() const noexcept { return fading; }
    [[nodiscard]] bool isLinearPlaying() const noexcept { return phaseLinear; }
    [[nodiscard]] bool isPhaseSwitching() const noexcept { return phaseFade != PhaseFade::None; }

    /** Surround (0.6.0): the channel groups of one bus play as one equalizer.
        - setGainCompFollow: use another group's gain compensation (the levels stay linked);
        - setSwitchGate: a latency switch (phase mode or FIR quality) starts only while the gate is open, so
          every group switches in the same block; phaseTargetReady says whether this group could switch now
          (or plays what it should already). */
    void setGainCompFollow (bool follow, double db) noexcept
    {
        gcFollow = follow;
        gcFollowDb = db;
    }
    [[nodiscard]] double gainCompensationDb() const noexcept { return gainComp.compensationDb(); }
    void setSwitchGate (bool open) noexcept { switchGate = open; }
    [[nodiscard]] bool phaseTargetReady() const noexcept;
    /** Linear phase: what the last designed FIR really does (any thread but the audio thread). */
    void getLinearRealised (LinearPhaseEngine::Realised& out) const { linear.getRealised (out); }

private:
    struct StructureKey
    {
        LayoutId layout = LayoutId::Third31;
        bool hpOn = false, lpOn = false;
        int hpOrder = 2, lpOrder = 2;
        StereoMode stereo = StereoMode::Stereo;
        bool operator== (const StructureKey&) const = default;
    };

    struct Chain
    {
        StructureKey key;
        int numBands = 0;
        std::array<double, kMaxBands> centre {}, gainCur {}, gainTgt {}, logQCur {}, logQTgt {};
        double hpLogCur = 0.0, hpLogTgt = 0.0, lpLogCur = 0.0, lpLogTgt = 0.0;
        int hpSlope = 12, lpSlope = 12;
        std::array<BiquadCoefficients, kMaxSections> coeffs {};
        std::array<bool, kMaxSections> live {};
        // SVF sections, state in two lanes (0 = left / mono / mid / side, 1 = right): the stereo mode
        // runs both lanes at once with SSE2, with the same operation order as the scalar path.
        struct alignas (16) LaneState
        {
            double s1[2] { 0.0, 0.0 }, s2[2] { 0.0, 0.0 };
        };
        std::array<SvfCoefficients, kMaxSections> svf {};
        std::array<LaneState, kMaxSections> state {};
        int numSections = 0;
        int numChannels = 2;

        void configure (const StructureKey& k, const BandFilterSet& bands, const EqParameters& p) noexcept;
        void setTargets (const BandFilterSet& bands, const EqParameters& p) noexcept;
        void snap() noexcept;
        bool smooth (double a) noexcept; // true while any value is still moving
        void design (double fs) noexcept;
        void resetState() noexcept;
        double section (int lane, double x) noexcept;
        void sectionStereo (double& left, double& right) noexcept;
        void frame (double& left, double& right) noexcept;

        // Block processing: the live sections packed for the wavefront kernel (rebuilt by design()).
        // runBlock gives exactly what frame() gives sample by sample; without AVX2 it is that loop.
        std::array<double, 24 * ((kMaxSections + 3) / 4)> packed {};
        std::array<int, kMaxSections> liveSlot {};
        int numLive = 0;
        simd::SvfBlockFunction kernel = nullptr;
        void pack() noexcept;
        void runBlock (const double* const* in, double* const* out, int n) noexcept;
    };

    /** Linear-phase stereo routing: out = A wet + D dry (wet = FIR of each channel, dry = delayed input). */
    struct Routing
    {
        double ll = 1.0, lr = 0.0, rl = 0.0, rr = 1.0;
        double dll = 0.0, dlr = 0.0, drl = 0.0, drr = 0.0;
    };

    enum class PhaseFade
    {
        None,
        Out,
        In
    };

    void controlTick() noexcept;
    void startCrossfade (const StructureKey& key) noexcept;
    void warmUpActiveChain() noexcept;
    void warmUp (Chain& chain) noexcept;
    /** Solves the full curve (lastDesign: display, gain compensation) and, with per-fader placement in
        use, one curve per placement: the main chain carries the faders of the stereo mode (and the pass
        filters), one layer chain per other placement carries its own faders (each solved by ZPBA). */
    void solveCurves() noexcept;
    void runLayersBlock (int n) noexcept;          // in place on chainOut[0]
    void runLayersFrame (double& l, double& r) noexcept;
    [[nodiscard]] bool anyLayerUsed() const noexcept;
    void updateAdaptive (bool snapValues) noexcept;
    void updateAudition (bool snapValues) noexcept;
    void updateListenWanted() noexcept;
    static StructureKey keyFor (const EqParameters& p) noexcept;
    static Routing routingFor (StereoMode mode) noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;

    EqParameters target;
    GraphicSolver solver;
    BandFilterSet lastSolution;
    EqDesign lastDesign;
    bool parametersDirty = true, everSolved = false;
    std::uint64_t sampleCounter = 0, lastSolveSample = 0, solveInterval = 384;

    std::array<Chain, 2> chains {};
    int activeChain = 0;
    bool fading = false;
    double fade = 1.0, fadeStep = 0.0, aSmooth = 0.0;

    // Input history (after input gain, before stereo encoding) for warming up a new chain.
    std::array<std::vector<double>, kMaxChannels> history;
    int historyWrite = 0;

    double gIn = 1.0, gOut = 1.0, gInTarget = 1.0, gOutTarget = 1.0, aGain = 0.0;
    double bypassMix = 0.0, bypassStep = 0.0;

    // Linear phase and phase switching.
    LinearPhaseEngine linear;
    bool phaseLinear = false;
    bool gcFollow = false, switchGate = true;
    Saturator character; // 0.6.0
    double gcFollowDb = 0.0;
    PhaseFade phaseFade = PhaseFade::None;
    double phaseGain = 1.0, phaseStep = 0.0;
    Routing routeCur, routeTgt;
    double aRoute = 0.0;

    // Adaptive bands (control-rate smoothing of frequency and Q in the log domain).
    std::array<AdaptiveBand, kNumAdaptiveBands> adaptive;
    std::array<double, kNumAdaptiveBands> adLogF {}, adLogQ {};
    // Settled bands (same target, smoothed frequency and Q landed) would receive exactly the settings
    // they already have: the control tick skips them.
    std::array<AdaptiveSettings, kNumAdaptiveBands> adApplied {};
    std::array<bool, kNumAdaptiveBands> adSettled {};
    std::array<bool, kNumAdaptiveBands> adAsleep {};
    // Stereo route of each band: a change cross-fades from the active slot to the other (30 ms).
    struct AdaptiveRouting
    {
        std::array<StereoMode, 2> route { StereoMode::Stereo, StereoMode::Stereo };
        int active = 0;
        bool fading = false;
        double pos = 0.0;
    };
    std::array<AdaptiveRouting, kNumAdaptiveBands> adRouting {};
    double adFadeStep = 0.0;

    // Gain compensation.
    GainCompensator gainComp;
    bool gcDirty = true;
    std::uint64_t lastGcUpdate = 0, gcInterval = 2400;
    double gcLin = 1.0, gcTargetLin = 1.0, aGc = 0.0;

    // Listening (audition band-pass or adaptive band listening).
    struct ListenSource
    {
        ListenMode mode = ListenMode::Off;
        int band = -1;
        bool operator== (const ListenSource&) const = default;
    };
    ListenSource listenCur, listenWanted;
    int adaptiveListenBand = -1;
    bool adaptiveListenDelta = false;
    bool auditionOn = false;
    double auditionFreq = 1000.0, auditionQ = 4.0, auditionLogF = 0.0, auditionLogQ = 0.0;
    double auditionMix = 0.0, auditionStep = 0.0;
    std::array<Svf, kMaxChannels> auditionFilters {};

    // Raw input delayed by the playing latency (bypass in linear phase).
    std::array<std::vector<double>, kMaxChannels> rawDelay, scDelay; // scDelay: sidechain, same alignment
    int rawMask = 0, rawWrite = 0;

    // Sub-block scratch (one control interval).
    std::array<std::array<double, kControlInterval>, kMaxChannels> xBuf {}, uBuf {}, wetBuf {}, dryBuf {};
    // Outputs of the minimum-phase chains for the current block: [0] the chain active at the start of the
    // block, [1] the other one (incoming during a cross-fade).
    std::array<std::array<std::array<double, kControlInterval>, kMaxChannels>, 2> chainOut {};
    DynamicFaders dynamics;

    // Per-fader stereo placement (0.5.0), minimum phase: one chain per placement other than the stereo mode,
    // in series after the main chain, faded in and out over 30 ms when a placement gains or loses faders.
    struct RouteLayer
    {
        Chain chain;
        BandFilterSet solution;
        double presence = 0.0, presenceTarget = 0.0;
        bool used = false;
    };
    std::array<RouteLayer, kNumStereoModes> layers {};
    std::array<std::array<double, kControlInterval>, kMaxChannels> layerTmp {};
    BandFilterSet chainSolution;
    double layerStep = 0.0;

    EqBlockTelemetry telemetry;
};

} // namespace zygote::eq::dsp
