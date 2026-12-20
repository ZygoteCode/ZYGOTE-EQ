#include "DSP/Core/Fft.h"
#include "DSP/EqProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TargetSets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
std::vector<float> noise (int n, unsigned seed, float amplitude = 0.25f)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-amplitude, amplitude);
    std::vector<float> v ((std::size_t) n);
    for (auto& x : v)
        x = u (rng);
    return v;
}

EqParameters precisionSetting (unsigned seed)
{
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.mode = BandMode::Precision;
    const auto battery = zygote::eq::test::targetBattery (31, 12.0, seed, 3);
    p.gains[(std::size_t) LayoutId::Third31] = battery[9].gains; // a random smooth curve
    return p;
}

void processStereo (EqProcessor& eq, std::vector<float>& l, std::vector<float>& r, int start, int count)
{
    float* ch[2] = { l.data() + start, r.data() + start };
    eq.process (ch, 2, count);
}
} // namespace

TEST_CASE ("Flat settings are a bit-exact pass-through", "[processor]")
{
    EqProcessor eq;
    eq.setParameters (EqParameters {});
    eq.prepare (48000.0, 512, 2);
    auto l = noise (48000, 1), r = noise (48000, 2);
    const auto l0 = l, r0 = r;
    for (int s = 0; s < 48000; s += 512)
        processStereo (eq, l, r, s, std::min (512, 48000 - s));
    CHECK (l == l0);
    CHECK (r == r0);
    CHECK (eq.getLatencySamples() == 0);
}

TEST_CASE ("The audio path realises exactly the displayed design", "[processor]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    auto p = precisionSetting (21u);
    p.hpOn = true;
    p.hpFreq = 40.0;
    p.hpSlope = 18;
    p.lpOn = true;
    p.lpFreq = 15000.0;
    p.lpSlope = 12;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 4096, 1);

    constexpr int order = 17, n = 1 << order;
    std::vector<float> impulse ((std::size_t) n, 0.0f);
    impulse[0] = 1.0f;
    float* ch[1] = { impulse.data() };
    for (int s = 0; s < n; s += 4096)
    {
        float* block[1] = { impulse.data() + s };
        eq.process (block, 1, 4096);
    }
    (void) ch;
    std::vector<double> ir (impulse.begin(), impulse.end());
    RealFft fft (order);
    std::vector<std::complex<double>> bins ((std::size_t) fft.numBins());
    fft.forward (ir.data(), bins.data());

    GraphicSolver solver;
    const auto design = makeDesign (p, fs, solver);
    double worst = 0.0;
    for (double f = 20.0; f < 0.45 * fs; f *= 1.05)
    {
        const int k = (int) std::lround (f * n / fs);
        const double fk = k * fs / n;
        const double measured = 20.0 * std::log10 (std::abs (bins[(std::size_t) k]));
        const double predicted = design.magnitudeDb (fk, fs);
        if (predicted > -60.0) // float output resolution limits the comparison deep in the stop bands
            worst = std::max (worst, std::abs (measured - predicted));
    }
    INFO ("fs " << fs << " worst deviation " << worst << " dB");
    CHECK (worst < 0.01);
}

TEST_CASE ("Output does not depend on the host block size", "[processor][realtime]")
{
    const int total = 96000;
    auto lA = noise (total, 3), rA = noise (total, 4);
    auto lB = lA, rB = rA;
    auto p1 = precisionSetting (5u);
    auto p2 = p1;
    p2.layout = LayoutId::Octave10;                      // structural change (cross-fade)
    p2.gains[(std::size_t) LayoutId::Octave10][3] = 9.0;
    p2.hpOn = true;
    const int changeAt = 30000;

    EqProcessor a, b;
    a.setParameters (p1);
    b.setParameters (p1);
    a.prepare (48000.0, 1024, 2);
    b.prepare (48000.0, 1024, 2);

    processStereo (a, lA, rA, 0, changeAt);
    a.setParameters (p2);
    processStereo (a, lA, rA, changeAt, total - changeAt);

    std::mt19937 rng (11);
    std::uniform_int_distribution<int> sizes (1, 700);
    int pos = 0;
    bool changed = false;
    while (pos < total)
    {
        int n = std::min (sizes (rng), total - pos);
        if (! changed && pos + n > changeAt)
            n = changeAt - pos;
        if (! changed && pos == changeAt)
        {
            b.setParameters (p2);
            changed = true;
            continue;
        }
        processStereo (b, lB, rB, pos, n);
        pos += n;
    }
    CHECK (lA == lB);
    CHECK (rA == rB);
}

