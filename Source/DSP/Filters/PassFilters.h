#pragma once

#include "DSP/Filters/BiquadDesign.h"

#include <array>

namespace zygote::eq::dsp
{
/** Butterworth high- and low-pass filters with a selectable slope of 6 to 48 dB/octave
    (orders 1 to 8), as a cascade of second-order sections plus one first-order section for odd
    orders (docs/FILTER_DESIGN.md section 2.3). The cutoff is the -3.01 dB frequency of the whole
    cascade (bilinear transform, frequency pre-warped at the cutoff). */
inline constexpr int kMaxPassOrder = 8;
inline constexpr int kMaxPassSections = 4;

struct PassFilterDesign
{
    std::array<BiquadCoefficients, kMaxPassSections> sections {};
    int count = 0;
};

[[nodiscard]] int passOrderFromSlope (int slopeDbPerOctave) noexcept;
[[nodiscard]] PassFilterDesign butterworthHighPass (double cutoffHz, int slopeDbPerOctave, double fs) noexcept;
[[nodiscard]] PassFilterDesign butterworthLowPass (double cutoffHz, int slopeDbPerOctave, double fs) noexcept;

} // namespace zygote::eq::dsp
