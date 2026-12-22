#include "DSP/Core/MathUtils.h"
#include "DSP/Core/SimdDot.h"
#include "DSP/Dynamics/DynamicFaders.h"
#include "DSP/Dynamics/DynamicKernel.h"
#include "DSP/EqProcessor.h"
#include "DSP/Filters/Biquad.h"
#include "DSP/Filters/BiquadDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <chrono>
#include <cstring>
#include <memory>
#include <random>
#include <utility>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
std::vector<double> pink (int n, unsigned seed, double scale)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<double> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = scale * (b0 + b1 + b2 + w * 0.1848);
    }
    return v;
}

struct Run
{
    double meanGain = 0.0, minGain = 0.0;
};

/** Mono run of one dynamic fader set: the band's mean and lowest gain after the first second. */
Run run (DynamicDetection detection, double thresholdDb, double rangeDb, int band, const std::vector<double>& signal, double fs = 48000.0)
{
    DynamicFaders d;
    d.prepare (fs);
    DynamicSettings s;
    s.enabled = true;
    s.detection = detection;
    s.thresholdDb = thresholdDb;
    std::array<double, kMaxBands> ranges {};
    ranges[(size_t) band] = rangeDb;
    Run r;
    double sum = 0.0;
    int count = 0;
    for (size_t n = 0; n < signal.size(); ++n)
    {
        if (n % DynamicFaders::kInterval == 0)
        {
            d.configure (LayoutId::Third31, s, ranges);
            d.tick();
        }
        double x = signal[n];
        d.process (signal[n], &x, 1);
        if (n > (size_t) fs)
        {
            sum += d.gainDb (band);
            ++count;
            r.minGain = std::min (r.minGain, d.gainDb (band));
        }
    }
    r.meanGain = sum / std::max (1, count);
    return r;
}
} // namespace

TEST_CASE ("Dynamic faders: relative detection cuts a resonance, not plain pink noise", "[dynamics]")
{
    const double fs = 48000.0;
    const int band = 17; // 1 kHz on the one-third-octave grid
    const double f0 = bandLayout (LayoutId::Third31).centreHz[(size_t) band];
    auto noise = pink ((int) (6 * fs), 4u, 0.05);
    auto resonant = noise;
    Biquad res;
    res.setCoefficients (design::peakingMatched (f0, 4.3, 12.0, fs));
    for (auto& x : resonant)
        x = res.process (x);
    const auto clean = run (DynamicDetection::Relative, 3.0, -9.0, band, noise);
    const auto cut = run (DynamicDetection::Relative, 3.0, -9.0, band, resonant);
    INFO ("mean gain: pink " << clean.meanGain << " dB, resonance " << cut.meanGain << " dB");
    CHECK (clean.meanGain > -1.0);
    CHECK (cut.meanGain < -4.0);
}

TEST_CASE ("Dynamic faders: temporal detection acts on a surge of the band and returns", "[dynamics]")
{
    const double fs = 48000.0;
    const int band = 20; // 2 kHz
    const double f0 = bandLayout (LayoutId::Third31).centreHz[(size_t) band];
    auto signal = pink ((int) (8 * fs), 6u, 0.05);
    // A tone burst at the band centre from 4 s to 5 s, 12 dB above the band's share of the noise.
    for (size_t n = (size_t) (4 * fs); n < (size_t) (5 * fs); ++n)
        signal[n] += 0.05 * std::sin (2.0 * kPi * f0 * (double) n / fs);
    DynamicFaders d;
    d.prepare (fs);
    DynamicSettings s;
    s.enabled = true;
    s.detection = DynamicDetection::Temporal;
    s.thresholdDb = 3.0;
    std::array<double, kMaxBands> ranges {};
    ranges[(size_t) band] = -6.0;
    double before = 0.0, during = 0.0, after = 0.0;
    for (size_t n = 0; n < signal.size(); ++n)
    {
        if (n % DynamicFaders::kInterval == 0)
        {
            d.configure (LayoutId::Third31, s, ranges);
            d.tick();
        }
        double x = signal[n];
        d.process (signal[n], &x, 1);
        if (n == (size_t) (3.9 * fs))
            before = d.gainDb (band);
        if (n == (size_t) (4.5 * fs))
            during = d.gainDb (band);
        if (n == (size_t) (7.9 * fs))
            after = d.gainDb (band);
    }
    INFO ("before " << before << ", during " << during << ", after " << after);
    CHECK (before > -1.0);
    CHECK (during < -3.0);
    CHECK (after > -1.0);
}

