#pragma once

#include "DSP/Core/SimdDot.h"

#include <array>

namespace zygote::eq::dsp
{
/** True-peak meter in the manner of ITU-R BS.1770-4 Annex 2: 4x oversampling by a polyphase interpolator
    (64-tap windowed sinc, Kaiser beta 8, cut-off at the original Nyquist frequency, every phase normalised
    to unity gain at DC), absolute value of every interpolated sample, maximum over the channels. With 4x
    oversampling the worst under-reading of a sine is about 0.7 dB just below Nyquist and a few hundredths of
    a dB in the audio band (measured in the tests). Real-time safe; all memory is inline. */
class TruePeakMeter
{
public:
    static constexpr int kMaxChannels = 16; // up to 9.1.6 (0.6.0)
    static constexpr int kPhases = 4;
    static constexpr int kTapsPerPhase = 16;

    TruePeakMeter();
    void reset() noexcept;
    /** Processes a block; the largest true peak since the last take() is kept. */
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;
    /** Largest absolute interpolated value since the last call (linear), then restarts. */
    float take() noexcept;

private:
    alignas (32) std::array<std::array<double, kTapsPerPhase>, kPhases> coefficients {}; // reversed per phase
    alignas (32) std::array<std::array<double, 2 * kTapsPerPhase>, kMaxChannels> history {};
    int write = 0;
    float peak = 0.0f;
    simd::DotFunction dot = &simd::dotSse2;
};

} // namespace zygote::eq::dsp
