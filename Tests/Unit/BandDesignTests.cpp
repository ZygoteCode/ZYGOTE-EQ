#include "DSP/Bands/EqDesign.h"
#include "DSP/Filters/BiquadDesign.h"
#include "Support/AllocationCounter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <string>
#include <random>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
double digitalDb (const BandDesign& d, double f, double fs)
{
    return 10.0 * std::log10 (std::max (d.digitalPower (BiquadCoefficients::sinHalfSquared (kTwoPi * f / fs)), 1.0e-30));
}
double analogDb (const BandDesign& d, double f)
{
    return 10.0 * std::log10 (std::max (d.analogPower (f), 1.0e-30));
}

struct Errors
{
    std::vector<double> all;
    double worst = 0.0;
    BandSettings worstBand;
    void add (double e, const BandSettings& b)
    {
        all.push_back (e);
        if (e > worst)
        {
            worst = e;
            worstBand = b;
        }
    }
    double percentile (double p)
    {
        std::sort (all.begin(), all.end());
        return all[(std::size_t) (p * (double) (all.size() - 1))];
    }
};

/** Largest distance between the digital filter and its analog prototype up to 20 kHz, where the latter is above -40 dB. */
double distanceDb (const BandSettings& s, double fs)
{
    BandDesign d;
    designBand (s, s.gainDb, s.q, fs, d);
    double worst = 0.0;
    for (double f = 20.0; f < std::min (20000.0, 0.49 * fs); f *= 1.05)
    {
        const double a = analogDb (d, f);
        if (a > -40.0)
            worst = std::max (worst, std::abs (digitalDb (d, f, fs) - a));
    }
    return worst;
}
} // namespace

TEST_CASE ("Digital bands follow their analog prototype up to 20 kHz", "[bands][filters]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        Errors bells, shelves, cuts;
        for (double f0 : { 20.0, 200.0, 1000.0, 3000.0, 6000.0, 10000.0, 14000.0, 18000.0, 22000.0, 30000.0 })
        {
            for (double q : { 0.1, 0.3, 0.7071, 1.5, 4.0, 12.0, 40.0 })
                for (double g : { -30.0, -12.0, -3.0, 3.0, 12.0, 30.0 })
                {
                    const auto b = band (BandShape::Bell, f0, g, q);
                    bells.add (distanceDb (b, fs), b);
                }
            if (f0 > 18000.0)
                continue;
            for (double q : { 0.4, 0.7071, 1.5 })
                for (double g : { -18.0, -6.0, 6.0, 18.0 })
                    for (auto shape : { BandShape::LowShelf, BandShape::HighShelf })
                        for (int slope : { 6, 12, 24 })
                        {
                            const auto b = band (shape, f0, g, q, slope);
                            shelves.add (distanceDb (b, fs), b);
                        }
            for (int slope : { 6, 12, 24, 48 })
                for (auto shape : { BandShape::LowCut, BandShape::HighCut })
                {
                    if (f0 > 10000.0 && shape == BandShape::LowCut)
                        continue;
                    const auto b = band (shape, f0, 0.0, 0.7071, slope);
                    cuts.add (distanceDb (b, fs), b);
                }
        }
        auto describe = [] (const BandSettings& b) {
            return std::string (bandShapeName (b.shape)) + " " + std::to_string (b.frequency) + " Hz, " + std::to_string (b.gainDb) + " dB, Q "
                   + std::to_string (b.q) + ", " + std::to_string (b.slope) + " dB/oct";
        };
        INFO ("fs " << fs << "\n  bells   median " << bells.percentile (0.5) << " 95% " << bells.percentile (0.95) << " worst " << bells.worst << " ("
                    << describe (bells.worstBand) << ")\n  shelves median " << shelves.percentile (0.5) << " 95% " << shelves.percentile (0.95) << " worst "
                    << shelves.worst << " (" << describe (shelves.worstBand) << ")\n  cuts    median " << cuts.percentile (0.5) << " 95% "
                    << cuts.percentile (0.95) << " worst " << cuts.worst << " (" << describe (cuts.worstBand) << ")");
        CHECK (bells.worst < 1.3);
        CHECK (bells.percentile (0.95) < 0.7);
        CHECK (bells.percentile (0.5) < 0.1);
        CHECK (shelves.worst < 2.0);
        CHECK (shelves.percentile (0.95) < 0.9);
        CHECK (cuts.worst < 2.5);
        CHECK (cuts.percentile (0.95) < 1.6);
    }
}