TEST_CASE ("Dynamic faders: absolute detection and an exact gain at the band centre", "[dynamics]")
{
    const double fs = 48000.0;
    const int band = 17;
    const double f0 = bandLayout (LayoutId::Third31).centreHz[(size_t) band];
    std::vector<double> tone ((size_t) (3 * fs));
    for (size_t n = 0; n < tone.size(); ++n)
        tone[n] = 0.3 * std::sin (2.0 * kPi * f0 * (double) n / fs);
    // Far above the threshold: the whole range.
    DynamicFaders d;
    d.prepare (fs);
    DynamicSettings s;
    s.enabled = true;
    s.detection = DynamicDetection::Absolute;
    s.thresholdDb = -40.0;
    std::array<double, kMaxBands> ranges {};
    ranges[(size_t) band] = -6.0;
    double inPower = 0.0, outPower = 0.0;
    for (size_t n = 0; n < tone.size(); ++n)
    {
        if (n % DynamicFaders::kInterval == 0)
        {
            d.configure (LayoutId::Third31, s, ranges);
            d.tick();
        }
        double x = tone[n];
        d.process (tone[n], &x, 1);
        if (n > (size_t) (2 * fs))
        {
            inPower += tone[n] * tone[n];
            outPower += x * x;
        }
    }
    INFO ("band gain " << d.gainDb (band) << " dB, measured " << 10.0 * std::log10 (outPower / inPower) << " dB");
    CHECK (d.gainDb (band) == Approx (-6.0).margin (0.01));
    CHECK (10.0 * std::log10 (outPower / inPower) == Approx (-6.0).margin (0.05)); // exact at the centre (zero-phase band-pass)
}

TEST_CASE ("Dynamic faders: off, or every range 0, leaves the equalizer bit for bit unchanged", "[dynamics]")
{
    auto render = [] (bool on, double range) {
        EqParameters p;
        p.gains[(size_t) static_cast<int> (LayoutId::Third31)][10] = 4.0;
        p.dynamics.enabled = on;
        p.dynamicRange[(size_t) static_cast<int> (LayoutId::Third31)][12] = range;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (48000.0, 256, 2);
        std::mt19937 rng (3u);
        std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> out;
        std::vector<float> l (256), r (256);
        float* ptr[2] = { l.data(), r.data() };
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < 256; ++i)
            {
                l[(size_t) i] = u (rng);
                r[(size_t) i] = u (rng);
            }
            eq.process (ptr, 2, 256);
            out.insert (out.end(), l.begin(), l.end());
            out.insert (out.end(), r.begin(), r.end());
        }
        return out;
    };
    const auto reference = render (false, 0.0);
    CHECK (render (false, -6.0) == reference); // ranges set, dynamics off
    CHECK (render (true, 0.0) == reference);   // dynamics on, every range 0
    CHECK (render (true, -6.0) != reference);  // and it does act when asked
}

TEST_CASE ("Dynamic faders: the AVX2 kernel gives the scalar kernel's results bit for bit", "[dynamics][simd]")
{
    if (! simd::hasAvx2())
        SKIP ("no AVX2 on this machine");
    std::mt19937 rng (12u);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    for (int trial = 0; trial < 50; ++trial)
    {
        auto a = std::make_unique<DynamicBank>();
        const int groups = 1 + (int) (rng() % 8u);
        for (int i = 0; i < 4 * groups; ++i)
        {
            a->b0[i] = 0.01 * u (rng); a->b1[i] = 0.0; a->b2[i] = -a->b0[i];
            a->a1[i] = -1.9 + 0.05 * u (rng); a->a2[i] = 0.95;
            a->aEnv[i] = 0.999; a->c1[i] = 0.9; a->c2[i] = 0.05 * (1.0 + u (rng)); a->c3[i] = 0.002;
            a->m0[i] = 0.01 * u (rng); a->m1[i] = 0.5 * u (rng); a->m2[i] = 0.1 * u (rng);
            a->kNow[i] = 0.3 * u (rng); a->kStep[i] = 0.001 * u (rng);
        }
        auto b = std::make_unique<DynamicBank> (*a);
        for (int n = 0; n < 500; ++n)
        {
            const double det = u (rng);
            double la[2] = { u (rng), u (rng) };
            double lb[2] = { la[0], la[1] };
            const int lanes = 1 + n % 2;
            dynamicKernelScalar (*a, groups, 0.9999, det, la, lanes);
            dynamicKernelAvx2 (*b, groups, 0.9999, det, lb, lanes);
            REQUIRE (la[0] == lb[0]);
            REQUIRE (la[1] == lb[1]);
        }
        CHECK (std::memcmp (a.get(), b.get(), sizeof (DynamicBank)) == 0);
    }
}

TEST_CASE ("Dynamic faders: cost of 31 dynamic faders (measurement)", "[.perf]")
{
    for (int variant = 0; variant < 3; ++variant)
    {
        simd::setAvx2Allowed (variant != 1);
        EqParameters p;
        std::mt19937 rng (7u);
        std::uniform_real_distribution<double> g (-6.0, 6.0);
        for (auto& v : p.gains[(size_t) static_cast<int> (LayoutId::Third31)])
            v = g (rng);
        p.dynamics.enabled = variant != 2;
        p.dynamics.thresholdDb = -3.0;
        for (auto& v : p.dynamicRange[(size_t) static_cast<int> (LayoutId::Third31)])
            v = -6.0;
        double best = 1.0e9;
        for (int run = 0; run < 3; ++run)
        {
            EqProcessor eq;
            eq.setParameters (p);
            eq.prepare (48000.0, 256, 2);
            std::vector<float> l (256), r (256);
            float* ptr[2] = { l.data(), r.data() };
            std::uniform_real_distribution<float> u (-0.5f, 0.5f);
            double seconds = 0.0;
            for (int b = 0; b < 48000 * 10 / 256; ++b)
            {
                for (int i = 0; i < 256; ++i)
                {
                    l[(size_t) i] = u (rng);
                    r[(size_t) i] = u (rng);
                }
                const auto t0 = std::chrono::steady_clock::now();
                eq.process (ptr, 2, 256);
                seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            }
            best = std::min (best, seconds);
        }
        const char* names[3] = { "dynamics AVX2", "dynamics scalar", "static only" };
        WARN (names[variant] << ": " << 100.0 * best / 10.0 << " % of a core");
    }
    simd::setAvx2Allowed (true);
}

