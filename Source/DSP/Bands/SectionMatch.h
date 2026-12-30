#pragma once

#include "DSP/Filters/Biquad.h"

#include <complex>

namespace zygote::eq::dsp
{
/** One analog section of first or second order, in s normalised to its band frequency (s = j f / hz):

        H(s) = (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0). */
struct AnalogSection
{
    double n2 = 0.0, n1 = 0.0, n0 = 1.0;
    double d2 = 0.0, d1 = 0.0, d0 = 1.0;
    bool allPass = false;

    [[nodiscard]] double magnitudeSquared (double r) const noexcept
    {
        const double r2 = r * r;
        const double a = n0 - n2 * r2, b = n1 * r, c = d0 - d2 * r2, d = d1 * r;
        const double den = c * c + d * d;
        return den > 0.0 ? (a * a + b * b) / den : 0.0;
    }
    [[nodiscard]] std::complex<double> response (double r) const noexcept
    {
        const std::complex<double> num (n0 - n2 * r * r, n1 * r), den (d0 - d2 * r * r, d1 * r);
        return num / den;
    }
};

/** The digital section that follows an analog one up to Nyquist (docs/FILTER_DESIGN.md section 2.4).

    A digital second-order section is the bilinear transform of an analog one, so its squared magnitude
    is a ratio of quadratics in X = tan^2(w/2) / t0:

        |H|^2 = (b0 + b1 X + b2 X^2) / (1 + a1 X + a2 X^2).

    The plain bilinear transform copies the analog coefficients and squeezes the curve towards Nyquist.
    Here the coefficients are fitted to the true analog |H(f)|^2 instead: exact at DC and at the band's own
    frequency (what is set there is what plays there), and in between by least squares of the relative error at
    about 20 frequencies (the features of the section and the top of the band), re-weighted twice by the
    previous denominator. Any solution with b1 > -2 sqrt(b0 b2) and
    a1 > -2 sqrt(a2) is the squared magnitude of a stable, minimum-phase section; when the free solution
    leaves that region, the best of a small set of constrained solutions is taken. Cuts and rising shelves
    are designed as the exact inverse of the reciprocal section, so a boost and the equal cut cancel.

    High-pass sections keep their double zero at DC, notches their zeros on the unit circle, all-passes
    their unit magnitude. Measured against the analog prototype up to 20 kHz (docs/MEASUREMENTS.md): bells
    of any frequency to 30 kHz, Q 0.1 to 40 and +-30 dB stay within 1.1 dB (median 0.04 dB) at 44.1 and
    48 kHz. No allocation; a design takes about a microsecond. */
[[nodiscard]] BiquadCoefficients matchedSection (const AnalogSection& a, double hz, double fs) noexcept;

} // namespace zygote::eq::dsp
