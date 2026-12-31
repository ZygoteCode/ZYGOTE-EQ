// The dynamic bands made since 0.8.0: detector, expected level, gain law, times, look-ahead, spectral bands.

#include "DSP/EqProcessor.h"
#include "DSP/Filters/BiquadDesign.h"
#include "Support/AllocationCounter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
constexpr double kRate = 48000.0;

BandSettings moving (double hz, double range, BandDetection detection, double threshold = -30.0, double q = 1.5, BandShape shape = BandShape::Bell)
{
    auto b = band (shape, hz, 0.0, q);
    b.rangeDb = range;
    b.detection = detection;
    b.thresholdDb = threshold;
    return b;
}

/** Runs a signal through a setting and hands every 480 samples to `see` (time in seconds, telemetry). */
template <typename See>
void run (const EqParameters& p, std::vector<float>& l, std::vector<float>& r, See&& see, double fs = kRate, const std::vector<float>* key = nullptr, int block = 480)
{
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, block, 2);
    for (int s = 0; s + block <= (int) l.size(); s += block)
    {
        const float* sc[2] = { key != nullptr ? key->data() + s : nullptr, key != nullptr ? key->data() + s : nullptr };
        processStereo (eq, l, r, s, block, key != nullptr ? sc : nullptr);
        see ((double) s / fs, eq.getBlockTelemetry());
    }
}

double toneDb (const std::vector<float>& x, double hz, double fs, int from, int to)
{
    std::complex<double> sum (0.0, 0.0);
    double norm = 0.0;
    for (int i = from; i < to; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * (i - from) / (double) (to - from)); // Hann
        sum += w * (double) x[(std::size_t) i] * std::polar (1.0, -kTwoPi * hz * i / fs);
        norm += w;
    }
    return 20.0 * std::log10 (std::max (2.0 * std::abs (sum) / norm, 1.0e-12));
}
} // namespace

TEST_CASE ("The analytic signal: a tone has a constant level at every instant", "[analytic]")
{
    for (const double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (const double hz : { 20.0, 31.0, 100.0, 440.0, 3000.0, 11000.0, 19000.0 })
        {
            PhaseSplitter s;
            s.prepare (fs);
            const int n = (int) (0.6 * fs), from = (int) (0.4 * fs);
            double lo = 1.0e9, hi = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double x = 0.5 * std::sin (kTwoPi * hz * i / fs);
                double f[2];
                s.process (&x, f, 2, 1);
                if (i > from)
                {
                    const double p = f[0] * f[0] + f[1] * f[1];
                    lo = std::min (lo, p);
                    hi = std::max (hi, p);
                }
            }
            INFO (hz << " Hz at " << fs);
            CHECK (10.0 * std::log10 (hi / lo) < 0.08);
            CHECK (10.0 * std::log10 (0.5 * (hi + lo) / 0.25) == Approx (0.0).margin (0.05));
        }
}

TEST_CASE ("The gain law: soft knee, slope, range; more range never does less", "[dynamicbands]")
{
    using namespace dynamics;
    CHECK (change (0.0, 6.0, 0.75) == 0.0);
    CHECK (change (-5.0, 6.0, 0.75) == 0.0);
    CHECK (change (100.0, 6.0, 0.75) == 6.0);
    CHECK (change (6.0, 12.0, 0.75) == Approx (0.75 * 3.0)); // half the knee is lost
    for (const double slope : { 0.2, 0.5, 0.75, 1.0, 3.0 })
        for (const double range : { 0.5, 3.0, 8.0, 20.0 })
        {
            const double full = fullAt (range, slope);
            CHECK (change (full, range, slope) == Approx (range).epsilon (1.0e-9));
            CHECK (change (full - 0.2, range, slope) < range);
            CHECK (slopeFor (range, full) == Approx (slope).epsilon (1.0e-9));
            double before = 0.0;
            for (double x = 0.0; x < 60.0; x += 0.05)
            {
                const double g = change (x, range, slope);
                CHECK (g >= before - 1.0e-12);
                CHECK (g - before <= slope * 0.05 + 1.0e-9); // never steeper than its ratio
                CHECK (change (x, 1.3 * range, slope) >= g - 1.0e-9);
                before = g;
            }
        }
}

