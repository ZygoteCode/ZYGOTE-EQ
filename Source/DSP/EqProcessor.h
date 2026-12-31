#pragma once

#include "DSP/Bands/BandDynamics.h"
#include "DSP/Bands/EqDesign.h"
#include "DSP/Character/Saturator.h"
#include "DSP/Core/SvfBlock.h"
#include "DSP/Dynamics/DynamicBands.h"
#include "DSP/Dynamics/SpectralBands.h"
#include "DSP/Filters/Svf.h"
#include "DSP/GainCompensation/GainCompensator.h"
#include "DSP/PhaseEngine/LinearPhaseEngine.h"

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
    std::array<float, kNumBands> bandGainDb {};      // dynamic bands: what they add to their static gain now
    std::array<float, kNumBands> bandActionDb {};    // the largest change a band makes now, spectral bands included
    std::array<float, kNumBands> bandLevelDb {};     // level their detector reads, 0 dB = full-scale sine
    std::array<float, kNumBands> bandThresholdDb {}; // level above which they act now
    bool dynamicsActive = false;
    std::array<bool, kNumStereoModes> spectralActing {}; // the bells of the spectral bands (SpectralGrid), by placement
    std::array<std::array<float, SpectralGrid::kMaxChannels>, kNumStereoModes> spectralGainDb {};
    // The band under the hand (setWatchedBand), when it is spectral: the level of its channels and where each one starts to act.
    int watchedBand = -1, watchedLow = 0, watchedHigh = 0;
    std::array<float, SpectralGrid::kMaxChannels> watchedLevelDb {}, watchedThresholdDb {};
    float gainCompDb = 0.0f;
    float sidechainPeak = 0.0f;
    bool sidechainPresent = false;
    int latencySamples = 0;
    bool linearPlaying = false, naturalPlaying = false, phaseSwitching = false;
};

/** What is heard instead of the equalizer output. */
struct Listening
{
    enum class Mode
    {
        Off,
        Region, // the input around a frequency
        Band,   // the part of the input a band acts on (for cuts: what it removes)
        Delta,  // the difference between output and input: what the equalizer changes
        Trigger, // what the detector of a dynamic band hears (its region of the input or of the sidechain)
        Change   // the difference one band makes
    };
    Mode mode = Mode::Off;
    int band = -1;            // Band, Trigger, Change
    double frequency = 1000.0, q = 2.0; // Region
    bool operator== (const Listening&) const = default;
};

/** ZYGOTE EQ top-level processor (docs/ARCHITECTURE.md section 2).

    Signal flow: input gain -> static curve (zero latency: SVF cascades; linear and natural phase:
    partitioned FIR of the same curve) -> dynamic bands -> gain compensation -> output gain -> character ->
    bypass (dry aligned with the latency) -> listening -> phase-switch fade. The static curve runs in
    stages, the same in every phase mode: Stereo bands, Left, Right, then Mid and Side.

    Real-time contract: no allocation, lock or I/O in process(); all buffers are allocated in
    prepare(). Control decisions happen at control ticks on a global sample counter, so the output does not
    depend on how the host splits the stream into blocks. FIRs are designed off the audio thread
    (serviceLinearPhase, see LinearPhaseEngine).

    Movement (docs/FILTER_DESIGN.md section 5): frequency (log), gain (dB) and Q (log) of every band follow
    their targets with a 20 ms one-pole at the control rate (32 samples); the filter coefficients of moving
    bands are redesigned at each tick and ramped linearly over the 32 samples in between, which keeps the
    trapezoidal SVF stable (its state update is affine in the ramped coefficients and non-expansive at both
    ends). Structural changes (a band appears, disappears, or changes shape, slope or placement) build a
    second chain, warm it up on the last 2048 input samples and cross-fade to it in 30 ms; changes that
    arrive during the fade wait for its end. Changing the phase mode or the FIR length changes the latency:
    the output fades out in 10 ms, switches at silence and fades in in 10 ms. */
