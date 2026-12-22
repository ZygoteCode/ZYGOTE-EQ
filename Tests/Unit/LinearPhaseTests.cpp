#include "DSP/PhaseEngine/LinearPhaseEngine.h"
#include "Support/AllocationCounter.h"
#include "Support/TargetSets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <cstdlib>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
constexpr double kFs = 48000.0;

EqParameters curve (const std::array<double, kMaxBands>& g, bool passFilters = false)
{
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.mode = BandMode::Precision;
    p.gains[(std::size_t) static_cast<int> (LayoutId::Third31)] = g;
    if (passFilters)
    {
        p.hpOn = true;
        p.hpFreq = 40.0;
        p.hpSlope = 24;
        p.lpOn = true;
        p.lpFreq = 15000.0;
        p.lpSlope = 12;
    }
    return p;
}

/** Runs an impulse through the engine and returns `length` samples of channel 0's wet output. */
std::vector<double> impulseResponse (LinearPhaseEngine& e, int length)
{
    std::vector<double> out ((size_t) length);
    std::array<double, LinearPhaseEngine::kMaxChunk> in0 {}, in1 {}, w0 {}, w1 {}, d0 {}, d1 {};
    const double* in[2] = { in0.data(), in1.data() };
    double* wet[2] = { w0.data(), w1.data() };
    double* dry[2] = { d0.data(), d1.data() };
    for (int pos = 0; pos < length; pos += 32)
    {
        const int n = std::min (32, length - pos);
        for (int i = 0; i < n; ++i)
            in0[(size_t) i] = in1[(size_t) i] = (pos + i == 0) ? 1.0 : 0.0;
        e.tick();
        e.process (in, wet, dry, 2, n);
        for (int i = 0; i < n; ++i)
            out[(size_t) (pos + i)] = w0[(size_t) i];
    }
    return out;
}

double responseDb (const std::vector<double>& h, double f, double fs)
{
    std::complex<double> acc;
    const std::complex<double> step = std::polar (1.0, -kTwoPi * f / fs);
    std::complex<double> w = 1.0;
    for (double v : h)
    {
        acc += v * w;
        w *= step;
    }
    return 20.0 * std::log10 (std::max (std::abs (acc), 1.0e-12));
}

struct Accuracy
{
    double low = 0.0, mid = 0.0, high = 0.0; // max |error| dB: 20-50 Hz, 50-200 Hz, 200 Hz-20 kHz
};

Accuracy measure (LinearQuality q, const EqParameters& p)
{
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    GraphicSolver solver;
    e.designNow (p, solver, q);
    const int length = LinearPhaseEngine::latencyFor (kFs, q) + LinearPhaseEngine::firLength (kFs, q);
    const auto h = impulseResponse (e, length);
    GraphicSolver s2;
    const auto design = makeDesign (p, kFs, s2);
    Accuracy a;
    for (double f = 20.0; f <= 20000.0; f *= std::pow (2.0, 1.0 / 24.0))
    {
        const double err = std::abs (responseDb (h, f, kFs) - design.magnitudeDb (f, kFs));
        auto& slot = f < 50.0 ? a.low : (f < 200.0 ? a.mid : a.high);
        slot = std::max (slot, err);
    }
    return a;
}
} // namespace

TEST_CASE ("Linear phase: symmetric response centred on the latency, magnitude of the design", "[linear]")
{
    std::array<double, kMaxBands> g {};
    for (int b = 0; b < 31; ++b)
        g[(size_t) b] = 6.0 * std::sin (0.7 * b);
    const auto p = curve (g, true);
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    GraphicSolver solver;
    e.designNow (p, solver, LinearQuality::High);
    const int latency = LinearPhaseEngine::latencyFor (kFs, LinearQuality::High);
    CHECK (latency == 8192 / 2); // direct head: no block latency
    CHECK (e.latencySamples() == latency);
    const auto h = impulseResponse (e, latency + 8192);
    // Symmetric around the latency (linear phase), peak at the latency.
    double worst = 0.0, peak = 0.0;
    for (int k = 1; k < 4096; ++k)
        worst = std::max (worst, std::abs (h[(size_t) (latency + k)] - h[(size_t) (latency - k)]));
    for (double v : h)
        peak = std::max (peak, std::abs (v));
    CHECK (worst < 1.0e-9 * peak);
    CHECK (std::abs (h[(size_t) latency]) == Approx (peak));
    // Magnitude: the design's, within the measured accuracy of the High quality above 100 Hz.
    GraphicSolver s2;
    const auto d = makeDesign (p, kFs, s2);
    for (double f = 100.0; f <= 20000.0; f *= 1.1)
    {
        INFO ("f " << f);
        CHECK (responseDb (h, f, kFs) == Approx (d.magnitudeDb (f, kFs)).margin (0.25));
    }
}

