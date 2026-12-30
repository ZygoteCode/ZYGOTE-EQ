#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::eq::dsp
{
/** The laws the dynamic bands share (docs/MATHEMATICAL_MODEL.md section 9.1). */
namespace dynamics
{
    inline constexpr double kKneeDb = 6.0;
    inline constexpr double kSilenceDb = -110.0; // below this a detector hears nothing and nothing acts

    /** How far over the threshold counts, with a soft knee that starts at the threshold: 0 below it, over^2 / 2K inside
        the knee, a straight line above. Continuous with its slope. */
    [[nodiscard]] inline double knee (double over) noexcept
    {
        return over <= 0.0 ? 0.0 : (over < kKneeDb ? over * over / (2.0 * kKneeDb) : over - 0.5 * kKneeDb);
    }
    /** The part of the range in use, 0 .. 1, for y = slope * knee / range: proportional up to 0.75, then round into 1, which
        it reaches at y = 1.25. */
    [[nodiscard]] inline double saturate (double y) noexcept
    {
        return y <= 0.75 ? std::max (y, 0.0) : (y >= 1.25 ? 1.0 : y - (y - 0.75) * (y - 0.75));
    }
    /** Size of the change (dB, 0 .. range) `over` dB above the threshold. A larger range never gives a smaller change. */
    [[nodiscard]] inline double change (double over, double range, double slope) noexcept
    {
        return range > 0.0 ? range * saturate (slope * knee (over) / range) : 0.0;
    }
    /** How far above the threshold the whole range is in use, and the slope that puts this point somewhere. */
    [[nodiscard]] inline double fullAt (double range, double slope) noexcept
    {
        const double k = 1.25 * range / std::max (slope, 1.0e-3);
        return k < 0.5 * kKneeDb ? std::sqrt (2.0 * kKneeDb * k) : k + 0.5 * kKneeDb;
    }
    [[nodiscard]] inline double slopeFor (double range, double fullDb) noexcept
    {
        return 1.25 * range / std::max (knee (fullDb), 1.0e-3);
    }
    inline constexpr double kMinSlope = 0.1, kMaxSlope = 4.0;

    /** Automatic times of a band at a frequency (seconds): the attack takes two and a half periods, the fast release thirty,
        both within limits that keep the lows clean and the highs smooth; a slow follower holds what lasts. */
    struct Times
    {
        double attack = 0.01, release = 0.1, slowAttack = 0.6, slowRelease = 1.0;
    };
    [[nodiscard]] inline Times automaticTimes (double hz, double speed) noexcept
    {
        const double f = std::max (hz, 10.0), s = 1.0 / std::clamp (speed, 0.05, 20.0);
        Times t;
        t.attack = s * std::clamp (2.5 / f, 0.0008, 0.030);
        t.release = s * std::clamp (30.0 / f, 0.030, 0.240);
        t.slowAttack = std::min (10.0 * t.release, s * 1.0);
        t.slowRelease = std::min (5.0 * t.release, s * 1.0);
        return t;
    }

    /** One value that rises with one time and falls with another. */
    inline double follow (double value, double wanted, double rise, double fall) noexcept
    {
        return wanted + (wanted > value ? rise : fall) * (value - wanted);
    }
} // namespace dynamics
} // namespace zygote::eq::dsp
