#pragma once

#include "DSP/Filters/Svf.h"
#include "DSP/ZPBA/EqDesign.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::eq::dsp
{
/** Per-block meter values for the GUI (plain data; the plugin publishes them through atomics). */
struct EqBlockTelemetry
{
    float inputPeak[2] {}, outputPeak[2] {};
    float inputRmsDb = -120.0f, outputRmsDb = -120.0f;
    bool crossfading = false;
};

/** ZYGOTE EQ top-level processor, minimum-phase path (docs/ARCHITECTURE.md section 2).

    Real-time contract: no allocation, lock or I/O in process(); all buffers are allocated in
    prepare(). Control decisions (ZPBA solves, smoothing steps, coefficient updates, structural
    cross-fades) happen at control ticks on a global sample counter, so the output does not depend
    on how the host splits the stream into blocks.

    Smoothing (docs/FILTER_DESIGN.md section 5): band gains (dB), Q (log) and pass-filter cutoffs
    (log) follow their targets with a 20 ms one-pole at the control rate (every 32 samples);
    coefficients of moving sections are recomputed at each tick. Structural changes (band layout,
    pass-filter order or on/off, stereo mode) build a second chain, warm it up on the last 2048
    input samples and cross-fade to it in 30 ms. A ZPBA solve runs at most once every ~8 ms. */
class EqProcessor
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kControlInterval = 32;
    static constexpr int kPreRollSamples = 2048;
    static constexpr double kSmoothingSeconds = 0.020;
    static constexpr double kCrossfadeSeconds = 0.030;
    static constexpr double kSolveIntervalSeconds = 0.008;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset() noexcept;

    void setParameters (const EqParameters& p) noexcept;
    [[nodiscard]] const EqParameters& getParameters() const noexcept { return target; }

    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return 0; }
    [[nodiscard]] const EqBlockTelemetry& getBlockTelemetry() const noexcept { return telemetry; }

    /** Band filter set produced by the last ZPBA solve. */
    [[nodiscard]] const BandFilterSet& getLastSolution() const noexcept { return lastSolution; }
    [[nodiscard]] double getSampleRate() const noexcept { return fs; }
    [[nodiscard]] bool isCrossfading() const noexcept { return fading; }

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
        std::array<std::array<Svf, kMaxSections>, kMaxChannels> filters {};
        int numSections = 0;
        int numChannels = 2;

        void configure (const StructureKey& k, const BandFilterSet& bands, const EqParameters& p) noexcept;
        void setTargets (const BandFilterSet& bands, const EqParameters& p) noexcept;
        void snap() noexcept;
        bool smooth (double a) noexcept; // true while any value is still moving
        void design (double fs) noexcept;
        void resetState() noexcept;
        double section (int channel, double x) noexcept;
        void frame (double& left, double& right) noexcept;
    };

    void controlTick() noexcept;
    void startCrossfade (const StructureKey& key) noexcept;
    static StructureKey keyFor (const EqParameters& p) noexcept;

    double fs = 48000.0;
    int preparedChannels = 2;
    bool prepared = false;

    EqParameters target;
    GraphicSolver solver;
    BandFilterSet lastSolution;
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

    EqBlockTelemetry telemetry;
};

} // namespace zygote::eq::dsp
