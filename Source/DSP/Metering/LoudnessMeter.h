#pragma once

#include "DSP/Filters/Biquad.h"

#include <array>
#include <vector>

namespace zygote::eq::dsp
{
/** ITU-R BS.1770-5 loudness meter (momentary, short-term, integrated), real-time safe.

    K-weighting: the two-stage filter of BS.1770 computed for any sample rate from the analog
    prototype used by libebur128 (shelf f0 = 1681.974450955533 Hz, G = 3.999843853973347 dB,
    Q = 0.7071752369554196; RLB high-pass f0 = 38.13547087602444 Hz, Q = 0.5003270373238773), which
    reproduces the 48 kHz coefficients printed in BS.1770 (research note analysis_adaptive_loudness.md).

    Loudness of a block: L = -0.691 + 10 log10(sum_i G_i z_i), z_i = mean square of the K-weighted
    channel i, G = 1 for left and right. 100 ms sub-blocks feed: momentary (last 4 = 400 ms),
    short-term (last 30 = 3 s) and integrated loudness (400 ms blocks every 100 ms, absolute gate
    -70 LUFS, relative gate -10 LU, exact relative gating through a 0.01 LU histogram of block
    energies). All memory is allocated in prepare(). */
class LoudnessMeter
{
public:
    static constexpr int kMaxChannels = 16; // up to 9.1.6 (0.6.0)
    static constexpr double kAbsoluteGate = -70.0;
    static constexpr double kRelativeGate = -10.0;

    void prepare (double sampleRate, int numChannels);
    void reset() noexcept;
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;
    /** BS.1770 channel weights G (1 by default; 1.41 for side surrounds, 0 for LFE). */
    void setChannelWeights (const double* weights, int count) noexcept;

    [[nodiscard]] double momentaryLufs() const noexcept { return momentary; }
    [[nodiscard]] double shortTermLufs() const noexcept { return shortTerm; }
    /** Integrated loudness. The histogram changes only every 100 ms sub-block, so the gated value is
        computed there and this call costs nothing (identical value). */
    [[nodiscard]] double integratedLufs() const noexcept { return integrated; }
    [[nodiscard]] double maxMomentaryLufs() const noexcept { return maxMomentary; }
    [[nodiscard]] double maxShortTermLufs() const noexcept { return maxShortTerm; }

    /** K-weighting stages for a sample rate (shelf, high-pass). */
    static std::array<BiquadCoefficients, 2> kWeighting (double sampleRate) noexcept;

private:
    void endOfSubBlock() noexcept;
    [[nodiscard]] double computeIntegrated() const noexcept;
    static double toLufs (double energy) noexcept;

    double fs = 48000.0;
    int channels = 2;
    std::array<std::array<Biquad, 2>, kMaxChannels> filters {};
    std::array<double, kMaxChannels> weight { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
    int subLength = 4800, subPos = 0;
    double subEnergy = 0.0;
    std::array<double, 30> ring {};
    int ringPos = 0, ringCount = 0;
    double momentary = -120.0, shortTerm = -120.0, maxMomentary = -120.0, maxShortTerm = -120.0, integrated = -120.0;

    // Integrated loudness: histogram of 400 ms block energies above the absolute gate.
    static constexpr double kHistLow = -70.0, kHistHigh = 10.0, kHistStep = 0.01;
    std::vector<double> histEnergy;
    std::vector<int> histCount;
};

} // namespace zygote::eq::dsp
