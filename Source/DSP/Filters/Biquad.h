#pragma once

#include "DSP/Core/MathUtils.h"

#include <complex>

namespace zygote::eq::dsp
{
/** Normalised second-order section  H(z) = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2). */
struct BiquadCoefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    [[nodiscard]] static constexpr BiquadCoefficients identity() noexcept { return {}; }

    /** Stability of the denominator (both poles strictly inside the unit circle):
        |a2| < 1 and |a1| < 1 + a2 (Schur–Cohn / Jury conditions for a second-order polynomial). */
    [[nodiscard]] bool isStable (double margin = 1.0e-9) const noexcept
    {
        return std::abs (a2) < 1.0 - margin && std::abs (a1) < 1.0 + a2 - margin;
    }

    [[nodiscard]] bool isFinite() const noexcept
    {
        return std::isfinite (b0) && std::isfinite (b1) && std::isfinite (b2) && std::isfinite (a1) && std::isfinite (a2);
    }

    /** Complex response at normalised angular frequency w (rad/sample). */
    [[nodiscard]] std::complex<double> response (double w) const noexcept
    {
        const std::complex<double> z1 = std::polar (1.0, -w);
        const std::complex<double> z2 = z1 * z1;
        return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
    }

    /** s = sin^2(w/2), the frequency variable of magnitudeSquared(). */
    [[nodiscard]] static double sinHalfSquared (double w) noexcept
    {
        const double s = std::sin (0.5 * w);
        return s * s;
    }

    /** |H|^2 in the "phi" form (no complex arithmetic; used on dense design grids):
            |N|^2 = (b0 + b1 + b2)^2 phi0 + (b0 - b1 + b2)^2 phi1 - 4 b0 b2 phi2,
            phi1 = s = sin^2(w/2), phi0 = 1 - s, phi2 = 4 phi0 phi1, same for D with (1, a1, a2).
        Algebraically equal to the textbook cos w / cos 2w expansion, but the sums are formed before
        squaring, so low-frequency sections (coefficients near (1, -2, 1)) keep full relative
        precision: the expansion loses about four digits for a 25 Hz bell at 44.1 kHz. */
    [[nodiscard]] double magnitudeSquared (double s) const noexcept
    {
        const double p0 = 1.0 - s, p2 = 4.0 * p0 * s;
        const double nSum = b0 + b1 + b2, nDiff = b0 - b1 + b2;
        const double dSum = 1.0 + a1 + a2, dDiff = 1.0 - a1 + a2;
        const double num = nSum * nSum * p0 + nDiff * nDiff * s - 4.0 * b0 * b2 * p2;
        const double den = dSum * dSum * p0 + dDiff * dDiff * s - 4.0 * a2 * p2;
        return num / den;
    }

    [[nodiscard]] double magnitudeDb (double s) const noexcept
    {
        return 10.0 * std::log10 (std::max (magnitudeSquared (s), 1.0e-30));
    }
};

/** Transposed Direct Form II section in double precision (docs/FILTER_DESIGN.md section 3):
        y  = b0 x + s1
        s1 = b1 x - a1 y + s2
        s2 = b2 x - a2 y
    Two state variables, low round-off noise in double precision, and it accepts coefficient
    updates between samples (the smoothing scheme keeps consecutive coefficient sets close). */
class Biquad
{
public:
    void setCoefficients (const BiquadCoefficients& c) noexcept { k = c; }
    [[nodiscard]] const BiquadCoefficients& coefficients() const noexcept { return k; }
    void reset() noexcept { s1 = s2 = 0.0; }
    /** State access for batched (SIMD) runs of several identical sections. */
    void getState (double& a, double& b) const noexcept { a = s1; b = s2; }
    void setState (double a, double b) noexcept { s1 = a; s2 = b; }

    double process (double x) noexcept
    {
        const double y = k.b0 * x + s1;
        s1 = k.b1 * x - k.a1 * y + s2;
        s2 = k.b2 * x - k.a2 * y;
        return y;
    }

private:
    BiquadCoefficients k;
    double s1 = 0.0, s2 = 0.0;
};

} // namespace zygote::eq::dsp