namespace
{
/** Steady sine (left = a, right = b) through the equalizer; output level of each channel in dB re 1. */
std::pair<double, double> placementGainsDb (const EqParameters& p, double f, double a, double b)
{
    const double fs = 48000.0;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 256, 2);
    GraphicSolver service;
    const int total = (int) (2.5 * fs);
    std::vector<float> l (256), r (256);
    float* ptr[2] = { l.data(), r.data() };
    double inL = 0.0, inR = 0.0, outL = 0.0, outR = 0.0;
    for (int at = 0; at < total; at += 256)
    {
        eq.serviceLinearPhase (eq.getParameters(), service);
        for (int i = 0; i < 256; ++i)
        {
            const double s = std::sin (2.0 * kPi * f * (double) (at + i) / fs);
            l[(size_t) i] = (float) (a * s);
            r[(size_t) i] = (float) (b * s);
        }
        eq.process (ptr, 2, 256);
        if (at > total / 2)
            for (int i = 0; i < 256; ++i)
            {
                const double s = std::sin (2.0 * kPi * f * (double) (at + i) / fs);
                inL += (a * s) * (a * s);
                inR += (b * s) * (b * s);
                outL += (double) l[(size_t) i] * l[(size_t) i];
                outR += (double) r[(size_t) i] * r[(size_t) i];
            }
    }
    auto db = [] (double num, double den) { return den > 0.0 ? 10.0 * std::log10 (std::max (num, 1.0e-30) / den) : 0.0; };
    return { db (outL, inL), db (outR, inR) };
}
} // namespace

TEST_CASE ("Per-fader placement: a fader on Side, Mid, Left in minimum and linear phase", "[placement]")
{
    const int band = 17; // 1 kHz
    const double f = bandLayout (LayoutId::Third31).centreHz[(size_t) band];
    const auto layout = (size_t) static_cast<int> (LayoutId::Third31);
    for (int phase = 0; phase < 2; ++phase)
    {
        EqParameters p;
        p.phase = phase == 0 ? PhaseMode::Minimum : PhaseMode::Linear;
        p.gains[layout][(size_t) band] = 12.0;
        p.routes[layout][(size_t) band] = FaderRoute::Side;
        // Side only: a mono signal passes, an anti-phase one gets +12 dB.
        const auto mono = placementGainsDb (p, f, 0.25, 0.25);
        const auto anti = placementGainsDb (p, f, 0.25, -0.25);
        INFO ((phase == 0 ? "minimum" : "linear") << " phase: Side, mono " << mono.first << " / " << mono.second << ", anti-phase "
                                                 << anti.first << " / " << anti.second);
        CHECK (std::abs (mono.first) < 0.1);
        CHECK (std::abs (mono.second) < 0.1);
        CHECK (anti.first == Approx (12.0).margin (0.15));
        CHECK (anti.second == Approx (12.0).margin (0.15));

        // Mid +6 and Side -6 at the same frequency on neighbouring faders.
        EqParameters q;
        q.phase = p.phase;
        q.gains[layout][(size_t) band] = 6.0;
        q.routes[layout][(size_t) band] = FaderRoute::Mid;
        q.gains[layout][(size_t) band + 3] = -6.0;
        q.routes[layout][(size_t) band + 3] = FaderRoute::Side; // 2 kHz
        const auto midMono = placementGainsDb (q, f, 0.25, 0.25);
        const auto sideAnti = placementGainsDb (q, bandLayout (LayoutId::Third31).centreHz[(size_t) band + 3], 0.25, -0.25);
        INFO ("mid at 1 kHz on mono " << midMono.first << ", side at 2 kHz on anti-phase " << sideAnti.first);
        CHECK (midMono.first == Approx (6.0).margin (0.15));
        CHECK (sideAnti.first == Approx (-6.0).margin (0.15));

        // Left only: the right channel is untouched.
        EqParameters lp;
        lp.phase = p.phase;
        lp.gains[layout][(size_t) band] = 9.0;
        lp.routes[layout][(size_t) band] = FaderRoute::Left;
        const auto left = placementGainsDb (lp, f, 0.25, 0.25);
        INFO ("left " << left.first << ", right " << left.second);
        CHECK (left.first == Approx (9.0).margin (0.15));
        CHECK (std::abs (left.second) < 0.1);
    }
}
