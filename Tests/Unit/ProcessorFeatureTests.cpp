// Processor-level tests of the v0.2 features: linear phase (latency, routing, bypass alignment,
// phase switching), adaptive bands, gain compensation and spectral audition.

#include "DSP/EqProcessor.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <complex>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
constexpr double kFs = 48000.0;

std::vector<float> whiteNoise (int n, unsigned seed, float amplitude = 0.25f)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-amplitude, amplitude);
    std::vector<float> v ((size_t) n);
    for (auto& x : v)
        x = u (rng);
    return v;
}

std::vector<float> pinkNoise (int n, unsigned seed, double scale)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<float> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = (float) (scale * (b0 + b1 + b2 + w * 0.1848));
    }
    return v;
}

EqParameters smoothCurve()
{
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.mode = BandMode::Precision;
    auto& g = p.gains[(size_t) static_cast<int> (LayoutId::Third31)];
    for (int b = 0; b < 31; ++b)
        g[(size_t) b] = 5.0 * std::sin (0.35 * b + 0.4);
    return p;
}

/** Processes interleaved stereo blocks, servicing the linear-phase engine before each block as an
    offline host does, so the run does not depend on thread timing. */
void run (EqProcessor& eq, std::vector<float>& l, std::vector<float>& r, int block, GraphicSolver& serviceSolver)
{
    for (size_t s = 0; s < l.size(); s += (size_t) block)
    {
        eq.serviceLinearPhase (eq.getParameters(), serviceSolver);
        const int n = (int) std::min<size_t> ((size_t) block, l.size() - s);
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, n);
    }
}

double responseDb (const std::vector<float>& h, int offset, int length, double f)
{
    std::complex<double> acc;
    const std::complex<double> step = std::polar (1.0, -kTwoPi * f / kFs);
    std::complex<double> w = 1.0;
    for (int i = 0; i < length; ++i)
    {
        acc += (double) h[(size_t) (offset + i)] * w;
        w *= step;
    }
    return 20.0 * std::log10 (std::max (std::abs (acc), 1.0e-12));
}

double rmsDb (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0.0;
    for (size_t i = from; i < to; ++i)
        s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / (double) (to - from) + 1.0e-30);
}
} // namespace

TEST_CASE ("Linear phase: the processor reports N/2 + B, realises the curve and is symmetric", "[processor][linear]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::High;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    const int latency = eq.getLatencySamples();
    CHECK (latency == 8192 / 2);
    CHECK (eq.getPlayingLatencySamples() == latency);
    CHECK (eq.isLinearPlaying());

    const int length = latency + 8192 + 512;
    std::vector<float> l ((size_t) length, 0.0f), r ((size_t) length, 0.0f);
    l[0] = r[0] = 1.0f;
    GraphicSolver service;
    run (eq, l, r, 512, service);
    // Symmetric around the latency.
    double asym = 0.0, peak = 0.0;
    for (int k = 1; k < 4096; ++k)
    {
        asym = std::max (asym, (double) std::abs (l[(size_t) (latency + k)] - l[(size_t) (latency - k)]));
        peak = std::max (peak, (double) std::abs (l[(size_t) (latency + k)]));
    }
    CHECK (asym < 1.0e-5 * std::max (peak, 1.0e-3)); // float output
    // Magnitude equals the minimum-phase design above 200 Hz (measured accuracy of High: 0.06 dB).
    GraphicSolver s2;
    const auto d = makeDesign (eq.getParameters(), kFs, s2);
    for (double f = 200.0; f <= 20000.0; f *= 1.15)
    {
        INFO ("f " << f);
        CHECK (responseDb (l, latency - 4096, 8192, f) == Approx (d.magnitudeDb (f, kFs)).margin (0.1));
    }
}

