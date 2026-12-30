#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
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

/** 10 log10 (power) within 1e-6 dB, about four times faster than std::log10: for curves of thousands of points.
    Below 1e-30: -300 dB. */
[[nodiscard]] inline double fastPowerDb (double power) noexcept
{
    const auto bits = std::bit_cast<std::uint64_t> (power > 1.0e-30 ? power : 1.0e-30);
    const double exponent = (double) ((int) ((bits >> 52) & 0x7ff) - 1023);
    const double m = std::bit_cast<double> ((bits & 0x000fffffffffffffull) | 0x3ff0000000000000ull); // 1 .. 2
    // ln m = ln sqrt 2 + 2 atanh t, |t| < 0.172
    const double t = (m - std::numbers::sqrt2) / (m + std::numbers::sqrt2), t2 = t * t;
    const double ln = 0.5 * std::numbers::ln2 + 2.0 * t * (1.0 + t2 * (1.0 / 3.0 + t2 * (1.0 / 5.0 + t2 * (1.0 / 7.0 + t2 / 9.0))));
    return (10.0 / std::numbers::ln10) * (exponent * std::numbers::ln2 + ln);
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