TEST_CASE ("Fixed threshold: the change follows the law on a steady tone, at every frequency", "[dynamicbands]")
{
    for (const double hz : { 60.0, 400.0, 3000.0, 12000.0 })
        for (const double level : { -40.0, -28.0, -24.0, -18.0, -10.0, -4.0 })
        {
            auto l = sine (72000, hz, kRate, std::pow (10.0, level / 20.0)), r = l;
            const double before = toneDb (l, hz, kRate, 48000, 72000);
            double gain = 0.0, read = 0.0;
            run (setting ({ moving (hz, -9.0, BandDetection::Fixed, -30.0) }), l, r, [&] (double, const EqBlockTelemetry& t) {
                gain = t.bandGainDb[0];
                read = t.bandLevelDb[0];
            });
            INFO (hz << " Hz at " << level << " dB, reads " << read << " dB, gain " << gain);
            CHECK (read == Approx (level).margin (0.1));
            CHECK (gain == Approx (-dynamics::change (level + 30.0, 9.0, 0.75)).margin (0.08));
            CHECK (toneDb (l, hz, kRate, 48000, 72000) - before == Approx (gain).margin (0.02)); // what it says is what it does
        }
}

TEST_CASE ("A steady tone inside the knee stays clean although the detector is fast", "[dynamicbands][thd]")
{
    for (const auto& [hz, amplitude] : { std::pair { 30.0, 0.4 }, { 50.0, 0.3 }, { 100.0, 0.18 }, { 300.0, 0.4 }, { 1000.0, 0.4 }, { 8000.0, 0.22 }, { 14000.0, 0.22 } })
    {
        auto b = moving (hz, -12.0, BandDetection::Fixed, -20.0, 1.0);
        auto l = sine (144000, hz, kRate, amplitude), r = l;
        double gain = 0.0;
        run (setting ({ b }), l, r, [&] (double, const EqBlockTelemetry& t) { gain = t.bandGainDb[0]; });
        REQUIRE (gain < -0.5);
        // What is left without the tone itself, over whole periods of the last second.
        const int n = 48000, from = 96000;
        double c = 0.0, s = 0.0, dc = 0.0, total = 0.0;
        for (int i = from; i < from + n; ++i)
        {
            const double w = kTwoPi * hz * i / kRate, x = l[(std::size_t) i];
            c += x * std::cos (w);
            s += x * std::sin (w);
            dc += x;
        }
        c *= 2.0 / n;
        s *= 2.0 / n;
        dc /= n;
        double rest = 0.0;
        for (int i = from; i < from + n; ++i)
        {
            const double w = kTwoPi * hz * i / kRate, e = l[(std::size_t) i] - c * std::cos (w) - s * std::sin (w) - dc;
            rest += e * e;
            total += l[(std::size_t) i] * l[(std::size_t) i];
        }
        const double thd = 10.0 * std::log10 (rest / total);
        INFO (hz << " Hz: gain " << gain << " dB, THD+N " << thd << " dB");
        CHECK (thd < -110.0);
    }
}

TEST_CASE ("The detector hears its own band, not the loud lows next to it", "[dynamicbands]")
{
    // A tone at 500 Hz 40 dB above the threshold of a band at 6.5 kHz.
    auto l = sine (48000, 500.0, kRate, 0.9), r = l;
    double least = 0.0;
    run (setting ({ moving (6500.0, -10.0, BandDetection::Fixed, -40.0, 2.0) }), l, r, [&] (double t, const EqBlockTelemetry& m) {
        if (t > 0.2)
            least = std::min (least, (double) m.bandGainDb[0]);
    });
    CHECK (least == 0.0);
}