TEST_CASE ("Linear phase: stereo modes are exact combinations, the dry part is delayed", "[processor][linear]")
{
    const auto mode = GENERATE (StereoMode::Mid, StereoMode::Side, StereoMode::Left, StereoMode::Right);
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::Standard;
    p.stereo = mode;
    eq.setParameters (p);
    eq.prepare (kFs, 256, 2);
    const int latency = eq.getLatencySamples();
    // Left = pure mid content + side content of a different kind.
    auto a = whiteNoise (24000, 3), b = whiteNoise (24000, 4);
    std::vector<float> l (a.size()), r (a.size());
    for (size_t i = 0; i < a.size(); ++i)
    {
        l[i] = a[i] + b[i];
        r[i] = a[i] - b[i];
    }
    const auto l0 = l, r0 = r;
    GraphicSolver service;
    run (eq, l, r, 256, service);
    // The untouched component must come out exactly delayed by the latency.
    double worst = 0.0;
    for (size_t i = (size_t) latency + 100; i < l.size(); ++i)
    {
        const size_t j = i - (size_t) latency;
        double got = 0.0, expected = 0.0;
        switch (mode)
        {
            case StereoMode::Mid:  got = 0.5 * (l[i] - r[i]); expected = 0.5 * (l0[j] - r0[j]); break; // side untouched
            case StereoMode::Side: got = 0.5 * (l[i] + r[i]); expected = 0.5 * (l0[j] + r0[j]); break; // mid untouched
            case StereoMode::Left: got = r[i]; expected = r0[j]; break;
            case StereoMode::Right: got = l[i]; expected = l0[j]; break;
            default: break;
        }
        worst = std::max (worst, std::abs (got - expected));
    }
    INFO ("mode " << static_cast<int> (mode) << " worst " << worst);
    CHECK (worst < 1.0e-5);
}

TEST_CASE ("Linear phase: bypass is the input delayed by the latency", "[processor][linear]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::Standard;
    p.bypass = true;
    eq.setParameters (p);
    eq.prepare (kFs, 300, 2);
    const int latency = eq.getLatencySamples();
    auto l = whiteNoise (20000, 5), r = whiteNoise (20000, 6);
    const auto l0 = l, r0 = r;
    GraphicSolver service;
    run (eq, l, r, 300, service);
    for (size_t i = (size_t) latency; i < l.size(); ++i)
    {
        REQUIRE (l[i] == l0[i - (size_t) latency]);
        REQUIRE (r[i] == r0[i - (size_t) latency]);
    }
}

TEST_CASE ("Switching to linear phase and back changes the latency through a short fade", "[processor][linear]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    eq.setParameters (p);
    eq.prepare (kFs, 256, 2);
    CHECK (eq.getLatencySamples() == 0);
    GraphicSolver service;

    auto l = whiteNoise (48000, 7), r = whiteNoise (48000, 8);
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::Standard;
    eq.setParameters (p);
    CHECK (eq.getLatencySamples() == LinearPhaseEngine::latencyFor (kFs, LinearQuality::Standard)); // reported at once
    bool sawFade = false;
    for (size_t s = 0; s < l.size(); s += 256)
    {
        eq.serviceLinearPhase (eq.getParameters(), service);
        const int n = (int) std::min<size_t> (256, l.size() - s);
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, n);
        sawFade = sawFade || eq.isPhaseSwitching();
        for (size_t i = s; i < s + (size_t) n; ++i)
            REQUIRE (std::isfinite (l[i]));
    }
    CHECK (sawFade);
    CHECK (eq.isLinearPlaying());
    CHECK (eq.getPlayingLatencySamples() == eq.getLatencySamples());

    p.phase = PhaseMode::Minimum;
    eq.setParameters (p);
    auto l2 = whiteNoise (24000, 9), r2 = whiteNoise (24000, 10);
    run (eq, l2, r2, 256, service);
    CHECK_FALSE (eq.isLinearPlaying());
    CHECK (eq.getLatencySamples() == 0);
    CHECK (eq.getPlayingLatencySamples() == 0);
}

