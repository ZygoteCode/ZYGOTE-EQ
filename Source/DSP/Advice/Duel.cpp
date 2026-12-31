#include "DSP/Advice/Duel.h"

#include "DSP/Advice/Advisor.h"
#include "DSP/Bands/BandDesign.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    constexpr int N = Duel::kDirections;
    constexpr double kWavering = 1.6;  // dB: how far the same person is from the same choice, per direction
    constexpr double kFarthest = 8.0;  // dB: no curve offered or kept goes further in one direction
    constexpr double kStart = 3.0;     // dB: what tastes are like before the first question

    BandSettings direction (int i, double gain) noexcept
    {
        BandSettings b;
        b.used = true;
        b.gainDb = gain;
        b.q = std::sqrt (0.5);
        switch (i)
        {
            case 0: // tilt: brighter with darker lows, or the opposite
                b.shape = BandShape::Tilt;
                b.frequency = 900.0;
                b.slope = 6;
                break;
            case 1: // bass
                b.shape = BandShape::LowShelf;
                b.frequency = 110.0;
                break;
            case 2: // body
                b.frequency = 330.0;
                b.q = 0.7;
                break;
            case 3: // presence
                b.frequency = 3000.0;
                b.q = 0.7;
                break;
            default: // air
                b.shape = BandShape::HighShelf;
                b.frequency = 9000.0;
                break;
        }
        return b;
    }

    double normalDensity (double x) noexcept { return 0.3989422804014327 * std::exp (-0.5 * x * x); }
    double normalShare (double x) noexcept { return 0.5 * std::erfc (-x * 0.7071067811865476); }
} // namespace

Duel::Taste::Taste()
{
    for (int i = 0; i < N; ++i)
        p[(std::size_t) i][(std::size_t) i] = kStart * kStart * (i == 0 ? 0.6 : 1.0);
}

std::vector<BandSettings> Duel::bands (const Point& p, double smallest)
{
    std::vector<BandSettings> v;
    for (int i = 0; i < N; ++i)
        if (std::abs (p[(std::size_t) i]) > smallest)
            v.push_back (direction (i, p[(std::size_t) i]));
    return v;
}

double Duel::loudnessChange (const Point& p, const std::array<double, LevelMap::kBands>& level)
{
    std::array<BandDesign, N> design;
    for (int i = 0; i < N; ++i)
    {
        const auto b = direction (i, p[(std::size_t) i]);
        designBand (b, b.gainDb, b.q, 48000.0, design[(std::size_t) i]);
    }
    double before = 0.0, after = 0.0;
    for (int b = 0; b < LevelMap::kBands; ++b)
    {
        if (level[(std::size_t) b] <= -115.0)
            continue;
        const double hz = LevelMap::centreHz (b), power = dbToPower (level[(std::size_t) b]) * loudnessWeight (hz);
        double h = 1.0;
        for (const auto& d : design)
            if (d.count > 0)
                h *= d.analogPower (hz);
        before += power;
        after += power * h;
    }
    return before > 0.0 ? 10.0 * std::log10 (after / before) : 0.0;
}

Duel::Duel (const Taste& before, const std::array<double, LevelMap::kBands>& level, std::uint32_t seed) : known (before), random (seed | 1u)
{
    if (known.answers > 0)
        for (int i = 0; i < N; ++i)
            known.p[(std::size_t) i][(std::size_t) i] += 1.0;
    // A dB of a direction counts by the loudness it moves: the mean of its curve over the bands, weighted as the ear weighs them.
    double top = -200.0;
    for (int b = 0; b < LevelMap::kBands; ++b)
        top = std::max (top, level[(std::size_t) b] + earWeightDb (LevelMap::centreHz (b)));
    std::array<BandDesign, N> design;
    for (int i = 0; i < N; ++i)
    {
        const auto b = direction (i, 6.0);
        designBand (b, b.gainDb, b.q, 48000.0, design[(std::size_t) i]);
    }
    double weights = 0.0;
    Point moved {};
    for (int b = 0; b < LevelMap::kBands; ++b)
    {
        const double w = std::exp (0.0690775527898 * std::max (-60.0, level[(std::size_t) b] + earWeightDb (LevelMap::centreHz (b)) - top));
        weights += w;
        for (int i = 0; i < N; ++i)
            moved[(std::size_t) i] += w * std::abs (fastPowerDb (design[(std::size_t) i].analogPower (LevelMap::centreHz (b)))) / 6.0;
    }
    for (int i = 0; i < N; ++i)
        audible[(std::size_t) i] = std::clamp (moved[(std::size_t) i] / std::max (weights, 1.0e-9) / 0.25, 0.0, 1.0); // a quarter of the sound is as good as all of it
    ask();
}

double Duel::uncertainty() const noexcept
{
    double most = 0.0;
    for (int i = 0; i < N; ++i)
        if (audible[(std::size_t) i] > 0.15)
            most = std::max (most, std::sqrt (known.p[(std::size_t) i][(std::size_t) i]) * audible[(std::size_t) i]);
    return most;
}

