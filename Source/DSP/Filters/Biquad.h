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

    /** |H|^2 from cos w and cos 2w (no complex arithmetic; used on dense design grids):
        |N|^2 = b0^2 + b1^2 + b2^2 + 2 (b0 b1 + b1 b2) cos w + 2 b0 b2 cos 2w, same for D. */
    [[nodiscard]] double magnitudeSquared (double cosW, double cos2W) const noexcept
    {
        const double num = b0 * b0 + b1 * b1 + b2 * b2 + 2.0 * (b0 * b1 + b1 * b2) * cosW + 2.0 * b0 * b2 * cos2W;
        const double den = 1.0 + a1 * a1 + a2 * a2 + 2.0 * (a1 + a1 * a2) * cosW + 2.0 * a2 * cos2W;
        return num / den;
    }

    [[nodiscard]] double magnitudeDb (double cosW, double cos2W) const noexcept
    {
        return 10.0 * std::log10 (std::max (magnitudeSquared (cosW, cos2W), 1.0e-30));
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