TEST_CASE ("Adaptive band in the processor: cuts a resonance, transparent when off", "[processor][adaptive]")
{
    auto signal = [] {
        auto x = pinkNoise ((int) (4 * kFs), 11u, 0.05);
        Biquad res;
        res.setCoefficients (design::peakingMatched (2000.0, 8.0, 12.0, kFs));
        for (auto& s : x)
            s = (float) res.process (s);
        return x;
    };
    EqParameters p; // flat graphic curve
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    auto l = signal(), r = signal();
    const auto l0 = l;
    GraphicSolver service;
    run (eq, l, r, 512, service);
    CHECK (l == l0); // adaptive bands off: bit-exact

    p.adaptive[0].enabled = true;
    p.adaptive[0].frequency = 2000.0;
    p.adaptive[0].q = 6.0;
    p.adaptive[0].relative = true;
    p.adaptive[0].thresholdDb = 3.0;
    p.adaptive[0].rangeDb = 12.0;
    EqProcessor eq2;
    eq2.setParameters (p);
    eq2.prepare (kFs, 512, 2);
    auto l2 = signal(), r2 = signal();
    run (eq2, l2, r2, 512, service);
    const double gain = eq2.getBlockTelemetry().adaptiveGainDb[0];
    INFO ("adaptive gain " << gain);
    CHECK (gain < -3.0);
    // Band-limited level around 2 kHz drops; the broadband level hardly moves.
    CHECK (rmsDb (l2, 96000, l2.size()) < rmsDb (l0, 96000, l0.size()));
}

TEST_CASE ("Gain compensation keeps the level of a broad boost on its reference spectrum", "[processor][gaincomp]")
{
    auto p = smoothCurve();
    auto& g = p.gains[(size_t) static_cast<int> (LayoutId::Third31)];
    for (auto& v : g)
        v = 6.0; // +6 dB everywhere
    p.gainComp = GainCompMode::Program;
    p.gainCompLoudness = false;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    // The compensation models 20 Hz - 20 kHz: the test noise has no energy below (25 Hz high-pass).
    auto band = [] (std::vector<float> x) {
        Biquad hp;
        hp.setCoefficients (design::highPass (25.0, 0.7071, kFs));
        for (auto& s : x)
            s = (float) hp.process (s);
        return x;
    };
    auto l = band (pinkNoise ((int) (12 * kFs), 12u, 0.05)), r = band (pinkNoise ((int) (12 * kFs), 13u, 0.05));
    const auto l0 = l;
    GraphicSolver service;
    run (eq, l, r, 512, service);
    const double change = rmsDb (l, (size_t) (8 * kFs), l.size()) - rmsDb (l0, (size_t) (8 * kFs), l0.size());
    INFO ("level change with compensation " << change << " dB; compensation " << eq.getBlockTelemetry().gainCompDb << " dB");
    CHECK (std::abs (change) < 0.5);
    CHECK (eq.getBlockTelemetry().gainCompDb == Approx (-6.0).margin (0.5));
}

TEST_CASE ("Spectral audition plays a band of the input", "[processor][audition]")
{
    EqProcessor eq;
    eq.setParameters (smoothCurve());
    eq.prepare (kFs, 256, 2);
    eq.setAudition (true, 1000.0, 4.0);
    // 1 kHz passes at 0 dB, 100 Hz is rejected.
    std::vector<float> l (24000), r (24000);
    for (size_t i = 0; i < l.size(); ++i)
        l[i] = r[i] = (float) (0.3 * std::sin (kTwoPi * 1000.0 * (double) i / kFs) + 0.3 * std::sin (kTwoPi * 100.0 * (double) i / kFs));
    GraphicSolver service;
    run (eq, l, r, 256, service);
    double peak = 0.0;
    for (size_t i = 12000; i < l.size(); ++i)
        peak = std::max (peak, (double) std::abs (l[i]));
    INFO ("audition peak " << peak);
    CHECK (peak == Approx (0.3).margin (0.03));
}

TEST_CASE ("The v0.2 processor allocates nothing while processing", "[processor][realtime]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.gainComp = GainCompMode::Program;
    p.adaptive[1].enabled = true;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    auto l = whiteNoise (48000, 14), r = whiteNoise (48000, 15);
    GraphicSolver service;
    zygote::eq::test::ScopedAllocationCounter counter;
    for (size_t s = 0; s < l.size(); s += 512)
    {
        auto q = p;
        q.gains[2][(s / 512) % 31] += 1.0; // keeps the curve moving: solves, redesigns, slot hand-overs
        eq.setParameters (q);
        eq.serviceLinearPhase (eq.getParameters(), service);
        eq.setAudition ((s / 4096) % 2 == 1, 500.0 + (double) s / 10.0, 3.0);
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, (int) std::min<size_t> (512, l.size() - s));
    }
    CHECK (counter.allocations() == 0);
}

