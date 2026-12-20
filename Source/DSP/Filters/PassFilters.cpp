#include "DSP/Filters/PassFilters.h"

namespace zygote::eq::dsp
{
int passOrderFromSlope (int slopeDbPerOctave) noexcept
{
    return std::clamp ((slopeDbPerOctave + 3) / 6, 1, kMaxPassOrder);
}

namespace
{
    PassFilterDesign butterworth (double fc, int slope, double fs, bool highPass) noexcept
    {
        PassFilterDesign d;
        const int order = passOrderFromSlope (slope);
        for (int k = 0; k < order / 2; ++k)
        {
            const double q = design::butterworthSectionQ (order, k);
            d.sections[(std::size_t) d.count++] = highPass ? design::highPass (fc, q, fs) : design::lowPass (fc, q, fs);
        }
        if (order % 2 == 1)
            d.sections[(std::size_t) d.count++] = highPass ? design::highPassFirstOrder (fc, fs) : design::lowPassFirstOrder (fc, fs);
        return d;
    }
} // namespace

PassFilterDesign butterworthHighPass (double cutoffHz, int slopeDbPerOctave, double fs) noexcept
{
    return butterworth (cutoffHz, slopeDbPerOctave, fs, true);
}

PassFilterDesign butterworthLowPass (double cutoffHz, int slopeDbPerOctave, double fs) noexcept
{
    return butterworth (cutoffHz, slopeDbPerOctave, fs, false);
}

} // namespace zygote::eq::dsp
