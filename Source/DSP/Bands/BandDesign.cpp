#include "DSP/Bands/BandDesign.h"

#include "DSP/Filters/BiquadDesign.h"

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kButterworthQ = 0.70710678118654752440;
    constexpr int kTiltPairs = 10;

    int orderOf (BandShape shape, int slope) noexcept
    {
        return effectiveSlope (shape, slope) / slopeStep (shape);
    }

    double sectionQ (int order, int section, double q) noexcept
    {
        const double b = design::butterworthSectionQ (order, section);
        return section == 0 ? b * q / kButterworthQ : b;
    }

    /** Sections (z^2 .. / p^2 ..) of a Butterworth low shelf: DC gain (z / p)^order, 1 at high frequencies.
        high = true: mirrored (s -> 1 / s). */
    int shelf (int order, double q, double z, double p, bool high, std::array<AnalogSection, kMaxBandSections>& out) noexcept
    {
        int n = 0;
        for (int k = 0; k < order / 2; ++k)
        {
            const double i = 1.0 / sectionQ (order, k, q);
            AnalogSection s { 1.0, z * i, z * z, 1.0, p * i, p * p };
            if (high)
            {
                std::swap (s.n2, s.n0);
                std::swap (s.d2, s.d0);
            }
            out[(std::size_t) n++] = s;
        }
        if (order % 2 == 1)
        {
            AnalogSection s { 0.0, 1.0, z, 0.0, 1.0, p };
            if (high)
            {
                std::swap (s.n1, s.n0);
                std::swap (s.d1, s.d0);
            }
            out[(std::size_t) n++] = s;
        }
        return n;
    }

    /** The two roots of s^2 - (r / Q) s + 1 for a prototype root r = radius exp(j angle), larger modulus first. */
    void bandRoots (double radius, double angle, double q, std::complex<double>& outer, std::complex<double>& inner) noexcept
    {
        const std::complex<double> b = std::polar (radius / q, angle);
        const std::complex<double> root = std::sqrt (b * b - 4.0);
        const auto s1 = 0.5 * (b + root), s2 = 0.5 * (b - root);
        outer = std::abs (s1) >= std::abs (s2) ? s1 : s2;
        inner = 1.0 / outer; // the product of the roots is 1
    }

    /** s^2 - 2 Re(r) s + |r|^2 for a conjugate pair. */
    void quadratic (std::complex<double> r, double& c1, double& c0) noexcept
    {
        c1 = -2.0 * r.real();
        c0 = std::norm (r);
    }
} // namespace

int bandSectionCount (BandShape shape, int slope) noexcept
{
    const int order = orderOf (shape, slope);
    switch (shape)
    {
        case BandShape::Bell:
        case BandShape::Notch:
        case BandShape::BandPass: return order;
        case BandShape::FlatTilt: return kTiltPairs / 2;
        case BandShape::LowShelf:
        case BandShape::HighShelf:
        case BandShape::LowCut:
        case BandShape::HighCut:
        case BandShape::Tilt:
        case BandShape::AllPass:
        case BandShape::Count: break;
    }
    return (order + 1) / 2;
}

double proportionalQ (double q, double gainDb) noexcept
{
    const double g = std::min (std::abs (gainDb), 15.0);
    return q / std::max (0.75, 2.0 - g / 12.0);
}

double pointLevelDb (const BandSettings& s) noexcept
{
    switch (s.shape)
    {
        case BandShape::Bell: return s.gainDb;
        case BandShape::LowShelf:
        case BandShape::HighShelf: return 0.5 * s.gainDb;
        case BandShape::LowCut:
        case BandShape::HighCut:
        {
            // Butterworth of order n with the first section's Q scaled: |H| = Q at the cutoff, whatever the order.
            return effectiveSlope (s.shape, s.slope) == 6 ? -3.0102999566398 : 20.0 * std::log10 (std::max (s.q, 1.0e-3));
        }
        case BandShape::Notch:
        case BandShape::BandPass:
        case BandShape::Tilt:
        case BandShape::FlatTilt:
        case BandShape::AllPass:
        case BandShape::Count: break;
    }
    return 0.0;
}