TEST_CASE ("The v0.2 output does not depend on the host block size", "[processor][blocks]")
{
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::Standard;
    p.adaptive[0].enabled = true;
    p.adaptive[0].frequency = 1500.0;
    p.adaptive[2].enabled = true;
    p.adaptive[2].frequency = 6000.0;
    p.adaptive[2].boost = true;
    p.adaptive[2].relative = false;
    p.adaptive[2].thresholdDb = -30.0;
    p.gainComp = GainCompMode::Program;
    auto render = [&p] (int block) {
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (kFs, block, 2);
        auto l = pinkNoise (30000, 21u, 0.1), r = pinkNoise (30000, 22u, 0.1);
        GraphicSolver service;
        run (eq, l, r, block, service);
        l.insert (l.end(), r.begin(), r.end());
        return l;
    };
    const auto a = render (64), b = render (256), c = render (1000);
    REQUIRE (a.size() == b.size());
    CHECK (a == b);
    CHECK (a == c);
}

TEST_CASE ("Linear phase works at every supported sample rate", "[processor][linear]")
{
    const double fs = GENERATE (44100.0, 88200.0, 96000.0, 176400.0, 192000.0);
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Linear;
    p.linearQuality = LinearQuality::Standard;
    eq.setParameters (p);
    eq.prepare (fs, 512, 2);
    const int n = LinearPhaseEngine::firLength (fs, LinearQuality::Standard);
    const int latency = eq.getLatencySamples();
    CHECK (latency == n / 2);
    CHECK (n == 4096 * (fs <= 50000.0 ? 1 : (fs <= 100000.0 ? 2 : 4))); // the same time span at every rate
    std::vector<float> l ((size_t) (latency + n), 0.0f), r (l.size(), 0.0f);
    l[0] = r[0] = 1.0f;
    GraphicSolver service;
    for (size_t s = 0; s < l.size(); s += 512)
    {
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, (int) std::min<size_t> (512, l.size() - s));
    }
    double asym = 0.0, peak = 0.0;
    for (int k = 1; k < n / 2; ++k)
    {
        asym = std::max (asym, (double) std::abs (l[(size_t) (latency + k)] - l[(size_t) (latency - k)]));
        peak = std::max (peak, (double) std::abs (l[(size_t) (latency + k)]));
    }
    INFO ("fs " << fs);
    CHECK (asym < 1.0e-5 * std::max (peak, 1.0e-3));
    CHECK (std::abs (l[(size_t) latency]) > 0.5f);
}

namespace
{
std::vector<float> tone (int n, double amplitude, double f)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = (float) (amplitude * std::sin (kTwoPi * f * (double) i / kFs));
    return v;
}

EqParameters cutBand (StereoMode route, double rangeDb = 12.0)
{
    EqParameters p; // flat graphic curve
    auto& a = p.adaptive[0];
    a.enabled = true;
    a.frequency = 2000.0;
    a.q = 4.0;
    a.relative = false;
    a.thresholdDb = -40.0;
    a.rangeDb = rangeDb;
    a.stereo = route;
    return p;
}

void runWithSidechain (EqProcessor& eq, std::vector<float>& l, std::vector<float>& r, const std::vector<float>* sc, int block,
                       GraphicSolver& service, std::vector<float>* gainTrace = nullptr)
{
    for (size_t s = 0; s < l.size(); s += (size_t) block)
    {
        eq.serviceLinearPhase (eq.getParameters(), service);
        const int n = (int) std::min<size_t> ((size_t) block, l.size() - s);
        float* ch[2] = { l.data() + s, r.data() + s };
        if (sc != nullptr)
        {
            const float* sch[2] = { sc->data() + s, sc->data() + s };
            eq.process (ch, 2, n, sch, 2);
        }
        else
            eq.process (ch, 2, n);
        if (gainTrace != nullptr)
            gainTrace->push_back (eq.getBlockTelemetry().adaptiveGainDb[0]);
    }
}

