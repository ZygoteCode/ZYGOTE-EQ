#include "DSP/EqProcessor.h"
#include "DSP/Filters/BiquadDesign.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
constexpr double fs = 48000.0;

BandSettings dynamicBell (double hz, double range, BandDetection detection, double threshold = -30.0, double q = 2.0)
{
    auto b = band (BandShape::Bell, hz, 0.0, q);
    b.rangeDb = range;
    b.detection = detection;
    b.thresholdDb = threshold;
    b.attackMs = 5.0;
    b.releaseMs = 60.0;
    b.classic = true; // the engine of 0.7.0: what its sessions hear
    return b;
}

/** Runs a sine through a setting and returns the level change at the end, dB. */
double changeOnSine (const EqParameters& p, double hz, double amplitude, double seconds = 1.0)
{
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 512, 2);
    const int n = (int) (seconds * fs);
    auto l = sine (n, hz, fs, amplitude), r = l;
    const double before = rmsDb (l, n - 9600, n);
    processAll (eq, l, r, 480);
    return rmsDb (l, n - 9600, n) - before;
}
} // namespace

TEST_CASE ("Dynamic band, fixed threshold: follows its gain law on a steady tone", "[dynamics]")
{
    // Range -12 dB, threshold -30 dBFS, knee 6 dB: a full-scale sine reads 0 dB.
    for (double level : { -40.0, -31.0, -28.5, -27.0, -25.5, -20.0, -6.0 })
    {
        const auto p = setting ({ dynamicBell (1000.0, -12.0, BandDetection::Fixed, -30.0) });
        const double expected = -12.0 * std::clamp ((level + 30.0) / 6.0, 0.0, 1.0);
        INFO ("level " << level);
        CHECK (changeOnSine (p, 1000.0, std::pow (10.0, level / 20.0)) == Approx (expected).margin (0.15));
    }
    // Upwards too.
    CHECK (changeOnSine (setting ({ dynamicBell (1000.0, 8.0, BandDetection::Fixed, -30.0) }), 1000.0, 0.5) == Approx (8.0).margin (0.1));
}

TEST_CASE ("Dynamic bands add to their static gain, and neighbours add up in dB", "[dynamics]")
{
    auto lone = dynamicBell (1000.0, -6.0, BandDetection::Fixed, -60.0, 1.0);
    lone.gainDb = 4.0;
    CHECK (changeOnSine (setting ({ lone }), 1000.0, 0.3) == Approx (-2.0).margin (0.1));

    // Three neighbours a third of an octave apart, all fully down: the sum of three bells, never a polarity flip.
    const double q = 4.3;
    const auto a = dynamicBell (794.3, -12.0, BandDetection::Fixed, -80.0, q), b = dynamicBell (1000.0, -12.0, BandDetection::Fixed, -80.0, q),
               c = dynamicBell (1258.9, -12.0, BandDetection::Fixed, -80.0, q);
    double expected = 0.0;
    for (double f : { 794.3, 1000.0, 1258.9 })
    {
        BandDesign d;
        designBand (band (BandShape::Bell, f, -12.0, q), -12.0, q, fs, d);
        expected += 10.0 * std::log10 (d.digitalPower (BiquadCoefficients::sinHalfSquared (kTwoPi * 1000.0 / fs)));
    }
    CHECK (changeOnSine (setting ({ a, b, c }), 1000.0, 0.3) == Approx (expected).margin (0.3));
}

TEST_CASE ("Auto detection acts on a surge of the band and rests on a steady signal", "[dynamics]")
{
    EqProcessor eq;
    eq.setParameters (setting ({ dynamicBell (2000.0, -10.0, BandDetection::Auto, 0.0, 1.5) }));
    eq.prepare (fs, 512, 2);
    const int n = (int) (8.0 * fs), burst = (int) (6.0 * fs), end = burst + (int) (0.25 * fs);
    auto l = noise (n, 5, 0.05f);
    for (int i = burst; i < end; ++i)
        l[(std::size_t) i] += (float) (0.2 * std::sin (kTwoPi * 2000.0 * i / fs));
    auto r = l;
    double restSum = 0.0, restPeak = 0.0, surge = 0.0;
    int count = 0;
    for (int s = 0; s < n; s += 480)
    {
        processStereo (eq, l, r, s, 480);
        const double g = eq.getBlockTelemetry().bandGainDb[0];
        if (s > (int) (2.0 * fs) && s < burst)
        {
            restSum += g;
            restPeak = std::min (restPeak, g);
            ++count;
        }
        if (s > burst && s < end)
            surge = std::min (surge, g);
    }
    CHECK (restSum / count > -0.6);
    CHECK (surge < -9.0);
    CHECK (eq.getBlockTelemetry().bandGainDb[0] > -1.0); // back to rest
}

TEST_CASE ("Relative detection cuts a resonance, not plain pink noise, whatever the level", "[dynamics]")
{
    for (float gain : { 0.02f, 0.5f })
        for (bool resonant : { false, true })
        {
            EqProcessor eq;
            eq.setParameters (setting ({ dynamicBell (1500.0, -9.0, BandDetection::Relative, 5.0, 4.0) }));
            eq.prepare (fs, 512, 2);
            const int n = (int) (6.0 * fs);
            auto white = noise (n, 9, 1.0f);
            std::vector<float> l ((std::size_t) n);
            Biquad peak;
            peak.setCoefficients (design::peakingMatched (1500.0, 6.0, resonant ? 14.0 : 0.0, fs));
            double b0 = 0.0, b1 = 0.0, b2 = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double w = white[(std::size_t) i];
                b0 = 0.99765 * b0 + w * 0.0990460;
                b1 = 0.96300 * b1 + w * 0.2965164;
                b2 = 0.57000 * b2 + w * 1.0526913;
                l[(std::size_t) i] = (float) (gain * 0.2 * peak.process (b0 + b1 + b2 + w * 0.1848));
            }
            auto r = l;
            double sum = 0.0;
            int count = 0;
            for (int s = 0; s < n; s += 480)
            {
                processStereo (eq, l, r, s, 480);
                if (s > n / 3)
                {
                    sum += eq.getBlockTelemetry().bandGainDb[0];
                    ++count;
                }
            }
            INFO ("gain " << gain << " resonant " << resonant << " mean " << sum / count);
            if (resonant)
                CHECK (sum / count < -5.0);
            else
                CHECK (sum / count > -1.0);
        }
}