TEST_CASE ("Dynamic bands add to their static gain, and neighbours add up in dB, with the new engine", "[dynamicbands]")
{
    auto lone = moving (1000.0, -6.0, BandDetection::Fixed, -60.0, 1.0);
    lone.gainDb = 4.0;
    auto l = sine (48000, 1000.0, kRate, 0.3), r = l;
    const double before = toneDb (l, 1000.0, kRate, 24000, 48000);
    run (setting ({ lone }), l, r, [] (double, const EqBlockTelemetry&) {});
    CHECK (toneDb (l, 1000.0, kRate, 24000, 48000) - before == Approx (-2.0).margin (0.02));

    const double q = 4.3;
    std::vector<BandSettings> three;
    double expected = 0.0;
    for (const double f : { 794.3, 1000.0, 1258.9 })
    {
        three.push_back (moving (f, -12.0, BandDetection::Fixed, -80.0, q));
        BandDesign d;
        designBand (band (BandShape::Bell, f, -12.0, q), -12.0, q, kRate, d);
        expected += 10.0 * std::log10 (d.digitalPower (BiquadCoefficients::sinHalfSquared (kTwoPi * 1000.0 / kRate)));
    }
    auto a = sine (48000, 1000.0, kRate, 0.3), b = a;
    run (setting ({ three[0], three[1], three[2] }), a, b, [] (double, const EqBlockTelemetry&) {});
    CHECK (toneDb (a, 1000.0, kRate, 24000, 48000) - before == Approx (expected).margin (0.1));
}

TEST_CASE ("Automatic threshold: rests on a steady sound, ignores a louder passage, acts when the band alone rises", "[dynamicbands]")
{
    // Pink-like noise; at 6 s everything rises by 9 dB for good; at 12 s only the region of the band rises, for 0.3 s.
    const int n = (int) (15.0 * kRate);
    auto l = noise (n, 11, 0.12f);
    double p0 = 0.0, p1 = 0.0;
    Biquad peak;
    peak.setCoefficients (design::bandPass (3000.0, 2.0, kRate));
    auto extra = noise (n, 12, 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const double x = l[(std::size_t) i];
        p0 = 0.985 * p0 + 0.10 * x; // falls towards the highs
        p1 = 0.80 * p1 + 0.20 * x;
        double y = p0 + 0.5 * p1 + 0.15 * x;
        const double e = peak.process (extra[(std::size_t) i]);
        if (i > (int) (12.0 * kRate) && i < (int) (12.3 * kRate))
            y += 0.45 * e;
        if (i > (int) (6.0 * kRate))
            y *= 2.82;
        l[(std::size_t) i] = (float) y;
    }
    for (const bool classic : { false, true })
    {
        auto a = l, b = l;
        double rest = 0.0, louder = 0.0, surge = 0.0;
        int restCount = 0, louderCount = 0;
        auto s = moving (3000.0, -10.0, BandDetection::Auto, 0.0, 1.5);
        s.classic = classic;
        run (setting ({ s }), a, b, [&] (double t, const EqBlockTelemetry& m) {
            const double g = std::abs (m.bandGainDb[0]);
            if (t > 3.0 && t < 6.0)
            {
                rest += g;
                ++restCount;
            }
            if (t > 6.02 && t < 7.0)
            {
                louder += g;
                ++louderCount;
            }
            if (t > 12.05 && t < 12.3)
                surge = std::max (surge, g);
        });
        rest /= restCount;
        louder /= louderCount;
        INFO ((classic ? "0.7.0" : "new") << ": at rest " << rest << " dB, everything louder " << louder << " dB, the band alone " << surge << " dB");
        CHECK (rest < 0.6);
        CHECK (surge > 6.0);
        if (! classic)
            CHECK (louder < 3.5); // the old engine takes a louder passage for a surge of the band
        else
            CHECK (louder > 4.0);
    }
}