double peakOf (const std::vector<float>& v, size_t from, size_t to)
{
    double p = 0.0;
    for (size_t i = from; i < to; ++i)
        p = std::max (p, (double) std::abs (v[i]));
    return p;
}
} // namespace

TEST_CASE ("Adaptive band stereo routes detect and act only on their channels", "[processor][adaptive][stereo]")
{
    const int n = (int) (2 * kFs);
    const size_t tail = (size_t) kFs;
    const auto s = tone (n, 0.3, 2000.0);
    auto neg = s;
    for (auto& v : neg)
        v = -v;
    GraphicSolver service;

    SECTION ("pure side signal: a Mid band does nothing, a Side band cuts it")
    {
        {
            EqProcessor eq;
            eq.setParameters (cutBand (StereoMode::Mid));
            eq.prepare (kFs, 512, 2);
            auto l = s, r = neg;
            run (eq, l, r, 512, service);
            CHECK (l == s);
            CHECK (r == neg);
            CHECK (eq.getBlockTelemetry().adaptiveGainDb[0] == 0.0f);
        }
        {
            EqProcessor eq;
            eq.setParameters (cutBand (StereoMode::Side));
            eq.prepare (kFs, 512, 2);
            auto l = s, r = neg;
            run (eq, l, r, 512, service);
            const double dropL = rmsDb (l, tail, l.size()) - rmsDb (s, tail, s.size());
            const double dropR = rmsDb (r, tail, r.size()) - rmsDb (neg, tail, neg.size());
            INFO ("side band: left " << dropL << " dB, right " << dropR << " dB");
            CHECK (dropL == Approx (-12.0).margin (0.05));
            CHECK (dropR == Approx (-12.0).margin (0.05));
        }
    }
    SECTION ("Left and Right routes leave the other channel bit-exact")
    {
        for (auto route : { StereoMode::Left, StereoMode::Right })
        {
            EqProcessor eq;
            eq.setParameters (cutBand (route));
            eq.prepare (kFs, 512, 2);
            auto l = s, r = s;
            run (eq, l, r, 512, service);
            const bool left = route == StereoMode::Left;
            const auto& acted = left ? l : r;
            const auto& kept = left ? r : l;
            CHECK (kept == s);
            CHECK (rmsDb (acted, tail, acted.size()) - rmsDb (s, tail, s.size()) == Approx (-12.0).margin (0.05));
        }
    }
}

TEST_CASE ("Changing an adaptive band's stereo route cross-fades without a swell", "[processor][adaptive][stereo]")
{
    const int n = (int) (2 * kFs);
    const auto s = tone (n, 0.3, 2000.0);
    EqProcessor eq;
    auto p = cutBand (StereoMode::Stereo);
    eq.setParameters (p);
    eq.prepare (kFs, 256, 2);
    auto l = s, r = s;
    GraphicSolver service;
    const size_t half = 188 * 256; // a block boundary near 1 s
    for (size_t at = 0; at < l.size(); at += 256)
    {
        if (at == half)
        {
            p.adaptive[0].stereo = StereoMode::Left;
            eq.setParameters (p);
        }
        float* ch[2] = { l.data() + at, r.data() + at };
        eq.process (ch, 2, (int) std::min<size_t> (256, l.size() - at));
    }
    const double k = std::pow (10.0, -12.0 / 20.0);
    const double leftDuring = peakOf (l, half, half + 4800); // 100 ms after the change
    const double rightDuring = peakOf (r, half, half + 4800);
    const double rightAfter = peakOf (r, half + 9600, l.size());
    INFO ("left peak during the change " << leftDuring << " (steady " << 0.3 * k << "), right " << rightDuring << " -> " << rightAfter);
    CHECK (leftDuring < 0.3 * k * 1.05);  // the left cut holds: no swell while the routes cross-fade
    CHECK (rightDuring <= 0.3 * 1.001);   // right returns to the input level without overshoot
    CHECK (rightAfter == Approx (0.3).margin (0.003));
    size_t differing = 0;
    for (size_t i = half + 9600; i < r.size(); ++i)
        differing += r[i] != s[i] ? 1u : 0u;
    CHECK (differing == 0); // after the cross-fade the right channel is the input again, bit for bit
}