class EqProcessor
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kControlInterval = 32;
    static constexpr int kPreRollSamples = 2048;
    static constexpr double kSmoothingSeconds = 0.020;
    static constexpr double kCrossfadeSeconds = 0.030;
    static constexpr double kSolveIntervalSeconds = 0.008; // Exact model
    static constexpr double kPhaseFadeSeconds = 0.010;
    static constexpr double kGainCompTauSeconds = 0.250;
    static constexpr double kGainCompUpdateSeconds = 0.050;
    static constexpr double kListenFadeSeconds = 0.010;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    void setParameters (const EqParameters& p) noexcept;
    [[nodiscard]] const EqParameters& getParameters() const noexcept { return target; }
    /** p clamped and cleaned exactly as setParameters() does (also for the service thread). */
    [[nodiscard]] EqParameters sanitised (const EqParameters& p) const noexcept;

    void setListening (const Listening& l) noexcept;
    /** The band whose detector the graph shows in detail, or -1. */
    void setWatchedBand (int band) noexcept { watchedBand = band >= 0 && band < kNumBands ? band : -1; }

    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        process (channels, numChannels, numSamples, nullptr, 0);
    }
    /** sidechain: optional external detector input (1 or 2 channels, may be null), used by dynamic bands set to
        sidechain detection; it is delayed by the playing latency like the main signal. */
    void process (float* const* channels, int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels) noexcept;

    /** Latency the host should compensate for the current settings. */
    [[nodiscard]] int getLatencySamples() const noexcept;
    /** Latency of what is heard now (differs from the above only around a phase switch). */
    [[nodiscard]] int getPlayingLatencySamples() const noexcept;
    [[nodiscard]] const EqBlockTelemetry& getBlockTelemetry() const noexcept { return telemetry; }

    /** Service thread, or the host thread when rendering offline: designs and loads FIR responses when needed. */
    bool serviceLinearPhase (const EqParameters& p) noexcept;

    [[nodiscard]] double getSampleRate() const noexcept { return fs; }
    [[nodiscard]] bool isCrossfading() const noexcept { return fading; }
    [[nodiscard]] bool isLinearPlaying() const noexcept { return phaseLinear; }
    [[nodiscard]] bool isPhaseSwitching() const noexcept { return phaseFade != PhaseFade::None; }

    /** Surround: the channel groups of one bus play as one equalizer.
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
    /** Linear and natural phase: what the last designed FIR really does (any thread but the audio thread). */
    void getLinearRealised (LinearPhaseEngine::Realised& out) const { linear.getRealised (out); }
    [[nodiscard]] std::uint32_t linearRealisedVersion() const noexcept { return linear.realisedVersion(); }