TEST_CASE ("Linear phase: a new response takes over by cross-fade, without a gap", "[linear]")
{
    LinearPhaseEngine e;
    e.prepare (kFs, 1);
    GraphicSolver solver, serviceSolver;
    std::array<double, kMaxBands> flat {}, boost {};
    boost[17] = 9.0; // +9 dB at 1 kHz
    e.designNow (curve (flat), solver, LinearQuality::Standard);
    const int latency = e.latencySamples();

    std::array<double, LinearPhaseEngine::kMaxChunk> in {}, w {}, d {};
    const double* inp[1] = { in.data() };
    double* wet[1] = { w.data() };
    double* dry[1] = { d.data() };
    std::vector<double> out;
    double phase = 0.0;
    bool served = false;
    for (int pos = 0; pos < 48000; pos += 32)
    {
        e.setTarget (true, LinearQuality::Standard);
        if (pos == 12000)
            served = e.service (curve (boost), serviceSolver);
        e.tick();
        CHECK_FALSE (e.switchPending()); // same quality: no latency change, no switch
        for (int i = 0; i < 32; ++i)
        {
            in[(size_t) i] = 0.5 * std::sin (phase);
            phase += kTwoPi * 1000.0 / kFs;
        }
        e.process (inp, wet, dry, 1, 32);
        out.insert (out.end(), w.begin(), w.begin() + 32);
    }
    REQUIRE (served);
    CHECK (e.latencySamples() == latency);
    // Before: unity gain; after the fade: +9 dB. Never a drop-out in between.
    double before = 0.0, after = 0.0, lowest = 1.0;
    for (int n = 8000; n < 11000; ++n)
        before = std::max (before, std::abs (out[(size_t) n]));
    for (int n = 40000; n < 47000; ++n)
        after = std::max (after, std::abs (out[(size_t) n]));
    for (int n = 12000; n < 20000; n += 24) // envelope over 1 kHz periods
    {
        double m = 0.0;
        for (int k = 0; k < 48; ++k)
            m = std::max (m, std::abs (out[(size_t) (n + k)]));
        lowest = std::min (lowest, m);
    }
    CHECK (before == Approx (0.5).margin (0.01));
    CHECK (20.0 * std::log10 (after / before) == Approx (9.0).margin (0.1));
    CHECK (lowest > 0.45);
}

TEST_CASE ("Linear phase: another quality is a pending switch that changes the latency", "[linear]")
{
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    GraphicSolver solver, serviceSolver;
    std::array<double, kMaxBands> g {};
    g[10] = 4.0;
    e.designNow (curve (g), solver, LinearQuality::Standard);
    e.setTarget (true, LinearQuality::Max);
    REQUIRE (e.service (curve (g), serviceSolver));
    std::array<double, LinearPhaseEngine::kMaxChunk> z {}, w0 {}, w1 {}, d0 {}, d1 {};
    const double* in[2] = { z.data(), z.data() };
    double* wet[2] = { w0.data(), w1.data() };
    double* dry[2] = { d0.data(), d1.data() };
    for (int i = 0; i < 64 && ! e.switchPending(); ++i)
    {
        e.tick();
        e.process (in, wet, dry, 2, 32);
    }
    REQUIRE (e.switchPending());
    CHECK (e.latencySamples() == LinearPhaseEngine::latencyFor (kFs, LinearQuality::Standard));
    e.commitSwitch();
    CHECK (e.latencySamples() == LinearPhaseEngine::latencyFor (kFs, LinearQuality::Max));
    e.stopPlaying();
    CHECK (e.latencySamples() == 0);
}

TEST_CASE ("Linear phase engine allocates nothing while processing or designing", "[linear][realtime]")
{
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    GraphicSolver solver, serviceSolver;
    std::array<double, kMaxBands> g {};
    e.designNow (curve (g), solver, LinearQuality::High);
    std::array<double, LinearPhaseEngine::kMaxChunk> x {}, w0 {}, w1 {}, d0 {}, d1 {};
    x.fill (0.25);
    const double* in[2] = { x.data(), x.data() };
    double* wet[2] = { w0.data(), w1.data() };
    double* dry[2] = { d0.data(), d1.data() };
    g[5] = 3.0;
    zygote::eq::test::ScopedAllocationCounter counter;
    e.setTarget (true, LinearQuality::High);
    const bool served = e.service (curve (g), serviceSolver);
    for (int i = 0; i < 2000; ++i)
    {
        e.setTarget (true, LinearQuality::High);
        e.tick();
        e.process (in, wet, dry, 2, 32);
    }
    CHECK (counter.allocations() == 0);
    CHECK (served);
}