TEST_CASE ("Sidechain detection follows the sidechain input, delayed with the latency", "[processor][adaptive][sidechain]")
{
    const int n = (int) (2 * kFs);
    auto p = cutBand (StereoMode::Stereo, 9.0);
    p.adaptive[0].sidechain = true;
    const auto main = pinkNoise (n, 21u, 0.05);
    GraphicSolver service;

    SECTION ("silent or missing sidechain: transparent; a tone in the sidechain: the band cuts the main signal")
    {
        const std::vector<float> silent ((size_t) n, 0.0f);
        const auto sc = tone (n, 0.3, 2000.0);
        for (int pass = 0; pass < 3; ++pass)
        {
            EqProcessor eq;
            eq.setParameters (p);
            eq.prepare (kFs, 512, 2);
            auto l = main, r = main;
            runWithSidechain (eq, l, r, pass == 0 ? &silent : (pass == 1 ? nullptr : &sc), 512, service);
            if (pass < 2)
            {
                CHECK (l == main);
                CHECK (eq.getBlockTelemetry().adaptiveGainDb[0] == 0.0f);
            }
            else
            {
                CHECK (eq.getBlockTelemetry().adaptiveGainDb[0] == Approx (-9.0).margin (0.05));
                CHECK (rmsDb (l, (size_t) kFs, l.size()) < rmsDb (main, (size_t) kFs, main.size()) - 0.1);
                CHECK (eq.getBlockTelemetry().sidechainPresent);
                CHECK (eq.getBlockTelemetry().sidechainPeak == Approx (0.3).margin (0.001));
            }
        }
    }
    SECTION ("linear phase: detecting the sidechain equals detecting the same signal internally")
    {
        // Flat curve: the FIR is a pure delay of N/2 and the sidechain is delayed by the same latency.
        const auto noise = pinkNoise (n, 22u, 0.02);
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const bool on = (i / 6000) % 2 == 0;
            x[(size_t) i] = noise[(size_t) i] + (on ? (float) (0.2 * std::sin (kTwoPi * 2000.0 * i / kFs)) : 0.0f);
        }
        std::vector<float> traceInternal, traceSidechain;
        for (int pass = 0; pass < 2; ++pass)
        {
            auto q = p;
            q.phase = PhaseMode::Linear;
            q.linearQuality = LinearQuality::Standard;
            q.adaptive[0].sidechain = pass == 1;
            EqProcessor eq;
            eq.setParameters (q);
            eq.prepare (kFs, 256, 2);
            REQUIRE (eq.isLinearPlaying());
            auto l = x, r = x;
            runWithSidechain (eq, l, r, &x, 256, service, pass == 0 ? &traceInternal : &traceSidechain);
        }
        REQUIRE (traceInternal.size() == traceSidechain.size());
        double worst = 0.0, deepest = 0.0;
        for (size_t i = 0; i < traceInternal.size(); ++i)
        {
            worst = std::max (worst, (double) std::abs (traceInternal[i] - traceSidechain[i]));
            deepest = std::min (deepest, (double) traceInternal[i]);
        }
        INFO ("max gain difference " << worst << " dB, deepest cut " << deepest << " dB");
        CHECK (deepest < -6.0);
        CHECK (worst < 0.01);
    }
}

TEST_CASE ("Adaptive band listening: delta plays what the band changes, detector what it hears", "[processor][adaptive][listen]")
{
    const int n = (int) (0.5 * kFs);
    EqProcessor eq;
    eq.setParameters (cutBand (StereoMode::Stereo));
    eq.prepare (kFs, 256, 2);
    GraphicSolver service;
    const double k = std::pow (10.0, -12.0 / 20.0);
    long phase = 0;
    auto chunk = [&] {
        std::vector<float> l ((size_t) n), r;
        for (int i = 0; i < n; ++i)
            l[(size_t) i] = (float) (0.3 * std::sin (kTwoPi * 2000.0 * (double) (phase + i) / kFs));
        phase += n;
        r = l;
        run (eq, l, r, 256, service);
        return peakOf (l, (size_t) n / 2, (size_t) n);
    };
    chunk();
    chunk();
    eq.setAdaptiveListen (0, true);
    const double delta = chunk();
    eq.setAdaptiveListen (0, false);
    const double detector = chunk();
    eq.setAdaptiveListen (-1, false);
    const double normal = chunk();
    INFO ("delta " << delta << ", detector " << detector << ", normal " << normal);
    CHECK (delta == Approx (0.3 * (1.0 - k)).margin (0.004));
    CHECK (detector == Approx (0.3).margin (0.006));
    CHECK (normal == Approx (0.3 * k).margin (0.002));
}