int analogBand (BandShape shape, int slope, double hz, double q, double gainDb, std::array<AnalogSection, kMaxBandSections>& out) noexcept
{
    const int order = orderOf (shape, slope);
    int n = 0;
    switch (shape)
    {
        case BandShape::Bell:
        {
            // Butterworth low-shelf prototype: zeros at radius z, poles at p, z / p = G^(1 / order), z p = 1.
            const double g = std::pow (10.0, gainDb / 20.0);
            const double z = std::pow (g, 0.5 / order), p = 1.0 / z;
            if (order == 1)
            {
                out[0] = { 1.0, z / q, 1.0, 1.0, p / q, 1.0 };
                return 1;
            }
            for (int k = 0; k < order / 2; ++k)
            {
                const double angle = kPi - std::acos (1.0 / (2.0 * design::butterworthSectionQ (order, k))); // left half-plane
                std::complex<double> zo, zi, po, pi;
                bandRoots (z, angle, q, zo, zi);
                bandRoots (p, angle, q, po, pi);
                AnalogSection a, b;
                a.n2 = a.d2 = b.n2 = b.d2 = 1.0;
                quadratic (zo, a.n1, a.n0);
                quadratic (po, a.d1, a.d0);
                quadratic (zi, b.n1, b.n0);
                quadratic (pi, b.d1, b.d0);
                out[(std::size_t) n++] = a;
                out[(std::size_t) n++] = b;
            }
            if (order % 2 == 1)
                out[(std::size_t) n++] = { 1.0, z / q, 1.0, 1.0, p / q, 1.0 };
            return n;
        }
        case BandShape::LowShelf:
        case BandShape::HighShelf:
        {
            const double g = std::pow (10.0, gainDb / 20.0);
            const double z = std::pow (g, 0.5 / order);
            return shelf (order, q, z, 1.0 / z, shape == BandShape::HighShelf, out);
        }
        case BandShape::Tilt:
        {
            const double g = std::pow (10.0, gainDb / 10.0); // the shelf spans twice the gain
            const double z = std::pow (g, 0.5 / order);
            n = shelf (order, q, z, 1.0 / z, true, out);
            const double level = std::pow (10.0, -gainDb / 20.0);
            out[0].n2 *= level;
            out[0].n1 *= level;
            out[0].n0 *= level;
            return n;
        }
        case BandShape::LowCut:
        case BandShape::HighCut:
        {
            const bool high = shape == BandShape::LowCut;
            for (int k = 0; k < order / 2; ++k)
            {
                const double i = 1.0 / sectionQ (order, k, q);
                out[(std::size_t) n++] = high ? AnalogSection { 1.0, 0.0, 0.0, 1.0, i, 1.0 } : AnalogSection { 0.0, 0.0, 1.0, 1.0, i, 1.0 };
            }
            if (order % 2 == 1)
                out[(std::size_t) n++] = high ? AnalogSection { 0.0, 1.0, 0.0, 0.0, 1.0, 1.0 } : AnalogSection { 0.0, 0.0, 1.0, 0.0, 1.0, 1.0 };
            return n;
        }
        case BandShape::Notch:
        case BandShape::BandPass:
        {
            const bool notch = shape == BandShape::Notch;
            auto add = [&] (double d1, double d0) {
                out[(std::size_t) n++] = notch ? AnalogSection { 1.0, 0.0, 1.0, 1.0, d1, d0 } : AnalogSection { 0.0, 1.0, 0.0, 1.0, d1, d0 };
            };
            for (int k = 0; k < order / 2; ++k)
            {
                const double angle = kPi - std::acos (1.0 / (2.0 * design::butterworthSectionQ (order, k)));
                std::complex<double> po, pi;
                bandRoots (1.0, angle, q, po, pi);
                double d1, d0;
                quadratic (po, d1, d0);
                add (d1, d0);
                quadratic (pi, d1, d0);
                add (d1, d0);
            }
            if (order % 2 == 1)
                add (1.0 / q, 1.0);
            if (! notch)
            {
                // 0 dB at the centre: every section takes its share.
                for (int k = 0; k < n; ++k)
                    out[(std::size_t) k].n1 = 1.0 / std::sqrt (out[(std::size_t) k].magnitudeSquared (1.0));
            }
            return n;
        }
        case BandShape::FlatTilt:
        {
            // Pole-zero pairs a constant ratio apart; each pair rises by r^alpha over r: slope alpha * 6.02 dB per octave.
            const double alpha = std::clamp (gainDb / (5.0 * 6.0205999132796), -0.95, 0.95);
            constexpr double lowHz = 5.0, highHz = 40000.0;
            const double ratio = std::pow (highHz / lowHz, 1.0 / kTiltPairs);
            std::array<double, kTiltPairs> zero {}, pole {};
            for (int k = 0; k < kTiltPairs; ++k)
            {
                const double centre = lowHz * std::pow (ratio, k + 0.5) / hz;
                zero[(std::size_t) k] = centre * std::pow (ratio, -0.5 * alpha);
                pole[(std::size_t) k] = centre * std::pow (ratio, 0.5 * alpha);
            }
            double power = 1.0;
            for (int k = 0; k < kTiltPairs; k += 2)
            {
                const double za = zero[(std::size_t) k], zb = zero[(std::size_t) k + 1], pa = pole[(std::size_t) k], pb = pole[(std::size_t) k + 1];
                AnalogSection s { 1.0 / (za * zb), 1.0 / za + 1.0 / zb, 1.0, 1.0 / (pa * pb), 1.0 / pa + 1.0 / pb, 1.0 };
                power *= s.magnitudeSquared (1.0);
                out[(std::size_t) n++] = s;
            }
            const double level = 1.0 / std::sqrt (power);
            out[0].n2 *= level;
            out[0].n1 *= level;
            out[0].n0 *= level;
            return n;
        }
        case BandShape::AllPass:
        {
            if (order == 1)
            {
                out[0] = { 0.0, -1.0, 1.0, 0.0, 1.0, 1.0, true };
                return 1;
            }
            for (int k = 0; k < (order + 1) / 2; ++k)
                out[(std::size_t) n++] = { 1.0, -1.0 / q, 1.0, 1.0, 1.0 / q, 1.0, true };
            return n;
        }
        case BandShape::Count: break;
    }
    return 0;
}

void designBand (const BandSettings& s, double gainDb, double q, double fs, BandDesign& out) noexcept
{
    out.hz = std::clamp (sanitise (s.frequency), 1.0, 40000.0);
    out.placement = s.placement;
    out.count = 0;
    if (shapeHasGain (s.shape) && gainDb == 0.0)
        return;
    out.count = analogBand (s.shape, s.slope, out.hz, std::clamp (q, 0.05, 100.0), gainDb, out.analog);
    for (int k = 0; k < out.count; ++k)
        out.digital[(std::size_t) k] = matchedSection (out.analog[(std::size_t) k], out.hz, fs);
}

} // namespace zygote::eq::dsp