TEST_CASE ("Linear phase accuracy per quality (measurement)", "[.measure]")
{
    for (int q = 0; q < kNumLinearQualities; ++q)
    {
        Accuracy smooth, rough;
        for (const auto& t : zygote::eq::test::targetBattery (31, 12.0, 77u, 8))
        {
            const auto a = measure (static_cast<LinearQuality> (q), curve (t.gains, false));
            auto& w = t.name.rfind ("rough", 0) == 0 ? rough : smooth;
            w.low = std::max (w.low, a.low);
            w.mid = std::max (w.mid, a.mid);
            w.high = std::max (w.high, a.high);
        }
        UNSCOPED_INFO ("quality " << q << " smooth/fixed: " << smooth.low << " / " << smooth.mid << " / " << smooth.high
                                  << " dB; rough: " << rough.low << " / " << rough.mid << " / " << rough.high << " dB");

        // Pre-ringing of the vocal curve used for the screenshots (+2 dB 160 Hz, -3.5 dB 350 Hz, +4 dB 3.5 kHz,
        // +3 dB 12 kHz, high-pass 35 Hz 12 dB/oct): time before the main peak where the response first exceeds
        // -60 dB and -40 dB of the peak, and the accuracy on this curve.
        std::array<double, kMaxBands> vocal {};
        const auto& bl = bandLayout (LayoutId::Third31);
        for (int b = 0; b < 31; ++b)
        {
            const double lf = std::log2 (bl.centreHz[(size_t) b]);
            vocal[(size_t) b] = std::round (10.0 * (2.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (160.0)) / 0.5, 2.0))
                                                    - 3.5 * std::exp (-0.5 * std::pow ((lf - std::log2 (350.0)) / 0.45, 2.0))
                                                    + 4.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (3500.0)) / 0.6, 2.0))
                                                    + 3.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (12000.0)) / 0.5, 2.0)))) / 10.0;
        }
        auto pv = curve (vocal, false);
        pv.hpOn = true;
        pv.hpFreq = 35.0;
        pv.hpSlope = 12;
        LinearPhaseEngine e;
        e.prepare (kFs, 2);
        GraphicSolver solver;
        e.designNow (pv, solver, static_cast<LinearQuality> (q));
        const int latency = LinearPhaseEngine::latencyFor (kFs, static_cast<LinearQuality> (q));
        const auto h = impulseResponse (e, latency + LinearPhaseEngine::firLength (kFs, static_cast<LinearQuality> (q)));
        double peak = 0.0;
        for (double v : h)
            peak = std::max (peak, std::abs (v));
        auto firstAbove = [&] (double db) {
            for (size_t i = 0; i < h.size(); ++i)
                if (std::abs (h[i]) > peak * std::pow (10.0, db / 20.0))
                    return 1000.0 * (latency - (double) i) / kFs;
            return 0.0;
        };
        const auto acc = measure (static_cast<LinearQuality> (q), pv);
        UNSCOPED_INFO ("quality " << q << " vocal curve: pre-ringing above -60 dB " << firstAbove (-60.0) << " ms, above -40 dB "
                                  << firstAbove (-40.0) << " ms; error " << acc.low << " / " << acc.mid << " / " << acc.high << " dB");
    }
    CHECK (true);
}
TEST_CASE ("Natural phase: the analog magnitude and phase, delayed by 64 samples at 48 kHz", "[linear][natural]")
{
    std::array<double, kMaxBands> g {};
    for (int b = 0; b < 31; ++b)
        g[(size_t) b] = 6.0 * std::sin (0.7 * b);
    const auto p = curve (g, true);
    for (double fs : { 48000.0, 96000.0 })
    {
        LinearPhaseEngine e;
        e.prepare (fs, 2);
        GraphicSolver solver;
        e.designNow (p, solver, LinearQuality::High, true);
        const int delay = LinearPhaseEngine::naturalDelay (fs);
        CHECK (delay == (fs > 50000.0 ? 128 : 64));
        CHECK (e.latencySamples() == delay);
        CHECK (e.playingNatural());
        CHECK (e.playingQuality() == LinearQuality::High);
        const int n = LinearPhaseEngine::firLength (fs, LinearQuality::High);
        const auto h = impulseResponse (e, n + 64);
        GraphicSolver s2;
        const auto d = makeDesign (p, fs, s2);
        double worstDb = 0.0, worstDeg = 0.0;
        for (double f = 100.0; f <= 20000.0; f *= 1.05)
        {
            std::complex<double> acc;
            for (int t = 0; t < (int) h.size(); ++t)
                acc += h[(size_t) t] * std::polar (1.0, -kTwoPi * f * (t - delay) / fs);
            const auto want = d.analogResponse (f);
            INFO ("fs " << fs << ", f " << f);
            // Magnitude: the slider curve (the digital design at the centres, the analog filters between them).
            const double err = std::abs (20.0 * std::log10 (std::abs (acc)) - d.naturalMagnitudeDb (f, fs));
            if (err > worstDb)
                UNSCOPED_INFO ("  error " << err << " dB at " << f << " Hz");
            worstDb = std::max (worstDb, err);
            if (f < 15000.0 || fs > 50000.0) // the phase is the analog phase
                worstDeg = std::max (worstDeg, std::abs (std::arg (acc / want)) * 180.0 / kPi);
        }
        UNSCOPED_INFO ("natural phase at " << fs << " Hz: worst magnitude error " << worstDb << " dB, worst phase error " << worstDeg << " deg");
        CHECK (worstDb < 0.3);
        CHECK (worstDeg < 2.0);
        // The analog prototype has no cramping: at 15 kHz a minimum-phase IIR's phase differs from it.
        CHECK (std::isfinite (h[(size_t) delay]));
    }
}