TEST_CASE ("Digital silence never triggers an adaptive band", "[processor][adaptive]")
{
    EqParameters p;
    auto& a = p.adaptive[0];
    a.enabled = true;
    a.boost = true;        // boost below the threshold: silence would read 0 dB relative, below +6 dB
    a.relative = true;
    a.thresholdDb = 6.0;
    a.rangeDb = 12.0;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    std::vector<float> l ((size_t) kFs, 0.0f), r = l;
    GraphicSolver service;
    run (eq, l, r, 512, service);
    CHECK (eq.getBlockTelemetry().adaptiveGainDb[0] == 0.0f);
}

TEST_CASE ("Natural phase in the processor: 64 samples of latency, switches to and from linear phase", "[processor][natural]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    p.phase = PhaseMode::Natural;
    p.linearQuality = LinearQuality::High;
    eq.setParameters (p);
    eq.prepare (kFs, 256, 2);
    CHECK (eq.getLatencySamples() == 64);
    CHECK (eq.getPlayingLatencySamples() == 64);
    CHECK (eq.isLinearPlaying());
    // Bypass is the input delayed by the latency, exactly.
    {
        auto q = p;
        q.bypass = true;
        eq.setParameters (q);
        auto l = whiteNoise (12000, 21), r = whiteNoise (12000, 22);
        const auto l0 = l;
        GraphicSolver service;
        run (eq, l, r, 256, service);
        for (size_t i = 6000; i < l.size(); ++i)
            REQUIRE (l[i] == l0[i - 64]);
        eq.setParameters (p);
    }
    GraphicSolver service;
    for (auto next : { PhaseMode::Linear, PhaseMode::Natural, PhaseMode::Minimum, PhaseMode::Natural })
    {
        p.phase = next;
        eq.setParameters (p);
        const int want = next == PhaseMode::Minimum ? 0 : next == PhaseMode::Natural ? 64 : 4096;
        CHECK (eq.getLatencySamples() == want);
        auto l = whiteNoise (48000, 23), r = whiteNoise (48000, 24);
        run (eq, l, r, 256, service);
        for (float v : l)
            REQUIRE (std::isfinite (v));
        CHECK (eq.getPlayingLatencySamples() == want);
    }
}

TEST_CASE ("Displayed phase: the digital response is the phase the processor plays", "[processor][display]")
{
    EqProcessor eq;
    auto p = smoothCurve();
    p.hpOn = true;
    p.hpFreq = 40.0;
    p.hpSlope = 24;
    eq.setParameters (p);
    eq.prepare (kFs, 512, 2);
    std::vector<float> l (65536, 0.0f), r (65536, 0.0f);
    l[0] = r[0] = 1.0f;
    GraphicSolver service;
    run (eq, l, r, 512, service);
    GraphicSolver s2;
    const auto d = makeDesign (eq.getParameters(), kFs, s2);
    double worstDeg = 0.0, worstDb = 0.0;
    for (double f = 60.0; f <= 18000.0; f *= 1.2)
    {
        std::complex<double> acc;
        for (size_t i = 0; i < l.size(); ++i)
            acc += (double) l[i] * std::polar (1.0, -kTwoPi * f * (double) i / kFs);
        const auto want = d.digitalResponse (f, kFs);
        worstDeg = std::max (worstDeg, std::abs (std::arg (acc / want)) * 180.0 / kPi);
        worstDb = std::max (worstDb, std::abs (20.0 * std::log10 (std::abs (acc) / std::abs (want))));
    }
    INFO ("worst phase difference " << worstDeg << " degrees, magnitude " << worstDb << " dB");
    CHECK (worstDeg < 0.05);
    CHECK (worstDb < 0.01);
}