private:
    static constexpr int kMaxSections = kNumBands * kMaxBandSections;

    struct BandKey
    {
        bool active = false;
        BandShape shape = BandShape::Bell;
        int slope = 12;
        StereoMode placement = StereoMode::Stereo;
        bool operator== (const BandKey&) const = default;
    };
    using StructureKey = std::array<BandKey, kNumBands>;

    struct Coefficients // the six numbers of an SVF section
    {
        double c[6] { 0.25, 0.25, 0.25, 1.0, 0.0, 0.0 };
    };

    /** One realisation of the static curve: every section of every active band, stage by stage. */
    struct Chain
    {
        StructureKey key {};
        int numChannels = 2;
        std::array<double, kNumBands> logF {}, logFTarget {}, gain {}, gainTarget {}, logQ {}, logQTarget {};
        std::array<int, kNumBands> first {}, count {};
        std::array<int, kNumStereoModes + 1> stageBegin {};
        int numSections = 0;

        // State in two lanes: Stereo bands use both, Left / Mid / Side lane 0, Right lane 1.
        struct alignas (16) LaneState
        {
            double s1[2] { 0.0, 0.0 }, s2[2] { 0.0, 0.0 };
        };
        std::array<Coefficients, kMaxSections> cur {}, goal {}, step {};
        std::array<LaneState, kMaxSections> state {};
        std::array<bool, kMaxSections> live {}, ramping {}, resting {}; // resting: becomes the identity when its ramp ends
        std::array<bool, kNumStereoModes> stageRamping {};
        bool anyRamping = false;
        int rampAt = 0; // samples of the current ramp already played

        void configure (const StructureKey& k, const EqParameters& p, const ResolvedBands& r, double fs) noexcept;
        void setTargets (const EqParameters& p, const ResolvedBands& r) noexcept;
        /** Control tick: ends the ramps of the last one, moves the values and starts new ramps. */
        void tick (double a, double fs) noexcept;
        void resetState() noexcept;
        /** in and out may be the same buffers; n <= kControlInterval, never across a tick. */
        void run (const double* const* in, double* const* out, int n) noexcept;
        /** The sections of one band on another signal, with states of their own; at: samples of the ramp already played. */
        void runSolo (int band, std::array<std::array<double, 4>, kMaxBandSections>& states, double* const* x, int lanes, int at, int n) const noexcept;

        // The live sections of each stage packed for the block kernel (rebuilt when a stage settles).
        std::array<double, 24 * (kMaxSections / 4 + kNumStereoModes)> packed {};
        std::array<int, kMaxSections> slot {};
        std::array<int, kNumStereoModes> packedAt {}, slotAt {}, liveCount {};
        simd::SvfBlockFunction kernel = &simd::svfBlockScalar;

    private:
        void designBandSections (int band, double fs, bool ramp) noexcept;
        void finishRamps() noexcept;
        void pack() noexcept;
        void runStage (int stage, const double* const* in, double* const* out, int lanes, int lane, int n) noexcept;
    };

    enum class PhaseFade
    {
        None,
        Out,
        In
    };

    void controlTick() noexcept;
    void startCrossfade (const StructureKey& key) noexcept;
    void warmUp (Chain& chain) noexcept;
    void updateListenFilter (bool snap) noexcept;
    static StructureKey keyFor (const EqParameters& p) noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;

    EqParameters target;
    ResolvedBands resolved;
    bool parametersDirty = true, everSolved = false;
    std::uint64_t sampleCounter = 0, lastSolveSample = 0, solveInterval = 384;

    std::vector<Chain> chains { 2 }; // on the heap: 256 sections each
    int activeChain = 0;
    bool fading = false;
    double fade = 1.0, fadeStep = 0.0, aSmooth = 0.0;

    // Input history (after input gain) for warming up a new chain.
    std::array<std::vector<double>, kMaxChannels> history;
    int historyWrite = 0;

    double gIn = 1.0, gOut = 1.0, gInTarget = 1.0, gOutTarget = 1.0, aGain = 0.0;
    double bypassMix = 0.0, bypassStep = 0.0;

    // FIR phases and phase switching.
    LinearPhaseEngine linear;
    bool phaseLinear = false, switchGate = true;
    PhaseFade phaseFade = PhaseFade::None;
    double phaseGain = 1.0, phaseStep = 0.0;

    // Dynamic bands: those of 0.7.0, and the ones made since. The detectors of the latter work on analytic signals and,
    // while a FIR delays the sound, on what is still to come.
    BandDynamics dynamics;
    DynamicBands dynamicBands;
    SpectralBands spectral;
    std::array<AnalyticInput, 2> analytic; // input, sidechain
    std::array<bool, 2> analyticLive { false, false };
    std::array<std::vector<double>, kMaxChannels> inDelay; // the input after its gain
    int maxLookAhead = 0, watchedBand = -1;
    int heardLatency = -1; // of the FIR the detectors read their input for; -1: not yet, after a reset
    Saturator character;

    // Gain compensation.
    GainCompensator gainComp;
    bool gcDirty = true, gcFollow = false;
    double gcFollowDb = 0.0;
    std::uint64_t lastGcUpdate = 0, gcInterval = 2400;
    double gcLin = 1.0, gcTargetLin = 1.0, aGc = 0.0;

    // Listening.
    Listening listenCur, listenWanted;
    double listenLogF = 0.0, listenLogQ = 0.0, listenMix = 0.0, listenStep = 0.0;
    std::array<std::array<Svf, 2>, kMaxChannels> listenFilters {};
    struct Solo // one band alone (Listening::Mode::Change)
    {
        std::array<std::array<double, 4>, kMaxBandSections> curve {};
        BandDynamics::SoloState classic;
        DynamicBands::SoloState moving;
    } solo;
    bool listenSwitch = false;
    void runSolo (int band, const double* const* in, int channels, int n) noexcept;

    // Raw input and sidechain, delayed by the playing latency.
    std::array<std::vector<double>, kMaxChannels> rawDelay, scDelay;
    int rawMask = 0, rawWrite = 0;

    // Sub-block scratch (one control interval).
    using Block = std::array<std::array<double, kControlInterval>, kMaxChannels>;
    Block xBuf {}, rawBuf {}, scBuf {}, wetBuf {}, dryBuf {}, eqBuf {}, eqBuf2 {}, earlyBuf {}, soloBuf {};

    EqBlockTelemetry telemetry;
};

} // namespace zygote::eq::dsp
