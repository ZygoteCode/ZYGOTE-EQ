#pragma once

#include <array>
#include <span>

namespace zygote::eq::dsp::legacy
{
/** Graphic band layouts (docs/MATHEMATICAL_MODEL.md appendix A.1).

    The filters use the exact base-10 mid-band frequencies of IEC 61260-1,
        f_k = 1000 * 10^(k / 10) Hz      (one-third-octave bands, k integer),
    and the labels are the nominal (preferred-number) values of ISO 266, e.g. 31.5 Hz for
    31.62 Hz. Octave layout: every third band (k multiple of 3); two-thirds-octave layout: every
    second band from 25 Hz. The labels are therefore standard nominal frequencies; the exact
    centres differ from them by less than 1.3 %. */
enum class LayoutId : int
{
    Octave10 = 0,
    TwoThirds15,
    Third31,
    Count
};

inline constexpr int kMaxBands = 31;
inline constexpr int kNumLayouts = static_cast<int> (LayoutId::Count);

struct BandLayout
{
    LayoutId id;
    int numBands;
    double octavesPerBand;               // 1, 2/3 or 1/3
    std::array<double, kMaxBands> centreHz;  // exact base-10 centres
    std::array<const char*, kMaxBands> label; // nominal labels ("31.5", "1k", "12.5k", ...)
    std::array<int, kMaxBands> thirdIndex;   // k of each band on the one-third-octave grid

    [[nodiscard]] std::span<const double> centres() const noexcept { return { centreHz.data(), (std::size_t) numBands }; }
};

const BandLayout& bandLayout (LayoutId id) noexcept;
const char* layoutName (LayoutId id) noexcept;

/** Exact base-10 one-third-octave centre for grid index k (k = 0 is 1 kHz). */
double thirdOctaveCentre (int k) noexcept;

} // namespace zygote::eq::dsp::legacy