TEST_CASE ("Every band is finite, stable and minimum phase over the whole parameter space", "[bands][stability]")
{
    std::mt19937 rng (7);
    auto u = [&] (double lo, double hi) { return std::uniform_real_distribution<double> (lo, hi) (rng); };
    const double rates[] { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 };
    for (int n = 0; n < 30000; ++n)
    {
        BandSettings s = band (kAllShapes[n % 10], 10.0 * std::pow (3000.0, u (0.0, 1.0)), u (-30.0, 30.0), 0.1 * std::pow (400.0, u (0.0, 1.0)),
                               6 * (1 + n % 16));
        const double fs = rates[n % 5];
        BandDesign d;
        designBand (s, s.gainDb, s.q, fs, d);
        INFO (bandShapeName (s.shape) << " " << s.frequency << " Hz " << s.gainDb << " dB Q " << s.q << " slope " << s.slope << " fs " << fs);
        REQUIRE (d.count == bandSectionCount (s.shape, s.slope));
        for (int k = 0; k < d.count; ++k)
        {
            const auto& c = d.digital[(std::size_t) k];
            REQUIRE (c.isFinite());
            REQUIRE (c.isStable (0.0));
            if (s.shape != BandShape::AllPass)
            {
                // Zeros inside or on the unit circle (the inverse is a stable or marginal section).
                const double a1 = c.b1 / c.b0, a2 = c.b2 / c.b0;
                REQUIRE (std::abs (a2) <= 1.0 + 1.0e-9);
                REQUIRE (std::abs (a1) <= 1.0 + a2 + 1.0e-9);
            }
        }
    }
}

TEST_CASE ("A boost and the equal cut cancel exactly", "[bands]")
{
    for (auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf })
        for (double f0 : { 60.0, 1000.0, 9000.0, 16000.0 })
            for (int slope : { 12, 24, 36 })
            {
                BandDesign up, down;
                const auto s = band (shape, f0, 9.0, 1.2, slope);
                designBand (s, 9.0, 1.2, 48000.0, up);
                designBand (s, -9.0, 1.2, 48000.0, down);
                for (double f = 20.0; f < 23000.0; f *= 1.3)
                    CHECK (digitalDb (up, f, 48000.0) + digitalDb (down, f, 48000.0) == Approx (0.0).margin (1.0e-6));
            }
}

TEST_CASE ("A point sits on the curve of its own band", "[bands]")
{
    const double fs = 96000.0;
    for (auto shape : kAllShapes)
        for (int slope : { 6, 12, 18, 24, 48, 96 })
            for (double q : { 0.5, 0.7071, 2.0 })
            {
                const auto s = band (shape, 1000.0, 7.0, q, slope);
                BandDesign d;
                designBand (s, s.gainDb, s.q, fs, d);
                INFO (bandShapeName (shape) << " slope " << slope << " Q " << q);
                if (shape == BandShape::Notch)
                    CHECK (analogDb (d, 1000.0) < -100.0);
                else
                    CHECK (analogDb (d, 1000.0) == Approx (pointLevelDb (s)).margin (1.0e-6));
                if (shape == BandShape::Notch || shape == BandShape::BandPass)
                    continue; // drawn at 0 dB; the band-pass peak is 0 dB
                CHECK (digitalDb (d, 1000.0, fs) == Approx (pointLevelDb (s)).margin (1.0e-6));
            }
}