TEST_CASE ("Relative threshold: cuts a resonance, not plain pink noise, whatever the level", "[dynamicbands]")
{
    for (const float gain : { 0.02f, 0.5f })
        for (const bool resonant : { false, true })
        {
            const int n = (int) (6.0 * kRate);
            auto white = noise (n, 9, 1.0f);
            std::vector<float> l ((std::size_t) n);
            Biquad peak;
            peak.setCoefficients (design::peakingMatched (1500.0, 6.0, resonant ? 14.0 : 0.0, kRate));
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
            run (setting ({ moving (1500.0, -9.0, BandDetection::Relative, 4.0, 4.0) }), l, r, [&] (double t, const EqBlockTelemetry& m) {
                if (t > 2.0)
                {
                    sum += m.bandGainDb[0];
                    ++count;
                }
            });
            INFO ("gain " << gain << " resonant " << resonant << " mean " << sum / count);
            if (resonant)
                CHECK (sum / count < -3.0);
            else
                CHECK (sum / count > -0.5);
        }
}

TEST_CASE ("Another region can move a band, and so can the sidechain; sides stay apart", "[dynamicbands]")
{
    // Lows cut while something sounds between 4 and 8 kHz.
    auto b = moving (200.0, -8.0, BandDetection::Fixed, -40.0);
    b.freeDetection = true;
    b.detectLowHz = 4000.0;
    b.detectHighHz = 8000.0;
    for (const bool trigger : { false, true })
    {
        auto l = sine (48000, 200.0, kRate, 0.3);
        const double before = toneDb (l, 200.0, kRate, 24000, 48000);
        if (trigger)
            for (std::size_t i = 0; i < l.size(); ++i)
                l[i] += (float) (0.2 * std::sin (kTwoPi * 5500.0 * (double) i / kRate));
        auto r = l;
        run (setting ({ b }), l, r, [] (double, const EqBlockTelemetry&) {});
        CHECK (toneDb (l, 200.0, kRate, 24000, 48000) - before == Approx (trigger ? -8.0 : 0.0).margin (0.02));
    }
    auto ducked = moving (1000.0, -6.0, BandDetection::Fixed, -40.0);
    ducked.sidechain = true;
    for (const bool key : { false, true })
    {
        auto l = sine (48000, 1000.0, kRate, 0.3), r = l;
        const auto sc = sine (48000, 1000.0, kRate, key ? 0.5 : 0.0);
        const double before = toneDb (l, 1000.0, kRate, 24000, 48000);
        run (setting ({ ducked }), l, r, [] (double, const EqBlockTelemetry&) {}, kRate, &sc);
        CHECK (toneDb (l, 1000.0, kRate, 24000, 48000) - before == Approx (key ? -6.0 : 0.0).margin (0.02));
    }
    auto side = moving (1000.0, -12.0, BandDetection::Fixed, -60.0);
    side.placement = StereoMode::Side;
    for (const bool opposite : { false, true })
    {
        auto l = sine (48000, 1000.0, kRate, 0.3), r = l;
        if (opposite)
            for (auto& v : r)
                v = -v;
        const double before = toneDb (l, 1000.0, kRate, 24000, 48000);
        run (setting ({ side }), l, r, [] (double, const EqBlockTelemetry&) {});
        CHECK (toneDb (l, 1000.0, kRate, 24000, 48000) - before == Approx (opposite ? -12.0 : 0.0).margin (0.02));
    }
}

TEST_CASE ("At rest the new dynamic bands pass every bit; silence never moves them", "[dynamicbands]")
{
    auto a = noise (48000, 3, 0.01f), b = noise (48000, 4, 0.01f);
    const auto a0 = a, b0 = b;
    auto fine = moving (3000.0, -12.0, BandDetection::Fixed, 0.0, 0.5);
    fine.spectral = BandSpectral::Medium;
    run (setting ({ moving (1000.0, -12.0, BandDetection::Fixed, 0.0), fine }), a, b, [] (double, const EqBlockTelemetry&) {});
    CHECK (a == a0);
    CHECK (b == b0);
    std::vector<float> l (48000, 0.0f), r = l;
    auto relative = moving (500.0, 9.0, BandDetection::Relative, -10.0), automatic = moving (3000.0, 9.0, BandDetection::Auto);
    fine.detection = BandDetection::Auto;
    fine.rangeDb = 12.0;
    run (setting ({ relative, automatic, fine }), l, r, [] (double, const EqBlockTelemetry& t) {
        CHECK (t.bandActionDb[0] == 0.0f);
        CHECK (t.bandActionDb[1] == 0.0f);
        CHECK (t.bandActionDb[2] == 0.0f);
    });
    CHECK (*std::max_element (l.begin(), l.end()) == 0.0f);
}