Duel::Point Duel::found() const noexcept
{
    Point p {};
    for (int i = 0; i < N; ++i)
        if (audible[(std::size_t) i] > 0.15 && std::abs (known.t[(std::size_t) i]) > kSmallest)
            p[(std::size_t) i] = known.t[(std::size_t) i];
    return p;
}

Duel::Point Duel::result() const noexcept
{
    if (! checking)
        return found(); // stopped early: what is known so far
    return done && won < kChecks ? Point {} : checked;
}

/** The curve found and the untouched sound, at random sides. */
void Duel::check()
{
    random = random * 1664525u + 1013904223u;
    foundIsA = ((random >> 16) & 1u) != 0;
    pair.a = foundIsA ? checked : Point {};
    pair.b = foundIsA ? Point {} : checked;
}

void Duel::ask()
{
    if (count >= kMostQuestions - kChecks || (count >= kFewestQuestions && uncertainty() < 1.35))
    {
        checked = found();
        checking = true;
        done = bands (checked).empty(); // nothing to compare: it is liked as it is
        if (! done)
            check();
        return;
    }
    // The direction in which the least is known, as it is heard: the main axis of the uncertainty (power iteration), started from
    // the largest single one so that the first questions are the plain ones.
    Point d {};
    int most = 0;
    for (int i = 0; i < N; ++i)
        if (known.p[(std::size_t) i][(std::size_t) i] * audible[(std::size_t) i] * audible[(std::size_t) i] > known.p[(std::size_t) most][(std::size_t) most] * audible[(std::size_t) most] * audible[(std::size_t) most] + 1.0e-9)
            most = i;
    d[(std::size_t) most] = 1.0;
    if (count >= N)
        for (int round = 0; round < 12; ++round)
        {
            Point next {};
            double size = 0.0;
            for (int i = 0; i < N; ++i)
            {
                for (int j = 0; j < N; ++j)
                    next[(std::size_t) i] += audible[(std::size_t) i] * known.p[(std::size_t) i][(std::size_t) j] * audible[(std::size_t) j] * d[(std::size_t) j];
                size += next[(std::size_t) i] * next[(std::size_t) i];
            }
            size = std::sqrt (std::max (size, 1.0e-12));
            for (int i = 0; i < N; ++i)
                d[(std::size_t) i] = next[(std::size_t) i] / size;
        }
    double spread = 0.0, heard = 0.0;
    for (int i = 0; i < N; ++i)
    {
        for (int j = 0; j < N; ++j)
            spread += d[(std::size_t) i] * known.p[(std::size_t) i][(std::size_t) j] * d[(std::size_t) j];
        heard += d[(std::size_t) i] * d[(std::size_t) i] * audible[(std::size_t) i];
    }
    // Far enough apart to be heard, not further than the uncertainty makes useful.
    const double half = std::clamp (0.9 * std::sqrt (std::max (spread, 0.0)), 1.6, 3.6) / std::max (0.5, heard);
    random = random * 1664525u + 1013904223u;
    const double side = (random >> 16) & 1u ? 1.0 : -1.0;
    for (int i = 0; i < N; ++i)
    {
        const auto k = (std::size_t) i;
        pair.a[k] = std::clamp (known.t[k] + side * half * d[k], -kFarthest, kFarthest);
        pair.b[k] = std::clamp (known.t[k] - side * half * d[k], -kFarthest, kFarthest);
    }
}

void Duel::answer (Answer a)
{
    if (done)
        return;
    Point d {}, pd {};
    double k = 0.0, size = 0.0, dt = 0.0, spread = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const auto j = (std::size_t) i;
        d[j] = pair.a[j] - pair.b[j];
        k += 0.5 * d[j] * (pair.a[j] + pair.b[j]);
        size += d[j] * d[j];
        dt += d[j] * known.t[j];
    }
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            pd[(std::size_t) i] += known.p[(std::size_t) i][(std::size_t) j] * d[(std::size_t) j];
    for (int i = 0; i < N; ++i)
        spread += d[(std::size_t) i] * pd[(std::size_t) i];
    double step = 0.0, shrink = 0.0;
    if (a == Answer::Same)
    {
        const double v = spread + 2.0 * kWavering * kWavering * size;
        step = (k - dt) / v;
        shrink = 1.0 / v;
    }
    else
    {
        const double v = spread + kWavering * kWavering * size, sign = a == Answer::A ? 1.0 : -1.0, z = sign * (dt - k) / std::sqrt (v);
        const double l = z > -30.0 ? normalDensity (z) / std::max (normalShare (z), 1.0e-300) : -z;
        step = sign * l / std::sqrt (v);
        shrink = l * (l + z) / v;
    }
    for (int i = 0; i < N; ++i)
        known.t[(std::size_t) i] = std::clamp (known.t[(std::size_t) i] + step * pd[(std::size_t) i], -kFarthest, kFarthest);
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            known.p[(std::size_t) i][(std::size_t) j] -= shrink * pd[(std::size_t) i] * pd[(std::size_t) j];
    ++known.answers;
    ++count;
    if (! checking)
    {
        ask();
        return;
    }
    ++checks;
    won += (a == Answer::A && foundIsA) || (a == Answer::B && ! foundIsA) ? 1 : 0;
    done = won < checks || checks == kChecks;
    if (! done)
        check();
}

} // namespace zygote::eq::dsp