TEST_CASE ("Processing allocates nothing, including solves and structural cross-fades", "[processor][realtime]")
{
    EqProcessor eq;
    eq.setParameters (precisionSetting (8u));
    eq.prepare (48000.0, 256, 2);
    auto l = noise (48000, 9), r = noise (48000, 10);
    auto p = precisionSetting (8u);
    zygote::eq::test::ScopedAllocationCounter counter;
    for (int s = 0, i = 0; s < 48000; s += 256, ++i)
    {
        if (i % 20 == 5)
        {
            p.gains[(std::size_t) LayoutId::Third31][(std::size_t) (i % 31)] = (i % 7) - 3.0;
            p.layout = (i % 60 == 5) ? LayoutId::TwoThirds15 : LayoutId::Third31;
            p.stereo = (i % 80 == 25) ? StereoMode::Mid : StereoMode::Stereo;
            eq.setParameters (p);
        }
        processStereo (eq, l, r, s, std::min (256, 48000 - s));
    }
    CHECK (counter.allocations() == 0);
}

TEST_CASE ("A band gain sweep produces no clicks (smoothing)", "[processor]")
{
    const double fs = 48000.0;
    EqProcessor eq;
    EqParameters p;
    p.mode = BandMode::Classic;
    eq.setParameters (p);
    eq.prepare (fs, 64, 1);
    const int total = (int) fs;
    std::vector<float> y ((std::size_t) total);
    const double w = kTwoPi * 1000.0 / fs;
    for (int n = 0; n < total; ++n)
        y[(std::size_t) n] = (float) (0.2 * std::sin (w * n));
    for (int s = 0; s < total; s += 64)
    {
        // Linear sweep of the 1 kHz band from -12 to +12 dB over the first half second, block by block.
        const double t = std::min (1.0, (double) s / (0.5 * fs));
        p.gains[(std::size_t) LayoutId::Third31][17] = -12.0 + 24.0 * t;
        eq.setParameters (p);
        float* ch[1] = { y.data() + s };
        eq.process (ch, 1, 64);
    }
    // Second difference of a sine of amplitude A is bounded by A w^2; the band reaches +12 dB (x 3.98).
    const double bound = 0.2 * 3.99 * w * w;
    double worst = 0.0;
    for (int n = 2; n < total; ++n)
        worst = std::max (worst, std::abs ((double) y[(std::size_t) n] - 2.0 * y[(std::size_t) n - 1] + y[(std::size_t) n - 2]));
    INFO ("max second difference " << worst << ", sine bound " << bound);
    CHECK (worst < 1.25 * bound);
}

TEST_CASE ("Stereo modes process only the selected component", "[processor]")
{
    for (auto mode : { StereoMode::Mid, StereoMode::Side, StereoMode::Left, StereoMode::Right })
    {
        EqProcessor eq;
        auto p = precisionSetting (13u);
        p.stereo = mode;
        eq.setParameters (p);
        eq.prepare (48000.0, 512, 2);
        auto l = noise (24000, 14);
        std::vector<float> r;
        if (mode == StereoMode::Mid || mode == StereoMode::Side)
            r = l;                // L = R: the side signal is zero
        else
            r = noise (24000, 15);
        const auto l0 = l, r0 = r;
        processStereo (eq, l, r, 0, 24000);
        switch (mode)
        {
            case StereoMode::Mid:   CHECK (l == r); CHECK (l != l0); break;
            case StereoMode::Side:  CHECK (l == l0); CHECK (r == r0); break; // zero side stays zero
            case StereoMode::Left:  CHECK (r == r0); CHECK (l != l0); break;
            case StereoMode::Right: CHECK (l == l0); CHECK (r != r0); break;
            default: break;
        }
    }
}