TEST_CASE ("Automatic times: quick after a hit, slow after something that lasted", "[dynamicbands]")
{
    auto recovery = [] (double seconds) {
        const int n = (int) (4.0 * kRate), end = (int) ((1.0 + seconds) * kRate);
        auto l = sine (n, 1000.0, kRate, 0.5);
        for (int i = 0; i < n; ++i)
            if (i < (int) kRate || i >= end)
                l[(std::size_t) i] *= 0.001f;
        auto r = l;
        double back = 0.0, deepest = 0.0;
        run (setting ({ moving (1000.0, -10.0, BandDetection::Fixed, -40.0) }), l, r,
             [&] (double t, const EqBlockTelemetry& m) {
                 deepest = std::min (deepest, (double) m.bandGainDb[0]);
                 if (t > 1.0 + seconds && back == 0.0 && m.bandGainDb[0] > -2.5f)
                     back = t - 1.0 - seconds;
             },
             kRate, nullptr, 48);
        CHECK (deepest < -9.0);
        return back;
    };
    const double hit = recovery (0.030), lasting = recovery (1.5);
    INFO ("back within 2.5 dB after " << hit << " s and " << lasting << " s");
    CHECK (hit < 0.080);
    CHECK (lasting > 2.0 * hit);
}

TEST_CASE ("While a FIR delays the sound, the new bands see an event coming", "[dynamicbands][lookahead]")
{
    // A tone starts at one second; how much of its first 5 ms gets through above the settled level.
    auto overshoot = [] (PhaseMode phase) {
        auto l = sine (96000, 3000.0, kRate, 0.5);
        std::fill (l.begin(), l.begin() + 48000, 0.0f);
        auto r = l;
        auto p = setting ({ moving (3000.0, -12.0, BandDetection::Fixed, -40.0) });
        p.phase = phase;
        p.linearQuality = LinearQuality::Low;
        run (p, l, r, [] (double, const EqBlockTelemetry&) {});
        const int delay = phase == PhaseMode::Minimum ? 0 : LinearPhaseEngine::latencyFor (kRate, LinearQuality::Low, phase == PhaseMode::Natural);
        return rmsDb (l, 48000 + delay, 48000 + delay + 240) - rmsDb (l, 72000, 96000);
    };
    const double now = overshoot (PhaseMode::Minimum), ahead = overshoot (PhaseMode::Linear);
    INFO ("first 5 ms above the settled level: zero latency " << now << " dB, linear phase " << ahead << " dB");
    CHECK (now > 1.0);
    CHECK (ahead < 1.0);
}

