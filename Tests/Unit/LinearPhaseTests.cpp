#include "DSP/PhaseEngine/LinearPhaseEngine.h"
#include "Support/AllocationCounter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <memory>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
constexpr double kFs = 48000.0;

EqParameters curve (double midGain = 0.0, bool cuts = false)
{
    auto p = setting ({ band (BandShape::Bell, 1000.0, midGain, 1.0), band (BandShape::Bell, 180.0, midGain == 0.0 ? 0.0 : -4.0, 1.5),
                        band (BandShape::HighShelf, 7000.0, midGain == 0.0 ? 0.0 : 5.0, 0.7071) });
    if (cuts)
    {
        p.bands[3] = band (BandShape::LowCut, 40.0, 0.0, 0.7071, 24);
        p.bands[4] = band (BandShape::HighCut, 15000.0, 0.0, 0.7071, 12);
    }
    return p;
}

/** Runs an impulse through the engine and returns `length` samples of channel 0's wet output. */
std::vector<double> engineResponse (LinearPhaseEngine& e, int length)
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

} // namespace

TEST_CASE ("Linear phase: symmetric response centred on the latency, magnitude of the design", "[linear]")
{
    const auto p = curve (6.0, true);
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    e.designNow (p, LinearQuality::High);
    const int latency = LinearPhaseEngine::latencyFor (kFs, LinearQuality::High);
    CHECK (latency == 8192 / 2); // direct head: no block latency
    CHECK (e.latencySamples() == latency);
    const auto h = engineResponse (e, latency + 8192);
    // Symmetric around the latency (linear phase), peak at the latency.
    double worst = 0.0, peak = 0.0;
    for (int k = 1; k < 4096; ++k)
        worst = std::max (worst, std::abs (h[(size_t) (latency + k)] - h[(size_t) (latency - k)]));
    for (double v : h)
        peak = std::max (peak, std::abs (v));
    CHECK (worst < 1.0e-9 * peak);
    CHECK (std::abs (h[(size_t) latency]) == Approx (peak));
    // Magnitude: the design's, within the measured accuracy of the High quality above 100 Hz.
    const auto d = makeDesign (p, kFs);
    for (double f = 35.0; f <= 20000.0; f *= 1.1)
    {
        INFO ("f " << f);
        CHECK (responseDb (h, f, kFs) == Approx (d.magnitudeDb (f, StereoMode::Stereo, true)).margin (0.1));
    }
}

