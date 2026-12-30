#include "DSP/EqProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <limits>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

TEST_CASE ("No band, or bands at rest, are a bit-exact pass-through", "[processor]")
{
    EqParameters rest = setting ({ band (BandShape::Bell, 1000.0, 0.0), band (BandShape::LowShelf, 100.0, 0.0), band (BandShape::Bell, 3000.0, 6.0) });
    rest.bands[2].on = false; // bypassed
    for (const auto& p : { EqParameters {}, rest })
    {
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (48000.0, 512, 2);
        auto l = noise (48000, 1), r = noise (48000, 2);
        const auto l0 = l, r0 = r;
        processAll (eq, l, r, 512);
        CHECK (l == l0);
        CHECK (r == r0);
        CHECK (eq.getLatencySamples() == 0);
    }
}

TEST_CASE ("The audio path realises exactly the displayed design", "[processor][one-to-one]")
{
    std::mt19937 rng (5);
    for (int n = 0; n < 12; ++n)
    {
        const double fs = n % 2 == 0 ? 48000.0 : 44100.0;
        auto p = n == 0 ? vocalSetting() : randomSetting (rng, 6, false);
        p.model = static_cast<GainModel> (n % 3);
        for (auto& b : p.bands)
            if (b.frequency < 60.0)
                b.frequency = 60.0; // short enough impulse responses
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (fs, 512, 2);
        const auto ir = impulseResponse (eq, 65536);
        const auto d = makeDesign (eq.getParameters(), fs);
        for (double f = 40.0; f < 18000.0; f *= 1.37)
        {
            const double shown = d.magnitudeDb (f);
            if (shown > -60.0)
                CHECK (responseDb (ir, f, fs) == Approx (shown).margin (0.002));
        }
    }
}

TEST_CASE ("Zero latency: the phase of the analog filter, nothing shifted or inverted", "[processor][one-to-one]")
{
    const double fs = 48000.0;
    double worst = 0.0, at = 0.0;
    for (const auto& p : { vocalSetting(), setting ({ band (BandShape::Bell, 3000.0, 9.0, 1.0), band (BandShape::Bell, 8000.0, -9.0, 1.4) }),
                           setting ({ band (BandShape::HighShelf, 6000.0, 8.0, 0.7071), band (BandShape::LowShelf, 200.0, -8.0, 0.7071) }) })
    {
        const auto d = makeDesign (p, fs);
        for (double f = 100.0; f <= 10000.0; f *= 1.1)
        {
            const double e = std::abs (std::arg (d.digitalResponse (f) / d.analogResponse (f))) * 180.0 / kPi;
            if (e > worst)
            {
                worst = e;
                at = f;
            }
        }
    }
    INFO ("largest phase difference from the analog filters up to 10 kHz: " << worst << " degrees at " << at << " Hz");
    CHECK (worst < 6.0);
}

TEST_CASE ("Placements act on their part of the signal, in every phase mode", "[processor][placement]")
{
    const double fs = 48000.0;
    // left -> left, right -> right, left -> right from the stage gains: Stereo, then Left / Right, then Mid / Side.
    auto p = setting ({ band (BandShape::Bell, 1000.0, 3.0, 1.0), band (BandShape::Bell, 1000.0, 6.0, 1.0, 12, StereoMode::Left),
                        band (BandShape::Bell, 1000.0, -4.0, 1.0, 12, StereoMode::Right), band (BandShape::Bell, 1000.0, 5.0, 1.0, 12, StereoMode::Mid),
                        band (BandShape::HighShelf, 1000.0, -6.0, 0.7071, 12, StereoMode::Side) });
    auto db = [] (double g) { return 20.0 * std::log10 (std::abs (g)); };
    for (auto phase : { PhaseMode::Minimum, PhaseMode::Linear, PhaseMode::Natural })
    {
        p.phase = phase;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (fs, 512, 2);
        const auto d = makeDesign (p, fs);
        for (double f : { 200.0, 1000.0, 4000.0, 12000.0 })
        {
            using C = std::complex<double>;
            auto stage = [&] (StereoMode m) {
                C h (1.0, 0.0);
                if (phase == PhaseMode::Linear)
                    return C (d.stageMagnitude (f, m, true), 0.0);
                if (phase == PhaseMode::Natural)
                    return d.stageAnalogResponse (f, m);
                for (const auto& b : d.bands)
                    if (b.count > 0 && b.placement == m)
                        h *= b.digitalResponse (kTwoPi * f / fs);
                return h;
            };
            const C st = stage (StereoMode::Stereo), l = st * stage (StereoMode::Left), r = st * stage (StereoMode::Right), m = stage (StereoMode::Mid),
                    s = stage (StereoMode::Side);
            const C ll = 0.5 * l * (m + s), rr = 0.5 * r * (m + s), lr = 0.5 * l * (m - s);
            INFO (phaseModeName (phase) << " " << f << " Hz");
            const double margin = phase == PhaseMode::Minimum ? 0.02 : 0.06;
            eq.reset();
            CHECK (responseDb (impulseResponse (eq, 32768, 0, 0), f, fs) == Approx (db (std::abs (ll))).margin (margin));
            eq.reset();
            CHECK (responseDb (impulseResponse (eq, 32768, 1, 1), f, fs) == Approx (db (std::abs (rr))).margin (margin));
            eq.reset();
            if (std::abs (lr) > 0.01)
                CHECK (responseDb (impulseResponse (eq, 32768, 0, 1), f, fs) == Approx (db (std::abs (lr))).margin (0.1));
        }
    }
}