TEST_CASE ("The new dynamic bands: same bits whatever the block size, no allocation, no clicks", "[dynamicbands][realtime]")
{
    std::mt19937 rng (4);
    auto p = setting ({ moving (150.0, -9.0, BandDetection::Auto, 0.0, 1.0), moving (900.0, 6.0, BandDetection::Relative, 2.0, 3.0), moving (6500.0, -8.0, BandDetection::Fixed, -35.0, 1.5),
                        moving (3000.0, -10.0, BandDetection::Auto, 0.0, 0.4) });
    p.bands[3].spectral = BandSpectral::Medium;
    p.bands[1].placement = StereoMode::Side;
    p.bands[2].autoTime = false;
    const int n = 96000;
    auto source = noise (n, 21, 0.4f), other = noise (n, 22, 0.4f);
    std::vector<float> first;
    for (int trial = 0; trial < 3; ++trial)
    {
        auto l = source, r = other;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (kRate, 2048, 2);
        std::size_t allocations = 0;
        for (int s = 0; s < n;)
        {
            const int block = std::min (n - s, trial == 0 ? 512 : std::uniform_int_distribution<int> (1, 900) (rng));
            ScopedAllocationCounter counter;
            processStereo (eq, l, r, s, block);
            allocations += counter.allocations();
            s += block;
        }
        CHECK (allocations == 0);
        if (trial == 0)
            first = l;
        else
            CHECK (first == l);
    }
    // Everything about a band changes while it acts.
    auto l = sine (n, 220.0, kRate, 0.5), r = l;
    const double natural = largestJump (l, 0, n);
    EqProcessor eq;
    auto q = setting ({ moving (400.0, -12.0, BandDetection::Fixed, -40.0, 1.0) });
    eq.setParameters (q);
    eq.prepare (kRate, 480, 2);
    for (int s = 0; s < n; s += 480)
    {
        auto& b = q.bands[0];
        if (s == 14400)
            b.spectral = BandSpectral::Wide;
        if (s == 28800)
            b.spectral = BandSpectral::Off;
        if (s == 43200)
            b.shape = BandShape::LowShelf;
        if (s == 57600)
            b.detection = BandDetection::Auto;
        if (s == 67200)
            b.freeDetection = true;
        if (s == 76800)
            b.placement = StereoMode::Mid;
        if (s == 86400)
            b.rangeDb = 0.0;
        eq.setParameters (q);
        processStereo (eq, l, r, s, 480);
    }
    CHECK (largestJump (l, 480, n) < 3.0 * natural);
}

TEST_CASE ("Spectral bands: only what stands out moves, and the response is exactly the one the graph draws", "[dynamicbands][spectral][one-to-one]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    // Tones a third of an octave apart; the one at 2.5 kHz stands 16 dB above its neighbours.
    std::vector<double> tones;
    for (double f = 1000.0; f < 8000.0; f *= std::exp2 (1.0 / 3.0))
        tones.push_back (f);
    const int n = (int) (3.0 * fs), from = (int) (2.0 * fs);
    std::vector<float> l ((std::size_t) n, 0.0f);
    for (std::size_t k = 0; k < tones.size(); ++k)
        for (int i = 0; i < n; ++i)
            l[(std::size_t) i] += (float) ((k == 4 ? 0.2 : 0.03) * std::sin (kTwoPi * tones[k] * i / fs + 1.7 * (double) k));
    const auto x = l;
    auto r = l;
    auto b = moving (2500.0, -9.0, BandDetection::Relative, 6.0, 0.4);
    b.spectral = GENERATE (BandSpectral::Narrow, BandSpectral::Medium);
    EqBlockTelemetry last;
    run (setting ({ b }), l, r, [&] (double, const EqBlockTelemetry& t) { last = t; }, fs);
    REQUIRE (last.spectralActing[0]);
    const auto grid = SpectralGrid::forRate (fs);
    for (std::size_t k = 0; k < tones.size(); ++k)
    {
        const double heard = toneDb (l, tones[k], fs, from, n) - toneDb (x, tones[k], fs, from, n);
        double drawn = 0.0;
        for (int c = 0; c < grid->count; ++c)
            if (const float g = last.spectralGainDb[0][(std::size_t) c]; g != 0.0f)
                drawn += 10.0 * std::log10 (grid->power (c, g, kTwoPi * tones[k] / fs));
        INFO (tones[k] << " Hz at " << fs << ": heard " << heard << " dB, drawn " << drawn << " dB");
        CHECK (heard == Approx (drawn).margin (0.03));
        if (k == 4)
            CHECK (heard < -6.0);
        else
            CHECK (heard > -1.25);
    }
}

