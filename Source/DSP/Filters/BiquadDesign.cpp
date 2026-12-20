#include "DSP/Filters/BiquadDesign.h"

#include <complex>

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

double analogPeakingMagnitudeSquared (double x, double q, double gainDb) noexcept
{
    const double A = std::pow (10.0, clampGain (gainDb) / 40.0);
    const double qq = clampQ (q);
    const double d = 1.0 - x * x;
    const double num = d * d + (A * x / qq) * (A * x / qq);
    const double den = d * d + (x / (A * qq)) * (x / (A * qq));
    return num / den;
}

namespace
{
    /** Matched boost (gainDb >= 0). Returns false if the closed form is not realisable. */
    bool matchedBoost (double f0, double q, double gainDb, double fs, BiquadCoefficients& out) noexcept
    {
        const double qq = clampQ (q);
        const double f = std::min (clampFrequency (f0, fs), 0.49 * fs);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = kTwoPi * f / fs;

        // Poles: analog denominator s^2 + s w0/(A Q) + w0^2, damping zeta = 1 / (2 A Q).
        const double zeta = 1.0 / (2.0 * A * qq);
        const double decay = std::exp (-zeta * w0);
        double a1, sumA; // sumA = 1 + a1 + a2 = |1 - p|^2, formed without cancellation
        if (zeta <= 1.0)
        {
            const double theta = w0 * std::sqrt (1.0 - zeta * zeta);
            a1 = -2.0 * decay * std::cos (theta);
            const double oneMinusD = -std::expm1 (-zeta * w0);
            const double sh = std::sin (0.5 * theta);
            sumA = oneMinusD * oneMinusD + 4.0 * decay * sh * sh;
        }
        else
        {
            const double root = std::sqrt (zeta * zeta - 1.0);
            a1 = -2.0 * decay * std::cosh (w0 * root);
            // Two real poles r1, r2: 1 + a1 + a2 = (1 - r1)(1 - r2).
            sumA = std::expm1 (-(zeta - root) * w0) * std::expm1 (-(zeta + root) * w0);
        }
        const double a2 = decay * decay;

        // |H|^2 = (B0 phi0 + B1 phi1 + B2 phi2) / (A0 phi0 + A1 phi1 + A2 phi2),
        // phi0 = 1 - sin^2(w/2), phi1 = sin^2(w/2), phi2 = 4 phi0 phi1.
        const double A0 = sumA * sumA;
        const double A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
        const double A2 = -4.0 * a2;
        const double s = std::sin (0.5 * w0);
        const double phi1 = s * s, phi0 = 1.0 - phi1;
        if (! (phi1 > 1.0e-300) || ! (phi0 > 1.0e-300))
            return false;

        const double B0 = A0;                                                     // analog DC gain 1
        const double nyquistGain = analogPeakingMagnitudeSquared (0.5 * fs / f, qq, gainDb);
        const double B1 = A1 * nyquistGain;                                       // analog gain at Nyquist
        const double G = A * A * A * A;                                           // |H(f0)|^2
        // B2 = (G (A0 phi0 + A1 phi1 + A2 phi2) - B0 phi0 - B1 phi1) / phi2, rearranged so that no
        // small difference is divided by the small phi2 at low frequencies:
        const double B2 = A0 * (G - 1.0) / (4.0 * phi1) + A1 * (G - nyquistGain) / (4.0 * phi0) + G * A2;

        const double r0 = std::sqrt (B0), r1 = std::sqrt (B1);
        const double W = 0.5 * (r0 + r1);
        const double disc = W * W + B2;
        if (! (disc >= 0.0) || ! std::isfinite (disc))
            return false;
        const double b0 = 0.5 * (W + std::sqrt (disc));
        if (! (b0 > 0.0))
            return false;
        const double b1 = 0.5 * (r0 - r1);
        const double b2 = -B2 / (4.0 * b0);
        out = { b0, b1, b2, a1, a2 };
        return out.isFinite();
    }
} // namespace

BiquadCoefficients peakingMatched (double f0, double q, double gainDb, double fs) noexcept
{
    const double g = clampGain (gainDb);
    if (g == 0.0)
        return BiquadCoefficients::identity();

    BiquadCoefficients boost;
    if (! matchedBoost (f0, q, std::abs (g), fs, boost))
        return peakingBilinear (f0, q, g, fs);
    if (g > 0.0)
        return boost;

    // Cut = exact inverse of the boost: numerator and denominator swap, normalised by b0.
    const double inv = 1.0 / boost.b0;
    BiquadCoefficients cut { inv, boost.a1 * inv, boost.a2 * inv, boost.b1 * inv, boost.b2 * inv };
    if (! cut.isStable (0.0) || ! cut.isFinite())
        return peakingBilinear (f0, q, g, fs);
    return cut;
}