TEST_CASE ("Output does not depend on the host block size", "[processor][realtime]")
{
    auto play = [] (int block, PhaseMode phase) {
        EqProcessor eq;
        auto p = vocalSetting();
        p.phase = phase;
        p.linearQuality = LinearQuality::Lower;
        p.bands[5] = band (BandShape::Bell, 2000.0, 0.0, 2.0);
        p.bands[5].rangeDb = -9.0;
        p.bands[5].detection = BandDetection::Fixed;
        p.gainComp = GainCompMode::Program;
        p.character = CharacterMode::Warm;
        p.driveDb = 6.0;
        eq.setParameters (p);
        eq.prepare (48000.0, 4096, 2);
        auto l = noise (48000, 1), r = noise (48000, 2);
        processAll (eq, l, r, block);
        return l;
    };
    for (auto phase : { PhaseMode::Minimum, PhaseMode::Linear, PhaseMode::Natural })
    {
        const auto reference = play (512, phase);
        for (int block : { 1, 17, 64, 333, 4096 })
        {
            const auto got = play (block, phase);
            int first = -1;
            double worst = 0.0;
            for (std::size_t i = 0; i < got.size(); ++i)
                if (got[i] != reference[i])
                {
                    first = first < 0 ? (int) i : first;
                    worst = std::max (worst, (double) std::abs (got[i] - reference[i]));
                }
            INFO (phaseModeName (phase) << ", blocks of " << block << ": first difference at " << first << ", largest " << worst);
            CHECK (first < 0);
        }
    }
}