TEST_CASE ("Dynamic shelves, placements and the sidechain", "[dynamics]")
{
    // A high shelf that closes when the highs are loud.
    auto shelf = band (BandShape::HighShelf, 4000.0, 0.0, 0.7071);
    shelf.classic = true;
    shelf.rangeDb = -8.0;
    shelf.detection = BandDetection::Fixed;
    shelf.thresholdDb = -40.0;
    CHECK (changeOnSine (setting ({ shelf }), 12000.0, 0.25) == Approx (-8.0).margin (0.3));
    CHECK (changeOnSine (setting ({ shelf }), 300.0, 0.25) == Approx (0.0).margin (0.05)); // the lows do not trigger it

    // A band on the side: in-phase material passes untouched, out-of-phase material is cut.
    auto side = dynamicBell (1000.0, -12.0, BandDetection::Fixed, -60.0);
    side.placement = StereoMode::Side;
    for (bool opposite : { false, true })
    {
        EqProcessor eq;
        eq.setParameters (setting ({ side }));
        eq.prepare (fs, 512, 2);
        auto l = sine (48000, 1000.0, fs, 0.3), r = l;
        if (opposite)
            for (auto& v : r)
                v = -v;
        const double before = rmsDb (l, 38400, 48000);
        processAll (eq, l, r, 480);
        CHECK (rmsDb (l, 38400, 48000) - before == Approx (opposite ? -12.0 : 0.0).margin (0.1));
    }

    // Sidechain detection: only the key moves the band.
    auto ducked = dynamicBell (1000.0, -12.0, BandDetection::Fixed, -40.0);
    ducked.sidechain = true;
    for (bool key : { false, true })
    {
        EqProcessor eq;
        eq.setParameters (setting ({ ducked }));
        eq.prepare (fs, 512, 2);
        auto l = sine (48000, 1000.0, fs, 0.3), r = l;
        const auto sc = sine (48000, 1000.0, fs, key ? 0.5 : 0.0);
        const double before = rmsDb (l, 38400, 48000);
        for (int s = 0; s < 48000; s += 480)
        {
            const float* k[2] = { sc.data() + s, sc.data() + s };
            processStereo (eq, l, r, s, 480, k);
        }
        CHECK (rmsDb (l, 38400, 48000) - before == Approx (key ? -12.0 : 0.0).margin (0.1));
    }
}

TEST_CASE ("A resting dynamic band is an exact pass-through; silence never triggers", "[dynamics]")
{
    EqProcessor eq;
    eq.setParameters (setting ({ dynamicBell (1000.0, -12.0, BandDetection::Fixed, 0.0), dynamicBell (3000.0, 9.0, BandDetection::Auto) }));
    eq.prepare (fs, 512, 2);
    std::vector<float> l (24000, 0.0f), r (24000, 0.0f);
    processAll (eq, l, r, 480);
    CHECK (*std::max_element (l.begin(), l.end()) == 0.0f);
    CHECK (eq.getBlockTelemetry().bandGainDb[0] == 0.0f);

    EqProcessor quiet;
    quiet.setParameters (setting ({ dynamicBell (1000.0, -12.0, BandDetection::Fixed, 0.0) }));
    quiet.prepare (fs, 512, 2);
    auto a = noise (48000, 3, 0.01f), b = noise (48000, 4, 0.01f);
    const auto a0 = a;
    processAll (quiet, a, b, 480);
    CHECK (a == a0);
}

TEST_CASE ("Dynamic bands move without clicks, also when their shape changes while they act", "[dynamics]")
{
    EqProcessor eq;
    auto p = setting ({ dynamicBell (400.0, -18.0, BandDetection::Fixed, -40.0, 1.0) });
    p.bands[0].attackMs = 20.0;
    p.bands[0].releaseMs = 80.0;
    eq.setParameters (p);
    eq.prepare (fs, 512, 2);
    const int n = 96000;
    auto l = sine (n, 200.0, fs, 0.5), r = l;
    const double natural = largestJump (l, 0, n);
    for (int s = 0; s < n; s += 480)
    {
        if (s == 24000)
            p.bands[0].shape = BandShape::LowShelf;
        if (s == 48000)
            p.bands[0].placement = StereoMode::Mid;
        if (s == 72000)
            p.bands[0].rangeDb = 0.0;
        eq.setParameters (p);
        processStereo (eq, l, r, s, 480);
    }
    CHECK (largestJump (l, 480, n) < 6.0 * natural); // the tone itself, and 18 dB of gain moving in milliseconds
}

TEST_CASE ("The curve scale scales the dynamic range too", "[dynamics]")
{
    auto p = setting ({ dynamicBell (1000.0, -12.0, BandDetection::Fixed, -60.0) });
    p.bands[0].gainDb = 6.0;
    p.scale = 0.5;
    CHECK (changeOnSine (p, 1000.0, 0.3) == Approx (-3.0).margin (0.1));
    p.scale = 0.0;
    CHECK (changeOnSine (p, 1000.0, 0.3) == Approx (0.0).margin (0.01));
}