BiquadCoefficients bandPassMatched (double f0, double q, double fs) noexcept
{
    const double qq = clampQ (q);
    const double f = std::min (clampFrequency (f0, fs), 0.49 * fs);
    const double w0 = kTwoPi * f / fs;
    // Poles of s^2 + s w0/Q + w0^2 by impulse invariance (as in matchedBoost, A = 1).
    const double zeta = 1.0 / (2.0 * qq);
    const double decay = std::exp (-zeta * w0);
    double a1, sumA;
    if (zeta <= 1.0)
    {
        const double theta = w0 * std::sqrt (1.0 - zeta * zeta);
        a1 = -2.0 * decay * std::cos (theta);
        const double oneMinusD = -std::expm1 (-zeta * w0);
        const double sh = std::sin (0.5 * theta);
        sumA = oneMinusD * oneMinusD + 4.0 * decay * sh * sh;
    }
    else
    {
        const double root = std::sqrt (zeta * zeta - 1.0);
        a1 = -2.0 * decay * std::cosh (w0 * root);
        sumA = std::expm1 (-(zeta - root) * w0) * std::expm1 (-(zeta + root) * w0);
    }
    const double a2 = decay * decay;
    const double A0 = sumA * sumA, A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2), A2 = -4.0 * a2;
    const double s = std::sin (0.5 * w0);
    const double phi1 = s * s, phi0 = 1.0 - phi1;
    if (! (phi1 > 1.0e-300) || ! (phi0 > 1.0e-300))
        return bandPass (f0, q, fs);
    // Analog |H|^2 = (x/Q)^2 / ((1 - x^2)^2 + (x/Q)^2): 0 at DC, 1 at f0, T at Nyquist.
    const double xn = 0.5 * fs / f;
    const double nyquist = (xn / qq) * (xn / qq) / ((1.0 - xn * xn) * (1.0 - xn * xn) + (xn / qq) * (xn / qq));
    // Numerator with a zero at DC (b0 + b1 + b2 = 0): |N|^2 = B^2 phi1 - 4 b0 b2 phi2, B = b0 - b1 + b2.
    const double B1 = A1 * nyquist;
    const double B2 = A0 / (4.0 * phi1) + (A1 - B1) / (4.0 * phi0) + A2; // = (|D(w0)|^2 - B1 phi1) / phi2
    const double B = std::sqrt (B1);
    const double product = -0.25 * B2; // b0 b2
    const double disc = B * B / 16.0 - product;
    if (! (disc >= 0.0) || ! std::isfinite (disc))
        return bandPass (f0, q, fs);
    const double b0 = 0.25 * B + std::sqrt (disc), b2 = 0.25 * B - std::sqrt (disc);
    const BiquadCoefficients c { b0, -(b0 + b2), b2, a1, a2 };
    return c.isFinite() && c.isStable (0.0) ? c : bandPass (f0, q, fs);
}
BiquadCoefficients bandPassMatchedZeroPhase (double f0, double q, double fs) noexcept
{
    const double qq = clampQ (q);
    const double f = std::min (clampFrequency (f0, fs), 0.49 * fs);
    const double w0 = kTwoPi * f / fs;
    const double zeta = 1.0 / (2.0 * qq);
    const double decay = std::exp (-zeta * w0);
    const double a1 = zeta <= 1.0 ? -2.0 * decay * std::cos (w0 * std::sqrt (1.0 - zeta * zeta))
                                  : -2.0 * decay * std::cosh (w0 * std::sqrt (zeta * zeta - 1.0));
    const double a2 = decay * decay;
    // N(z) = b0 + b1 z^-1 + b2 z^-2 with b0 + b1 + b2 = 0 factors as (1 - z^-1)(b0 - b2 z^-1):
    // N(w0) = D(w0) gives b0 - b2 e^{-j w0} = D(w0) / (1 - e^{-j w0}) =: R.
    const std::complex<double> e1 = std::polar (1.0, -w0), e2 = std::polar (1.0, -2.0 * w0);
    const std::complex<double> d = 1.0 + a1 * e1 + a2 * e2;
    const std::complex<double> r = d / (1.0 - e1);
    const double sw = std::sin (w0);
    if (! (std::abs (sw) > 1.0e-12))
        return bandPass (f0, q, fs);
    const double b2 = r.imag() / sw;
    const double b0 = r.real() + b2 * std::cos (w0);
    const BiquadCoefficients c { b0, -(b0 + b2), b2, a1, a2 };
    return c.isFinite() && c.isStable (0.0) ? c : bandPass (f0, q, fs);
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