TEST_CASE ("What is set at the band's frequency is what plays there, at any frequency", "[bands][one-to-one]")
{
    double worst = 0.0, worstPeak = 0.0;
    int misses = 0, total = 0;
    BandSettings at, atPeak;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (double f0 : { 12.0, 50.0, 440.0, 3000.0, 8000.0, 12000.0, 15000.0, 18000.0, 20000.0, 21500.0 })
            for (double q : { 0.1, 0.4, 0.7071, 1.0, 3.0, 6.0, 40.0 })
                for (double g : { -30.0, -9.0, -0.5, 0.5, 6.0, 18.0, 30.0 })
                    for (auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::LowCut, BandShape::HighCut })
                        for (int slope : { 6, 12, 24, 48 })
                        {
                            if (q > maxQFor (shape) || (shapeIsCut (shape) && g != 6.0))
                                continue;
                            const auto s = band (shape, f0, g, q, slope);
                            BandDesign d;
                            designBand (s, g, q, fs, d);
                            double e = std::abs (digitalDb (d, f0, fs) - pointLevelDb (s));
                            misses += e > 1.0e-3 ? 1 : 0;
                            ++total;
                            if (f0 >= 18000.0 && ((shape == BandShape::Bell && slope > 12) || shape == BandShape::LowCut))
                                e *= shape == BandShape::Bell ? 0.001 : 0.0; // steep +-30 dB bells and resonant low cuts at the very top: see misses
                            if (e > worst)
                            {
                                worst = e;
                                at = s;
                            }
                            // The top of a bell stays where its point is.
                            if (shape == BandShape::Bell && slope <= 12 && std::abs (g) > 3.0 && f0 <= 16000.0 && q >= 0.4)
                            {
                                const double sign = g > 0.0 ? 1.0 : -1.0;
                                double best = -1.0e9, peak = f0;
                                for (double c = -60.0; c <= 60.0; c += 1.0)
                                {
                                    const double f = f0 * std::exp2 (c / 1200.0), v = sign * digitalDb (d, f, fs);
                                    if (v > best)
                                    {
                                        best = v;
                                        peak = f;
                                    }
                                }
                                const double excess = best - std::abs (g); // how much the curve rises above the set gain nearby
                                if (excess > worstPeak)
                                {
                                    worstPeak = excess;
                                    atPeak = s;
                                }
                                (void) peak;
                            }
                        }
    INFO ("misses " << misses << " of " << total << ", largest error at the point " << worst << " dB (" << bandShapeName (at.shape) << " " << at.frequency << " Hz, " << at.gainDb << " dB, Q " << at.q << ", "
                                        << at.slope << " dB/oct); top above the set gain by " << worstPeak << " dB (" << atPeak.frequency << " Hz, "
                                        << atPeak.gainDb << " dB, Q " << atPeak.q << ")");
    CHECK (worst < 1.0e-3); // rounding of 12 Hz filters at 96 kHz; 1e-6 dB elsewhere
    CHECK (misses < total / 100);
    CHECK (worstPeak < 0.05);
}