TEST_CASE ("Linear phase: a new response takes over by cross-fade, without a gap", "[linear]")
{
    LinearPhaseEngine e;
    e.prepare (kFs, 1);
    const auto flat = curve();
    const auto boost = setting ({ band (BandShape::Bell, 1000.0, 9.0, 1.0) });
    e.designNow (flat, LinearQuality::Standard);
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
            served = e.service (boost);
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
    e.designNow (curve (4.0), LinearQuality::Standard);
    e.setTarget (true, LinearQuality::Max);
    REQUIRE (e.service (curve (4.0)));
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

TEST_CASE ("Linear phase engine allocates nothing while processing", "[linear][realtime]")
{
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    e.designNow (curve(), LinearQuality::High);
    std::array<double, LinearPhaseEngine::kMaxChunk> x {}, w0 {}, w1 {}, d0 {}, d1 {};
    x.fill (0.25);
    const double* in[2] = { x.data(), x.data() };
    double* wet[2] = { w0.data(), w1.data() };
    double* dry[2] = { d0.data(), d1.data() };
    e.setTarget (true, LinearQuality::High);
    const bool served = e.service (curve (3.0)); // the service thread may allocate, the audio thread never
    zygote::eq::test::ScopedAllocationCounter counter;
    for (int i = 0; i < 2000; ++i)
    {
        e.setTarget (true, LinearQuality::High);
        e.tick();
        e.process (in, wet, dry, 2, 32);
    }
    CHECK (counter.allocations() == 0);
    CHECK (served);
}

TEST_CASE ("Narrow low bands keep their height: the FIR is corrected where its window smooths them", "[linear]")
{
    for (bool natural : { false, true })
        for (double f0 : { 45.0, 90.0, 160.0 })
            for (double gain : { -9.0, 9.0 })
            {
                const auto p = setting ({ band (BandShape::Bell, f0, gain, 4.0) });
                LinearPhaseEngine e;
                e.prepare (kFs, 2);
                e.designNow (p, LinearQuality::High, natural);
                auto realised = std::make_unique<LinearPhaseEngine::Realised>();
                auto& r = *realised;
                e.getRealised (r);
                REQUIRE (r.valid);
                const auto h = engineResponse (e, e.latencySamples() + 8192);
                INFO ((natural ? "natural " : "linear ") << f0 << " Hz " << gain << " dB, worst " << r.worstPointDb);
                CHECK (responseDb (h, f0, kFs) == Approx (gain).margin (0.35));
                CHECK (std::abs (responseDb (h, 2000.0, kFs)) < 0.05); // and the rest of the spectrum stays where it was
            }
}

TEST_CASE ("What the graph draws in the FIR phases is measured on the taps that play", "[linear][one-to-one]")
{
    std::mt19937 rng (12);
    for (int n = 0; n < 6; ++n)
    {
        auto p = randomSetting (rng, 6, n % 2 == 1);
        for (auto& b : p.bands)
            b.gainDb *= 0.6;
        const bool natural = n % 3 == 0;
        LinearPhaseEngine e;
        e.prepare (kFs, 2);
        e.designNow (p, LinearQuality::Low, natural);
        auto r = std::make_unique<LinearPhaseEngine::Realised>();
        e.getRealised (*r);
        REQUIRE (r->valid);
        CHECK (r->has[0] != p.hasPlacedBands());
        // The engine's own output for a mid and a side impulse.
        const int length = e.latencySamples() + 2048;
        for (auto mode : { StereoMode::Mid, StereoMode::Side })
        {
            e.reset();
            std::vector<double> h ((size_t) length);
            std::array<double, LinearPhaseEngine::kMaxChunk> in0 {}, in1 {}, w0 {}, w1 {}, d0 {}, d1 {};
            const double* in[2] = { in0.data(), in1.data() };
            double* wet[2] = { w0.data(), w1.data() };
            double* dry[2] = { d0.data(), d1.data() };
            const double sign = mode == StereoMode::Mid ? 1.0 : -1.0;
            for (int pos = 0; pos < length; pos += 32)
            {
                in0.fill (0.0);
                in1.fill (0.0);
                if (pos == 0)
                {
                    in0[0] = 1.0;
                    in1[0] = sign;
                }
                e.tick();
                e.process (in, wet, dry, 2, 32);
                for (int i = 0; i < 32 && pos + i < length; ++i)
                    h[(size_t) (pos + i)] = 0.5 * (w0[(size_t) i] + sign * w1[(size_t) i]);
            }
            const auto k = (std::size_t) (r->has[0] ? 0 : static_cast<int> (mode));
            double worst = 0.0;
            for (int i = 3; i < LinearPhaseEngine::Realised::kPoints; i += 13)
            {
                const double f = r->hz[(size_t) i];
                if (r->db[k][(size_t) i] > -50.0f && f < 23000.0)
                    worst = std::max (worst, std::abs (responseDb (h, f, kFs) - r->db[k][(size_t) i]));
            }
            INFO ("case " << n << (natural ? " natural" : " linear") << (mode == StereoMode::Mid ? " mid" : " side") << " worst " << worst << " dB");
            CHECK (worst < 0.02);
        }
    }
}

TEST_CASE ("Natural phase: the analog magnitude and phase, delayed by 64 samples at 48 kHz", "[linear][natural]")
{
    const auto p = curve (6.0, true);
    LinearPhaseEngine e;
    e.prepare (kFs, 2);
    e.designNow (p, LinearQuality::Max, true);
    CHECK (e.latencySamples() == 64);
    const auto h = engineResponse (e, 16384 + 64);
    const auto d = makeDesign (p, kFs);
    for (double f = 60.0; f < 20000.0; f *= 1.3)
    {
        std::complex<double> acc (0.0, 0.0);
        for (std::size_t i = 0; i < h.size(); ++i)
            acc += h[i] * std::polar (1.0, -kTwoPi * f * ((double) i - 64.0) / kFs);
        const auto want = d.analogResponse (f);
        INFO ("f " << f);
        CHECK (20.0 * std::log10 (std::abs (acc) / std::abs (want)) == Approx (0.0).margin (0.1));
        CHECK (std::abs (std::arg (acc / want)) * 180.0 / kPi < 1.0);
    }
}
