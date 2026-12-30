#include "DSP/Legacy/BandLayout.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp::legacy
{
namespace
{
    // ISO 266 nominal labels of the one-third-octave grid from k = -17 (20 Hz) to k = 13 (20 kHz).
    constexpr std::array<const char*, 31> kThirdLabels {
        "20", "25", "31.5", "40", "50", "63", "80", "100", "125", "160", "200", "250", "315", "400", "500",
        "630", "800", "1k", "1.25k", "1.6k", "2k", "2.5k", "3.15k", "4k", "5k", "6.3k", "8k", "10k", "12.5k",
        "16k", "20k"
    };
    constexpr int kFirstThird = -17;

    BandLayout make (LayoutId id, double octaves, int firstK, int stepK, int count)
    {
        BandLayout l {};
        l.id = id;
        l.numBands = count;
        l.octavesPerBand = octaves;
        for (int b = 0; b < kMaxBands; ++b)
        {
            l.centreHz[(std::size_t) b] = 0.0;
            l.label[(std::size_t) b] = "";
            l.thirdIndex[(std::size_t) b] = 0;
        }
        for (int b = 0; b < count; ++b)
        {
            const int k = firstK + b * stepK;
            l.thirdIndex[(std::size_t) b] = k;
            l.centreHz[(std::size_t) b] = thirdOctaveCentre (k);
            l.label[(std::size_t) b] = kThirdLabels[(std::size_t) (k - kFirstThird)];
        }
        return l;
    }

    const std::array<BandLayout, kNumLayouts>& layouts()
    {
        static const std::array<BandLayout, kNumLayouts> table {
            make (LayoutId::Octave10, 1.0, -15, 3, 10),             // 31.5 Hz ... 16 kHz
            make (LayoutId::TwoThirds15, 2.0 / 3.0, -16, 2, 15),    // 25 Hz ... 16 kHz
            make (LayoutId::Third31, 1.0 / 3.0, -17, 1, 31),        // 20 Hz ... 20 kHz
        };
        return table;
    }
} // namespace

double thirdOctaveCentre (int k) noexcept
{
    return 1000.0 * std::pow (10.0, (double) k / 10.0);
}

const BandLayout& bandLayout (LayoutId id) noexcept
{
    const int i = std::clamp (static_cast<int> (id), 0, kNumLayouts - 1);
    return layouts()[(std::size_t) i];
}

const char* layoutName (LayoutId id) noexcept
{
    switch (id)
    {
        case LayoutId::Octave10:    return "10 Bands (1 oct)";
        case LayoutId::TwoThirds15: return "15 Bands (2/3 oct)";
        case LayoutId::Third31:     return "31 Bands (1/3 oct)";
        case LayoutId::Count:       break;
    }
    return "31 Bands (1/3 oct)";
}

} // namespace zygote::eq::dsp::legacy