TEST_CASE ("Spectral bands: a whole region over the threshold moves by the range, flat and never more", "[dynamicbands][spectral]")
{
    const auto spectral = GENERATE (BandSpectral::Narrow, BandSpectral::Medium, BandSpectral::Wide);
    const double range = GENERATE (-8.0, 5.0, -28.0);
    auto l = noise (96000, 31, 0.8f), r = l;
    auto b = moving (2000.0, range, BandDetection::Fixed, -90.0, 0.25);
    b.spectral = spectral;
    EqBlockTelemetry last;
    run (setting ({ b }), l, r, [&] (double, const EqBlockTelemetry& t) { last = t; });
    const auto grid = SpectralGrid::forRate (kRate);
    BandDesign d;
    designBand (band (BandShape::Bell, 2000.0, 6.0, 0.25), 6.0, 0.25, kRate, d); // the share of the range at each frequency
    for (double f = 700.0; f < 6000.0; f *= 1.03)
    {
        double drawn = 0.0;
        for (int c = 0; c < grid->count; ++c)
            if (const float g = last.spectralGainDb[0][(std::size_t) c]; g != 0.0f)
                drawn += 10.0 * std::log10 (grid->power (c, g, kTwoPi * f / kRate));
        const double wanted = range * 10.0 * std::log10 (d.analogPower (f)) / 6.0;
        INFO (f << " Hz: " << drawn << " dB, wanted " << wanted << " dB of " << range);
        CHECK (drawn == Approx (wanted).margin (0.032 * std::abs (range)));
        CHECK (std::abs (drawn) < std::abs (range) + 0.03);
    }
}

TEST_CASE ("Hearing one band: what triggers it, what it changes", "[dynamicbands][listening]")
{
    // 200 Hz and 3 kHz; the band at 3 kHz takes 6 dB off.
    auto make = [] { auto l = sine (96000, 3000.0, kRate, 0.3); const auto low = sine (96000, 200.0, kRate, 0.3); for (std::size_t i = 0; i < l.size(); ++i) l[i] += low[i]; return l; };
    auto b = moving (3000.0, -6.0, BandDetection::Fixed, -60.0);
    for (const auto mode : { Listening::Mode::Trigger, Listening::Mode::Change })
        for (const auto phase : { PhaseMode::Minimum, PhaseMode::Natural })
        {
            auto l = make(), r = l;
            auto p = setting ({ b });
            p.phase = phase;
            EqProcessor eq;
            eq.setParameters (p);
            eq.setListening ({ mode, 0, 1000.0, 1.0 });
            eq.prepare (kRate, 480, 2);
            for (int s = 0; s < 96000; s += 480)
                processStereo (eq, l, r, s, 480);
            const double high = toneDb (l, 3000.0, kRate, 48000, 96000), low = toneDb (l, 200.0, kRate, 48000, 96000), whole = 20.0 * std::log10 (0.3);
            INFO ((mode == Listening::Mode::Trigger ? "trigger" : "change") << (phase == PhaseMode::Minimum ? "" : ", natural phase") << ": 3 kHz " << high << ", 200 Hz " << low);
            if (mode == Listening::Mode::Trigger)
                CHECK (high == Approx (whole).margin (0.3));
            else
                CHECK (high == Approx (whole + 20.0 * std::log10 (1.0 - std::pow (10.0, -6.0 / 20.0))).margin (0.1));
            CHECK (low < high - 20.0);
        }
}