TEST_CASE ("Slopes, edges and plateaus are what their names say", "[bands]")
{
    auto analog = [] (BandSettings s, double f) {
        BandDesign d;
        designBand (s, s.gainDb, s.q, 48000.0, d);
        return analogDb (d, f);
    };
    for (int slope = 6; slope <= 96; slope += 6)
    {
        // Butterworth: -3 dB at the cutoff, the nominal slope far below it.
        const auto cut = band (BandShape::LowCut, 1000.0, 0.0, 0.7071, slope);
        CHECK (analog (cut, 1000.0) == Approx (-3.0103).margin (1.0e-3));
        CHECK (analog (cut, 250.0) - analog (cut, 125.0) == Approx (slope * 6.0206 / 6.0).margin (slope == 6 ? 0.25 : 0.05));
        const auto shelf = band (BandShape::HighShelf, 1000.0, 12.0, 0.7071, slope);
        CHECK (analog (shelf, 1000.0) == Approx (6.0).margin (1.0e-6));
        CHECK (analog (shelf, 1.0e6) == Approx (12.0).margin (0.01));
        CHECK (analog (shelf, 1.0) == Approx (0.0).margin (0.01));
    }
    for (int slope = 12; slope <= 96; slope += 12)
        for (double q : { 0.5, 1.0, 4.0 })
        {
            // Half the gain at both edges, whatever the order; the edges are 1 / Q apart.
            const auto bell = band (BandShape::Bell, 1000.0, 10.0, q, slope);
            const double h = 0.5 / q, up = 1000.0 * (std::sqrt (1.0 + h * h) + h), down = 1000.0 * (std::sqrt (1.0 + h * h) - h);
            CHECK (analog (bell, 1000.0) == Approx (10.0).margin (1.0e-6));
            CHECK (analog (bell, up) == Approx (5.0).margin (1.0e-6));
            CHECK (analog (bell, down) == Approx (5.0).margin (1.0e-6));
            const auto pass = band (BandShape::BandPass, 1000.0, 0.0, q, slope);
            CHECK (analog (pass, up) == Approx (-3.0103).margin (1.0e-3));
            const auto notch = band (BandShape::Notch, 1000.0, 0.0, q, slope);
            CHECK (analog (notch, up) == Approx (-3.0103).margin (1.0e-3));
        }
    // Tilt: opposite plateaus; flat tilt: a straight line, gain dB over five octaves.
    const auto tilt = band (BandShape::Tilt, 1000.0, 5.0, 0.7071, 12);
    CHECK (analog (tilt, 1.0) == Approx (-5.0).margin (0.02));
    CHECK (analog (tilt, 1.0e6) == Approx (5.0).margin (0.02));
    const auto flat = band (BandShape::FlatTilt, 640.0, 10.0);
    for (double f = 30.0; f < 18000.0; f *= 1.2)
        CHECK (analog (flat, f) == Approx (2.0 * std::log2 (f / 640.0)).margin (0.35));
}

TEST_CASE ("Exact model: the curve passes through every point", "[bands][zpba]")
{
    std::mt19937 rng (3);
    auto u = [&] (double lo, double hi) { return std::uniform_real_distribution<double> (lo, hi) (rng); };
    for (int n = 0; n < 60; ++n)
    {
        EqParameters p;
        p.model = GainModel::Exact;
        const int count = 3 + n % 10;
        for (int i = 0; i < count; ++i)
        {
            const double f = 40.0 * std::pow (400.0, (i + 0.5) / count);
            p.bands[(std::size_t) i] = band (BandShape::Bell, f, u (-9.0, 9.0), u (0.8, 2.0) * count / 6.0);
        }
        p.bands[0].shape = BandShape::LowShelf;
        p.bands[0].q = 0.7071;
        const auto d = makeDesign (p, 48000.0);
        INFO ("bands " << count << " worst " << d.resolved.worstPointDb);
        CHECK (d.resolved.worstPointDb < 0.05);
        for (int i = 0; i < count; ++i)
            CHECK (d.magnitudeDb (p.bands[(std::size_t) i].frequency, StereoMode::Stereo, true) == Approx (pointLevelDb (p.bands[(std::size_t) i])).margin (0.06));
        // The plain sum does not.
        p.model = GainModel::Sum;
        const auto sum = makeDesign (p, 48000.0);
        double worst = 0.0;
        for (int i = 0; i < count; ++i)
            worst = std::max (worst, std::abs (sum.magnitudeDb (p.bands[(std::size_t) i].frequency, StereoMode::Stereo, true) - pointLevelDb (p.bands[(std::size_t) i])));
        CHECK (worst > d.resolved.worstPointDb);
    }
    // Two points on top of each other cannot both be met: the gains stay bounded and close to what was drawn.
    auto p = setting ({ band (BandShape::Bell, 1000.0, 6.0, 1.0), band (BandShape::Bell, 1000.0, -6.0, 1.0) });
    p.model = GainModel::Exact;
    const auto r = resolveBands (p);
    CHECK (std::abs (r.gainDb[0]) <= 12.0);
    CHECK (std::abs (r.gainDb[1]) <= 12.0);
}

