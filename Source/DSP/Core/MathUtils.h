#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/*  Numeric conventions (docs/MATHEMATICAL_MODEL.md, section 0)
    - All filter states, coefficients and design computations are double precision; audio buffers
      stay float.
    - Power levels:     L = 10 log10(max(e, 1e-12))   -> floor -120 dB
    - Amplitude levels: L = 20 log10(max(|a|, 1e-6))  -> floor -120 dB
    - Gains are in dB, positive = boost.                                                          */

namespace zygote::eq::dsp
{
inline constexpr double kPi           = std::numbers::pi;
inline constexpr double kTwoPi        = 2.0 * std::numbers::pi;
inline constexpr double kMinPower     = 1.0e-12;
inline constexpr double kMinAmplitude = 1.0e-6;
inline constexpr double kFloorDb      = -120.0;
inline constexpr double kDbToNeper    = 0.11512925464970228420; // ln(10) / 20

[[nodiscard]] inline double powerToDb (double power) noexcept
{
    return 10.0 * std::log10 (std::max (power, kMinPower));
}

[[nodiscard]] inline double amplitudeToDb (double amplitude) noexcept
{
    return 20.0 * std::log10 (std::max (std::abs (amplitude), kMinAmplitude));
}

[[nodiscard]] inline double dbToAmplitude (double db) noexcept
{
    return std::exp (db * kDbToNeper);
}

[[nodiscard]] inline double dbToPower (double db) noexcept
{
    return std::exp (db * 2.0 * kDbToNeper);
}

template <typename T>
[[nodiscard]] constexpr T clamp01 (T x) noexcept
{
    return std::clamp (x, T (0), T (1));
}

/** S(x; lo, hi): 0 below lo, 1 above hi, t^2 (3 - 2t) in between. Monotone, C1, bounded. */
[[nodiscard]] inline double smoothstep (double x, double lo, double hi) noexcept
{
    if (! (hi > lo))
        return x >= hi ? 1.0 : 0.0;
    const double t = clamp01 ((x - lo) / (hi - lo));
    return t * t * (3.0 - 2.0 * t);
}

/** Replaces NaN / infinity by zero, so a corrupt host sample cannot poison recursive state. */
[[nodiscard]] inline double sanitise (double x) noexcept
{
    return std::isfinite (x) ? x : 0.0;
}

/** One-pole smoothing coefficient a = exp(-1 / (tau fs)): 63 % of a step after tau seconds. */
[[nodiscard]] inline double onePoleCoefficient (double tauSeconds, double sampleRate) noexcept
{
    if (! (tauSeconds > 0.0) || ! (sampleRate > 0.0))
        return 0.0;
    return std::exp (-1.0 / (tauSeconds * sampleRate));
}

} // namespace zygote::eq::dsp