TEST_CASE ("Natural phase: a fader placed on the left leaves the right channel a pure delay", "[linear][natural]")
{
    std::array<double, kMaxBands> g {};
    g[18] = 9.0;
    auto p = curve (g);
    p.routes[(size_t) static_cast<int> (LayoutId::Third31)][18] = FaderRoute::Left;
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    GraphicSolver solver;
    e.designNow (p, solver, LinearQuality::Standard, true);
    REQUIRE (e.playingIsMatrix());
    const int delay = LinearPhaseEngine::naturalDelay (kFs);
    CHECK (e.latencySamples() == delay);
    // Impulse on the right channel only: the left output must stay silent, the right one a delayed impulse.
    std::array<double, LinearPhaseEngine::kMaxChunk> zero {}, imp {}, w0 {}, w1 {}, d0 {}, d1 {};
    const double* in[2] = { zero.data(), imp.data() };
    double* wet[2] = { w0.data(), w1.data() };
    double* dry[2] = { d0.data(), d1.data() };
    double leftLeak = 0.0, rightOff = 0.0, rightAt = 0.0;
    for (int pos = 0; pos < 4096 + 256; pos += 32)
    {
        for (int i = 0; i < 32; ++i)
            imp[(size_t) i] = (pos + i == 0) ? 1.0 : 0.0;
        e.tick();
        e.process (in, wet, dry, 2, 32);
        for (int i = 0; i < 32; ++i)
        {
            leftLeak = std::max (leftLeak, std::abs (w0[(size_t) i]));
            if (pos + i == delay)
                rightAt = w1[(size_t) i];
            else
                rightOff = std::max (rightOff, std::abs (w1[(size_t) i]));
        }
    }
    CHECK (leftLeak < 1.0e-9);
    CHECK (rightAt == Approx (1.0).margin (1.0e-9));
    CHECK (rightOff < 1.0e-9);
}

TEST_CASE ("Short qualities: latency half the length, the curve holds where the FIR resolves it", "[linear]")
{
    std::array<double, kMaxBands> g {};
    for (int b = 0; b < 31; ++b)
        g[(size_t) b] = 5.0 * std::sin (0.35 * b + 0.4);
    const auto p = curve (g);
    struct Case { LinearQuality q; int taps; double fromHz; };
    for (const auto& c : { Case { LinearQuality::Low, 2048, 600.0 }, Case { LinearQuality::Lower, 1024, 1200.0 },
                           Case { LinearQuality::Lowest, 512, 2500.0 } })
    {
        CHECK (LinearPhaseEngine::firLength (kFs, c.q) == c.taps);
        CHECK (LinearPhaseEngine::latencyFor (kFs, c.q) == c.taps / 2);
        CHECK (LinearPhaseEngine::firLength (96000.0, c.q) == 2 * c.taps);
        LinearPhaseEngine e;
        e.prepare (kFs, 2);
        GraphicSolver solver;
        e.designNow (p, solver, c.q);
        CHECK (e.latencySamples() == c.taps / 2);
        const auto h = impulseResponse (e, c.taps + 64);
        GraphicSolver s2;
        const auto d = makeDesign (p, kFs, s2);
        double worst = 0.0;
        for (double f = c.fromHz; f <= 20000.0; f *= 1.05)
            worst = std::max (worst, std::abs (responseDb (h, f, kFs) - d.magnitudeDb (f, kFs)));
        UNSCOPED_INFO ("quality " << c.taps << " taps: worst error above " << c.fromHz << " Hz " << worst << " dB");
        CHECK (worst < 1.0);
    }
    CHECK (LinearPhaseEngine::maxFirLength (kFs) == 32768);
    CHECK (LinearPhaseEngine::maxFirLength (192000.0) == 4 * 32768);
}
