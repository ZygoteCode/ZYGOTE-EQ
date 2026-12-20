#include "DSP/Filters/BiquadDesign.h"

namespace zygote::eq::dsp::design
{
namespace
{
    constexpr double kMinQ = 0.05, kMaxQ = 100.0, kMaxGainDb = 48.0;

    BiquadCoefficients normalise (double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        const double inv = 1.0 / a0;
        return { b0 * inv, b1 * inv, b2 * inv, a1 * inv, a2 * inv };
    }

    struct Prewarp
    {
        double w0, cosW0, sinW0;
    };

    Prewarp prewarp (double f0, double fs) noexcept
    {
        const double w0 = kTwoPi * clampFrequency (f0, fs) / fs;
        return { w0, std::cos (w0), std::sin (w0) };
    }

    double clampQ (double q) noexcept { return std::clamp (std::isfinite (q) ? q : 0.7071, kMinQ, kMaxQ); }
    double clampGain (double g) noexcept { return std::clamp (std::isfinite (g) ? g : 0.0, -kMaxGainDb, kMaxGainDb); }
} // namespace

double clampFrequency (double f, double fs) noexcept
{
    const double nyquistGuard = 0.4999 * fs;
    if (! std::isfinite (f))
        return 1000.0 < nyquistGuard ? 1000.0 : 0.25 * fs;
    return std::clamp (f, 1.0, nyquistGuard);
}

BiquadCoefficients peakingBilinear (double f0, double q, double gainDb, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double A = std::pow (10.0, clampGain (gainDb) / 40.0);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    return normalise (1.0 + alpha * A, -2.0 * p.cosW0, 1.0 - alpha * A,
                      1.0 + alpha / A, -2.0 * p.cosW0, 1.0 - alpha / A);
}

BiquadCoefficients lowShelfBilinear (double f0, double q, double gainDb, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double A = std::pow (10.0, clampGain (gainDb) / 40.0);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    const double s = 2.0 * std::sqrt (A) * alpha;
    return normalise (A * ((A + 1.0) - (A - 1.0) * p.cosW0 + s),
                      2.0 * A * ((A - 1.0) - (A + 1.0) * p.cosW0),
                      A * ((A + 1.0) - (A - 1.0) * p.cosW0 - s),
                      (A + 1.0) + (A - 1.0) * p.cosW0 + s,
                      -2.0 * ((A - 1.0) + (A + 1.0) * p.cosW0),
                      (A + 1.0) + (A - 1.0) * p.cosW0 - s);
}

BiquadCoefficients highShelfBilinear (double f0, double q, double gainDb, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double A = std::pow (10.0, clampGain (gainDb) / 40.0);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    const double s = 2.0 * std::sqrt (A) * alpha;
    return normalise (A * ((A + 1.0) + (A - 1.0) * p.cosW0 + s),
                      -2.0 * A * ((A - 1.0) + (A + 1.0) * p.cosW0),
                      A * ((A + 1.0) + (A - 1.0) * p.cosW0 - s),
                      (A + 1.0) - (A - 1.0) * p.cosW0 + s,
                      2.0 * ((A - 1.0) - (A + 1.0) * p.cosW0),
                      (A + 1.0) - (A - 1.0) * p.cosW0 - s);
}

BiquadCoefficients lowPass (double f0, double q, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    const double c = 1.0 - p.cosW0;
    return normalise (0.5 * c, c, 0.5 * c, 1.0 + alpha, -2.0 * p.cosW0, 1.0 - alpha);
}

BiquadCoefficients highPass (double f0, double q, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    const double c = 1.0 + p.cosW0;
    return normalise (0.5 * c, -c, 0.5 * c, 1.0 + alpha, -2.0 * p.cosW0, 1.0 - alpha);
}

BiquadCoefficients bandPass (double f0, double q, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    return normalise (alpha, 0.0, -alpha, 1.0 + alpha, -2.0 * p.cosW0, 1.0 - alpha);
}

BiquadCoefficients notch (double f0, double q, double fs) noexcept
{
    const auto p = prewarp (f0, fs);
    const double alpha = p.sinW0 / (2.0 * clampQ (q));
    return normalise (1.0, -2.0 * p.cosW0, 1.0, 1.0 + alpha, -2.0 * p.cosW0, 1.0 - alpha);
}

BiquadCoefficients lowPassFirstOrder (double f0, double fs) noexcept
{
    const double K = std::tan (kPi * clampFrequency (f0, fs) / fs);
    const double inv = 1.0 / (1.0 + K);
    return { K * inv, K * inv, 0.0, (K - 1.0) * inv, 0.0 };
}

BiquadCoefficients highPassFirstOrder (double f0, double fs) noexcept
{
    const double K = std::tan (kPi * clampFrequency (f0, fs) / fs);
    const double inv = 1.0 / (1.0 + K);
    return { inv, -inv, 0.0, (K - 1.0) * inv, 0.0 };
}

double butterworthSectionQ (int order, int section) noexcept
{
    const int n = std::max (1, order);
    const double theta = kPi * (2.0 * section + 1.0) / (2.0 * n);
    return 1.0 / (2.0 * std::sin (theta));
}

double qFromOctaves (double octaves) noexcept
{
    const double r = std::exp2 (std::max (octaves, 1.0e-3));
    return std::sqrt (r) / (r - 1.0);
}

double octavesFromQ (double q) noexcept
{
    // Inverse of Q = sqrt(r) / (r - 1):  r = ((1 + sqrt(1 + 4 Q^2)) / (2 Q))^2
    const double qq = std::max (q, 1.0e-3);
    const double s = (1.0 + std::sqrt (1.0 + 4.0 * qq * qq)) / (2.0 * qq);
    return std::log2 (s * s);
}

} // namespace zygote::eq::dsp::design