TEST_CASE ("Extreme settings stay finite at every supported sample rate", "[processor][stability]")
{
    const double fs = GENERATE (44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0);
    EqProcessor eq;
    EqParameters p;
    for (int l = 0; l < kNumLayouts; ++l)
        for (int b = 0; b < kMaxBands; ++b)
            p.gains[(std::size_t) l][(std::size_t) b] = (b % 2 == 0) ? kMaxSliderDb : -kMaxSliderDb;
    p.mode = BandMode::Musical;
    p.width = 2.0;
    p.scale = 2.0;
    p.hpOn = p.lpOn = true;
    p.hpFreq = 1000.0;
    p.lpFreq = 1100.0;
    p.hpSlope = p.lpSlope = 48;
    eq.setParameters (p);
    eq.prepare (fs, 512, 2);
    auto l = noise ((int) fs, 17, 1.0f), r = noise ((int) fs, 18, 1.0f);
    processStereo (eq, l, r, 0, (int) fs / 2);
    p.mode = BandMode::Precision;
    p.layout = LayoutId::Octave10;
    p.hpOn = false;
    p.lpFreq = 0.49 * fs;
    eq.setParameters (p);
    processStereo (eq, l, r, (int) fs / 2, (int) fs - (int) fs / 2);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        REQUIRE (std::isfinite (l[i]));
        REQUIRE (std::isfinite (r[i]));
    }
    // Silence in, silence out (no limit cycles or denormal noise).
    std::vector<float> zl (4096, 0.0f), zr (4096, 0.0f);
    eq.reset();
    processStereo (eq, zl, zr, 0, 4096);
    for (float v : zl)
        REQUIRE (v == 0.0f);
}

TEST_CASE ("Structural changes cross-fade without discontinuities", "[processor]")
{
    const double fs = 48000.0;
    EqProcessor eq;
    auto p = precisionSetting (31u);
    eq.setParameters (p);
    eq.prepare (fs, 256, 1);
    const int total = 24000;
    std::vector<float> y ((std::size_t) total);
    const double w = kTwoPi * 200.0 / fs;
    for (int n = 0; n < total; ++n)
        y[(std::size_t) n] = (float) (0.2 * std::sin (w * n));
    double steady = 0.0, during = 0.0;
    bool sawFade = false;
    for (int s = 0; s < total; s += 256)
    {
        if (s == 12032)
        {
            p.layout = LayoutId::Octave10; // same flat-ish curve in another layout
            p.hpOn = true;
            p.hpFreq = 20.0;
            eq.setParameters (p);
        }
        const int count = std::min (256, total - s);
        float* ch[1] = { y.data() + s };
        eq.process (ch, 1, count);
        sawFade = sawFade || eq.isCrossfading();
        for (int n = std::max (s, 1); n < s + count; ++n)
        {
            const double d = std::abs ((double) y[(std::size_t) n] - y[(std::size_t) n - 1]);
            (s >= 12032 ? during : steady) = std::max (s >= 12032 ? during : steady, n > 2000 ? d : 0.0);
        }
    }
    CHECK (sawFade);
    INFO ("max step steady " << steady << ", around the change " << during);
    CHECK (during < 2.5 * steady);
}

TEST_CASE ("Bypass returns the exact input after its fade", "[processor]")
{
    EqProcessor eq;
    auto p = precisionSetting (40u);
    eq.setParameters (p);
    eq.prepare (48000.0, 480, 2);
    auto l = noise (48000, 41), r = noise (48000, 42);
    processStereo (eq, l, r, 0, 4800);
    p.bypass = true;
    eq.setParameters (p);
    const auto l0 = l, r0 = r;
    processStereo (eq, l, r, 4800, 48000 - 4800);
    for (int n = 4800 + 2000; n < 48000; ++n)
    {
        REQUIRE (l[(std::size_t) n] == l0[(std::size_t) n]);
        REQUIRE (r[(std::size_t) n] == r0[(std::size_t) n]);
    }
}