TEST_CASE ("Processing allocates nothing: moves, structures, phases, listening", "[processor][realtime]")
{
    EqProcessor eq;
    std::mt19937 rng (17);
    eq.setParameters (randomSetting (rng, 12, true));
    eq.prepare (48000.0, 512, 2);
    auto l = noise (512, 1), r = noise (512, 2);
    std::vector<EqParameters> settings;
    for (int i = 0; i < 40; ++i)
    {
        auto p = randomSetting (rng, 1 + i % 20, true);
        p.model = static_cast<GainModel> (i % 3);
        for (auto& b : p.bands)
            if (i % 2 == 0)
                b.rangeDb = -6.0;
        p.gainComp = static_cast<GainCompMode> (i % 3);
        p.character = static_cast<CharacterMode> (i % 4);
        settings.push_back (p);
    }
    std::size_t allocations = 1;
    {
        ScopedAllocationCounter counter;
        for (int i = 0; i < 200; ++i)
        {
            eq.setParameters (settings[(std::size_t) (i / 5)]);
            Listening listen;
            listen.mode = static_cast<Listening::Mode> ((i / 20) % 4);
            listen.band = i % 12;
            eq.setListening (listen);
            float* ch[2] = { l.data(), r.data() };
            eq.process (ch, 2, 512);
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}

TEST_CASE ("Dragging a point makes no click and lands exactly on the design", "[processor]")
{
    const double fs = 48000.0;
    EqProcessor eq;
    auto p = setting ({ band (BandShape::Bell, 300.0, -12.0, 1.0), band (BandShape::LowCut, 40.0, 0.0, 0.7071, 24) });
    eq.setParameters (p);
    eq.prepare (fs, 256, 2);
    const int n = 192000;
    auto l = sine (n, 220.0, fs, 0.5), r = l;
    const double natural = largestJump (l, 0, n);
    for (int s = 0; s < n; s += 256)
    {
        // Frequency, gain and Q jump to a new place every 40 ms, as a fast mouse does.
        const int k = s / 2048;
        if (s < 150000)
        {
            p.bands[0].frequency = 100.0 * std::exp2 ((k * 7) % 11 * 0.5);
            p.bands[0].gainDb = -18.0 + (k * 5) % 37;
            p.bands[0].q = 0.4 * std::exp2 ((k * 3) % 5);
            p.bands[1].frequency = 20.0 * std::exp2 (k % 3);
        }
        eq.setParameters (p);
        processStereo (eq, l, r, s, std::min (256, n - s));
    }
    CHECK (largestJump (l, 480, n) < 12.0 * natural); // +-18 dB of level swing on a steady tone, no step
    const auto d = makeDesign (p, fs);
    CHECK (rmsDb (l, n - 24000, n) - (20.0 * std::log10 (0.5) - 3.0103) == Approx (d.magnitudeDb (220.0)).margin (0.01));
}

TEST_CASE ("Bands appear, disappear and change shape without a click", "[processor]")
{
    const double fs = 48000.0;
    EqProcessor eq;
    auto p = setting ({ band (BandShape::Bell, 500.0, 9.0, 1.0) });
    eq.setParameters (p);
    eq.prepare (fs, 256, 2);
    const int n = 192000;
    auto l = sine (n, 440.0, fs, 0.25), r = l;
    const double natural = largestJump (l, 0, n);
    std::mt19937 rng (4);
    for (int s = 0; s < n; s += 256)
    {
        if (s % 9600 < 256) // every 200 ms something structural, sometimes twice within one cross-fade
        {
            p.bands[0].shape = static_cast<BandShape> ((s / 9600) % 3);
            p.bands[1] = band (BandShape::HighCut, 6000.0, 0.0, 0.7071, 6 * (1 + (s / 9600) % 16));
            p.bands[1].used = (s / 9600) % 2 == 0;
            p.bands[2] = band (BandShape::Bell, 700.0, -6.0, 2.0, 12, static_cast<StereoMode> ((s / 9600) % 5));
        }
        if (s % 9600 >= 768 && s % 9600 < 1024)
            p.bands[0].slope = 12 * (1 + (s / 9600) % 4);
        eq.setParameters (p);
        processStereo (eq, l, r, s, std::min (256, n - s));
    }
    CHECK (largestJump (l, 480, n) < 8.0 * natural);
}

TEST_CASE ("Extreme settings stay finite at every supported sample rate", "[processor][stability]")
{
    const double fs = GENERATE (44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0);
    std::mt19937 rng (77);
    auto u = [&] (double lo, double hi) { return std::uniform_real_distribution<double> (lo, hi) (rng); };
    EqProcessor eq;
    eq.setParameters ({});
    eq.prepare (fs, 512, 2);
    auto l = noise (512, 1, 1.0f), r = noise (512, 2, 1.0f);
    const auto l0 = l, r0 = r;
    double peak = 0.0;
    for (int i = 0; i < 400; ++i)
    {
        if (i % 8 == 0)
        {
            EqParameters p = randomSetting (rng, 32, true);
            for (auto& b : p.bands)
            {
                // Every frequency and Q; gains that add up to something bounded.
                b.gainDb = u (-3.0, 3.0);
                b.frequency = 10.0 * std::pow (3000.0, u (0.0, 1.0));
                b.q = shapeIsCut (b.shape) ? u (0.3, 1.0) : 0.1 * std::pow (400.0, u (0.0, 1.0));
                b.rangeDb = i % 16 == 0 ? u (-3.0, 3.0) : 0.0;
                b.shape = b.shape == BandShape::Notch || b.shape == BandShape::BandPass ? BandShape::Bell : b.shape;
            }
            p.model = static_cast<GainModel> ((i / 8) % 3);
            eq.setParameters (p);
        }
        l = l0;
        r = r0;
        float* ch[2] = { l.data(), r.data() };
        eq.process (ch, 2, 512);
        for (int k = 0; k < 512; ++k)
        {
            REQUIRE (std::isfinite (l[(std::size_t) k]));
            peak = std::max (peak, (double) std::abs (l[(std::size_t) k]));
        }
    }
    INFO ("peak " << peak);
    CHECK (peak < 1.0e4); // 32 bands of up to +6 dB each on full-scale noise
    // Back to nothing: an exact pass-through again.
    eq.setParameters ({});
    for (int i = 0; i < 200; ++i)
    {
        l = l0;
        r = r0;
        float* ch[2] = { l.data(), r.data() };
        eq.process (ch, 2, 512);
    }
    CHECK (l == l0);
}

TEST_CASE ("Bypass returns the exact input after its fade, aligned with the latency", "[processor]")
{
    for (auto phase : { PhaseMode::Minimum, PhaseMode::Natural, PhaseMode::Linear })
    {
        auto p = vocalSetting();
        p.phase = phase;
        p.linearQuality = LinearQuality::Lowest;
        p.outputGainDb = 6.0;
        p.bypass = true;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (48000.0, 512, 2);
        const int latency = eq.getLatencySamples();
        CHECK (latency == (phase == PhaseMode::Minimum ? 0 : phase == PhaseMode::Natural ? 64 : 256));
        auto l = noise (24000, 1), r = noise (24000, 2);
        const auto l0 = l;
        processAll (eq, l, r, 512);
        bool same = true;
        for (int i = latency; i < 24000; ++i)
            same = same && l[(std::size_t) i] == l0[(std::size_t) (i - latency)];
        CHECK (same);
    }
}

TEST_CASE ("Phase modes: same curve, their own latency, switches through a short fade", "[processor][linear]")
{
    const double fs = 48000.0;
    const auto base = vocalSetting();
    for (auto phase : { PhaseMode::Linear, PhaseMode::Natural })
        for (auto quality : { LinearQuality::Standard, LinearQuality::High })
        {
            auto p = base;
            p.phase = phase;
            p.linearQuality = quality;
            EqProcessor eq;
            eq.setParameters (p);
            eq.prepare (fs, 512, 2);
            CHECK (eq.getLatencySamples() == (phase == PhaseMode::Natural ? 64 : LinearPhaseEngine::firLength (fs, quality) / 2));
            const auto ir = impulseResponse (eq, 32768);
            const auto d = makeDesign (p, fs);
            for (double f = 60.0; f < 20000.0; f *= 1.3)
                CHECK (responseDb (ir, f, fs) == Approx (d.magnitudeDb (f, StereoMode::Stereo, true)).margin (0.12));
        }

    // Minimum -> linear -> minimum while playing: the service designs, the output fades, nothing clicks.
    EqProcessor eq;
    auto p = base;
    eq.setParameters (p);
    eq.prepare (fs, 256, 2);
    const int n = 144000;
    auto l = sine (n, 330.0, fs, 0.4), r = l;
    const double natural = largestJump (l, 0, n);
    bool wasLinear = false;
    for (int s = 0; s < n; s += 256)
    {
        p.phase = s > 24000 && s < 90000 ? PhaseMode::Linear : PhaseMode::Minimum;
        p.linearQuality = LinearQuality::Lower;
        eq.setParameters (p);
        eq.serviceLinearPhase (p);
        processStereo (eq, l, r, s, std::min (256, n - s));
        wasLinear = wasLinear || eq.isLinearPlaying();
    }
    CHECK (wasLinear);
    CHECK (! eq.isLinearPlaying());
    CHECK (eq.getPlayingLatencySamples() == 0);
    CHECK (largestJump (l, 480, n) < 4.0 * natural);
}

TEST_CASE ("Listening: a region, a band, what the equalizer changes", "[processor][listening]")
{
    const double fs = 48000.0;
    auto level = [&] (const EqParameters& p, const Listening& listen, double hz) {
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (fs, 512, 2);
        eq.setListening (listen);
        auto l = sine (48000, hz, fs, 0.25), r = l;
        const double before = rmsDb (l, 24000, 48000);
        processAll (eq, l, r, 512);
        return rmsDb (l, 24000, 48000) - before;
    };
    Listening region { Listening::Mode::Region, -1, 1000.0, 2.0 };
    CHECK (level ({}, region, 1000.0) == Approx (0.0).margin (0.05));
    CHECK (level ({}, region, 125.0) < -30.0);

    const auto p = setting ({ band (BandShape::Bell, 2000.0, 12.0, 2.0), band (BandShape::LowCut, 200.0, 0.0, 0.7071, 24), band (BandShape::HighShelf, 5000.0, 6.0) });
    CHECK (level (p, { Listening::Mode::Band, 0 }, 2000.0) == Approx (0.0).margin (0.05)); // the input there, not the boost
    CHECK (level (p, { Listening::Mode::Band, 1 }, 50.0) > -1.0);                          // a cut: what it removes
    CHECK (level (p, { Listening::Mode::Band, 1 }, 2000.0) < -60.0);
    CHECK (level (p, { Listening::Mode::Band, 2 }, 15000.0) > -1.0);
    // Delta: a 12 dB boost adds 3 times the input (+9.5 dB) at its centre.
    const auto lone = setting ({ band (BandShape::Bell, 2000.0, 12.0, 2.0) });
    CHECK (level (lone, { Listening::Mode::Delta }, 2000.0) == Approx (20.0 * std::log10 (std::pow (10.0, 0.6) - 1.0)).margin (0.1));
    CHECK (level ({}, { Listening::Mode::Delta }, 2000.0) < -200.0);
}

TEST_CASE ("Curve scale and gain models", "[processor]")
{
    const double fs = 48000.0;
    auto at = [&] (const EqParameters& p, double f) { return makeDesign (p, fs).magnitudeDb (f); };
    auto p = setting ({ band (BandShape::Bell, 1000.0, 6.0, 1.0) });
    CHECK (at (p, 1000.0) == Approx (6.0).margin (0.01));
    p.scale = 0.5;
    CHECK (at (p, 1000.0) == Approx (3.0).margin (0.01));
    p.scale = 0.0;
    CHECK (at (p, 1000.0) == 0.0);
    p.scale = 1.0;
    p.model = GainModel::Proportional;
    CHECK (at (p, 1000.0) == Approx (6.0).margin (0.01));
    p.bands[0].gainDb = 2.0;
    const double wide = at (p, 2000.0);
    p.model = GainModel::Sum;
    CHECK (wide > at (p, 2000.0)); // small moves are wide
}

TEST_CASE ("Non-finite parameters and input samples are neutralised", "[processor][robustness]")
{
    constexpr double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    EqProcessor eq;
    auto p = setting ({ band (BandShape::Bell, nan, nan, nan), band (BandShape::LowCut, inf, 0.0, -inf), band (static_cast<BandShape> (99), 1000.0, 6.0) });
    p.bands[0].rangeDb = nan;
    p.bands[1].placement = static_cast<StereoMode> (-3);
    p.scale = nan;
    p.outputGainDb = inf;
    eq.setParameters (p);
    eq.prepare (48000.0, 512, 2);
    auto l = noise (4096, 1), r = noise (4096, 2);
    l[100] = std::numeric_limits<float>::quiet_NaN();
    r[200] = std::numeric_limits<float>::infinity();
    processAll (eq, l, r, 512);
    for (std::size_t i = 0; i < l.size(); ++i)
        REQUIRE ((std::isfinite (l[i]) && std::isfinite (r[i])));
}

TEST_CASE ("Mono: side bands do nothing, every other placement acts", "[processor]")
{
    for (auto placement : { StereoMode::Stereo, StereoMode::Mid, StereoMode::Side, StereoMode::Left, StereoMode::Right })
    {
        EqProcessor eq;
        eq.setParameters (setting ({ band (BandShape::Bell, 1000.0, 6.0, 1.0, 12, placement) }));
        eq.prepare (48000.0, 512, 1);
        auto l = sine (48000, 1000.0, 48000.0, 0.25);
        const double before = rmsDb (l, 24000, 48000);
        for (int s = 0; s < 48000; s += 480)
        {
            float* ch[1] = { l.data() + s };
            eq.process (ch, 1, 480);
        }
        CHECK (rmsDb (l, 24000, 48000) - before == Approx (placement == StereoMode::Side ? 0.0 : 6.0).margin (0.02));
    }
}
