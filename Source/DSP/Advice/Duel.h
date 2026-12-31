#pragma once

#include "DSP/Advice/LevelMap.h"
#include "DSP/EqParameters.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::eq::dsp
{
/** Finds the curve somebody likes from a few choices between two sounds (docs/ADVICE.md section 6). Closed form, no network.

    A taste is a point in five broad directions: tilt, bass, body, presence, air (dB of five ordinary bands). It is known
    as a Gaussian, mean t and covariance P. Somebody asked for the better of a and b takes the one closer to the taste, with a
    taste that wavers by s from one time to the next, so P(a) = Phi (z), z = (d.t - k) / sqrt (v), d = a - b,
    k = d.(a + b) / 2, v = d.P d + s^2 |d|^2, and the answer moves the Gaussian by its exact first two moments:

        t += +- P d l / sqrt (v),   P -= P d (P d)' l (l + z') / v,   z' = +-z,  l = phi (z') / Phi (z').

    "No difference" says that the taste lies about halfway: a measurement of d.t = k with twice the variance of the wavering.
    Every question is put where the uncertainty is largest, as far apart as it takes to hear it. Every pair lies around what is
    known so far, so even answers given at random lead somewhere: at the end the curve found meets the untouched sound, twice, and
    only when it wins both times is it the result. Twelve questions at most, these two included. */
class Duel
{
public:
    static constexpr int kDirections = 5, kMostQuestions = 12, kFewestQuestions = 7, kChecks = 2;
    static constexpr double kSmallest = 0.6; // dB: less in a direction is no change
    using Point = std::array<double, kDirections>; // dB

    enum class Answer
    {
        A,
        B,
        Same
    };
    struct Pair
    {
        Point a {}, b {};
    };
    /** What is known about the taste: kept from one session to the next. */
    struct Taste
    {
        Point t {};
        std::array<std::array<double, kDirections>, kDirections> p {};
        int answers = 0;
        Taste();
    };

    /** level: the average levels of the sound the questions are put on (Signature::Levels): a direction it hardly has is not
        asked about. A taste from before starts wider than it ended: people change. */
    Duel (const Taste& before, const std::array<double, LevelMap::kBands>& level, std::uint32_t seed);

    /** The question now; a and b are at random sides. */
    [[nodiscard]] const Pair& question() const noexcept { return pair; }
    void answer (Answer answer);
    [[nodiscard]] int asked() const noexcept { return count; }
    [[nodiscard]] bool finished() const noexcept { return done; }
    [[nodiscard]] const Taste& taste() const noexcept { return known; }
    /** The curve to offer: what was found, in the directions this sound has, or nothing. */
    [[nodiscard]] Point result() const noexcept;
    /** The largest uncertainty left among the directions that can be heard (dB). */
    [[nodiscard]] double uncertainty() const noexcept;

    /** A point as ordinary bands; those below `smallest` dB are left out. */
    [[nodiscard]] static std::vector<BandSettings> bands (const Point& p, double smallest = 0.0);
    /** How much louder a point makes a sound with these levels (K-weighted, dB): to compare at equal loudness. */
    [[nodiscard]] static double loudnessChange (const Point& p, const std::array<double, LevelMap::kBands>& level);

private:
    void ask();
    void check();
    [[nodiscard]] Point found() const noexcept;

    Taste known;
    Point audible {}; // how much of a dB of each direction is heard on this sound
    Pair pair;
    Point checked {}; // the curve that meets the untouched sound
    int count = 0, checks = 0, won = 0;
    bool done = false, checking = false, foundIsA = false;
    std::uint32_t random = 1;
};

} // namespace zygote::eq::dsp