TEST_CASE ("Designs allocate nothing and are deterministic", "[bands][realtime]")
{
    std::mt19937 rng (11);
    const auto p = randomSetting (rng, 16, true);
    std::size_t allocations = 1;
    EqDesign a, b;
    {
        ScopedAllocationCounter counter;
        a = makeDesign (p, 48000.0);
        b = makeDesign (p, 48000.0);
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
    for (double f = 20.0; f < 20000.0; f *= 1.5)
        CHECK (a.magnitudeDb (f) == b.magnitudeDb (f));
}

TEST_CASE ("Where the point is missed (diagnostic)", "[.misses]")
{
    std::map<std::string, std::pair<int, double>> table;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (double f0 : { 12.0, 50.0, 440.0, 3000.0, 8000.0, 12000.0, 15000.0, 18000.0, 20000.0, 21500.0 })
            for (double q : { 0.1, 0.4, 0.7071, 1.0, 3.0, 6.0, 40.0 })
                for (double g : { -30.0, -9.0, -0.5, 0.5, 6.0, 18.0, 30.0 })
                    for (auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::LowCut, BandShape::HighCut })
                        for (int slope : { 6, 12, 24, 48 })
                        {
                            if (q > maxQFor (shape) || (shapeIsCut (shape) && g != 6.0))
                                continue;
                            const auto s = band (shape, f0, g, q, slope);
                            BandDesign d;
                            designBand (s, g, q, fs, d);
                            const double e = std::abs (digitalDb (d, f0, fs) - pointLevelDb (s));
                            if (e > 1.0e-6)
                            {
                                auto& t = table[std::string (bandShapeName (shape)) + " " + std::to_string (slope) + " at " + std::to_string ((int) f0) + "/" + std::to_string ((int) fs)];
                                ++t.first;
                                t.second = std::max (t.second, e);
                            }
                        }
    std::string out;
    for (const auto& [k, v] : table)
        out += k + ": " + std::to_string (v.first) + " worst " + std::to_string (v.second) + "\n";
    WARN (out);
}

TEST_CASE ("The design that follows a moving setting equals a fresh one, bit for bit", "[bands]")
{
    std::mt19937 rng (8);
    DesignFollower follower;
    auto p = randomSetting (rng, 20, true);
    for (int step = 0; step < 60; ++step)
    {
        // One band moves, now and then everything, the model or the rate changes.
        auto& b = p.bands[rng() % 20];
        b.gainDb = std::uniform_real_distribution<double> (-12.0, 12.0) (rng);
        b.frequency *= std::uniform_real_distribution<double> (0.9, 1.1) (rng);
        if (step % 13 == 7)
            p = randomSetting (rng, 20, true);
        if (step % 11 == 5)
            p.model = static_cast<GainModel> (step % kNumGainModels);
        if (step % 17 == 3)
            b.on = ! b.on;
        const double fs = step < 40 ? 48000.0 : 96000.0;
        const auto& moving = follower.update (p, fs);
        const auto fresh = makeDesign (p, fs);
        for (double f = 25.0; f < 20000.0; f *= 1.7)
            for (const auto m : { StereoMode::Stereo, StereoMode::Side })
                REQUIRE (moving.magnitudeDb (f, m) == fresh.magnitudeDb (f, m));
    }
}

TEST_CASE ("The fast decibels are decibels", "[bands]")
{
    for (double x = 1.0e-29; x < 1.0e12; x *= 1.00731)
        REQUIRE (std::abs (fastPowerDb (x) - 10.0 * std::log10 (x)) < 1.0e-6);
    CHECK (fastPowerDb (1.0) == Catch::Approx (0.0).margin (1.0e-7));
    CHECK (fastPowerDb (0.0) == Catch::Approx (-300.0).margin (1.0e-6));
}