// Looks at real recordings: ZEQ_REC = raw stereo 48 kHz float file. Not part of the suite.
TEST_CASE ("Dynamic bands on a recording (diagnostic)", "[.recording]")
{
    char* path = nullptr;
    std::size_t length = 0;
    if (_dupenv_s (&path, &length, "ZEQ_REC") != 0 || path == nullptr)
        return;
    std::FILE* f = nullptr;
    if (fopen_s (&f, path, "rb") != 0 || f == nullptr)
        return;
    std::vector<float> l, r;
    float x[2];
    while (std::fread (x, sizeof (float), 2, f) == 2 && l.size() < 48000 * 30)
    {
        l.push_back (x[0]);
        r.push_back (x[1]);
    }
    std::fclose (f);
    std::string out = "\n" + std::string (path) + "\n";
    std::free (path);
    struct Case
    {
        const char* name;
        BandSettings b;
    };
    std::vector<Case> cases;
    for (const auto& [hz, q, range] : { std::tuple { 110.0, 1.0, -6.0 }, { 300.0, 1.0, -6.0 }, { 3000.0, 1.0, -6.0 }, { 6800.0, 1.5, -8.0 } })
        for (const bool classic : { true, false })
        {
            auto b = moving (hz, range, BandDetection::Auto, 0.0, q);
            b.classic = classic;
            b.attackMs = 10.0;
            b.releaseMs = 120.0;
            cases.push_back ({ classic ? "0.7.0" : "new  ", b });
        }
    for (const double hz : { 3500.0 })
        for (const auto spectral : { BandSpectral::Wide, BandSpectral::Medium, BandSpectral::Narrow })
        {
            auto b = moving (hz, -8.0, BandDetection::Auto, 0.0, 0.5);
            b.spectral = spectral;
            cases.push_back ({ "spectral", b });
        }
    // Sibilant moments: the band around 6.8 kHz louder than the one around 700 Hz; loud vowels: the latter near its peak.
    std::vector<int> kind;
    {
        Biquad hi[2], lo[2];
        for (int k = 0; k < 2; ++k)
        {
            hi[k].setCoefficients (design::bandPass (6800.0, 0.9, kRate));
            lo[k].setCoefficients (design::bandPass (700.0, 0.7, kRate));
        }
        std::vector<double> h, v;
        for (std::size_t s = 0; s + 480 <= l.size(); s += 480)
        {
            double eh = 0.0, el = 0.0;
            for (std::size_t i = s; i < s + 480; ++i)
            {
                const double m = 0.5 * (l[i] + r[i]), a = hi[1].process (hi[0].process (m)), b = lo[1].process (lo[0].process (m));
                eh += a * a;
                el += b * b;
            }
            h.push_back (powerToDb (eh / 480.0));
            v.push_back (powerToDb (el / 480.0));
        }
        auto sorted = v;
        std::sort (sorted.begin(), sorted.end());
        const double loud = sorted[sorted.size() * 9 / 10];
        for (std::size_t i = 0; i < h.size(); ++i)
            kind.push_back (h[i] > v[i] + 3.0 && h[i] > loud - 30.0 ? 1 : (v[i] > loud - 6.0 && h[i] < v[i] - 10.0 ? 2 : 0));
    }
    for (auto& c : cases)
    {
        auto a = l, b = r;
        double sum[3] {};
        int count[3] {};
        std::size_t frame = 0;
        std::vector<double> g;
        run (setting ({ c.b }), a, b, [&] (double t, const EqBlockTelemetry& m) {
            const auto k = (std::size_t) kind[std::min (frame++, kind.size() - 1)];
            if (t <= 1.0)
                return;
            g.push_back (std::abs (m.bandActionDb[0]));
            sum[k] += g.back();
            ++count[k];
        });
        auto s = g;
        std::sort (s.begin(), s.end());
        double mean = 0.0, moves = 0.0;
        for (std::size_t i = 0; i < g.size(); ++i)
        {
            mean += g[i];
            moves += i > 0 ? std::abs (g[i] - g[i - 1]) : 0.0;
        }
        const double seconds = (double) g.size() * 0.01;
        char line[200];
        std::snprintf (line, sizeof (line), "%-8s %5.0f Hz range %4.1f: mean %5.2f  median %5.2f  90%% %5.2f  99%% %5.2f  max %5.2f  travel %5.1f dB/s\n", c.name, c.b.frequency, c.b.rangeDb, mean / (double) g.size(),
                       s[s.size() / 2], s[s.size() * 9 / 10], s[s.size() * 99 / 100], s.back(), moves / seconds);
        out += line;
        std::snprintf (line, sizeof (line), "           on sibilants %5.2f dB (%d frames), on loud vowels %5.2f dB (%d frames)\n", sum[1] / std::max (1, count[1]), count[1], sum[2] / std::max (1, count[2]), count[2]);
        out += line;
    }
    WARN (out);
}
