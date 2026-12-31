// Final-validation tests (M8): distortion and noise of the signal path, a chaos run with every
// parameter changing at random block sizes, sample-rate changes and invalid input samples.

#include "DSP/EqProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;

namespace
{
/** THD+N (dB): residual after removing DC and the fundamental (exact orthogonality: the window holds
    an integer number of periods), relative to the fundamental. */
double thdN (const std::vector<float>& y, size_t from, size_t length, double f0, double fs)
{
    const double w = kTwoPi * f0 / fs;
    double a = 0.0, b = 0.0, dc = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double v = y[from + i];
        a += v * std::sin (w * (double) i);
        b += v * std::cos (w * (double) i);
        dc += v;
    }
    a *= 2.0 / (double) length;
    b *= 2.0 / (double) length;
    dc /= (double) length;
    double residual = 0.0, fundamental = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double fit = a * std::sin (w * (double) i) + b * std::cos (w * (double) i);
        const double r = y[from + i] - dc - fit;
        residual += r * r;
        fundamental += fit * fit;
    }
    return 10.0 * std::log10 (residual / fundamental + 1.0e-30);
}

EqParameters vocalCurve (PhaseMode phase)
{
    auto p = vocalSetting();
    p.phase = phase;
    return p;
}

std::vector<float> runSine (EqProcessor& eq, double f0, double amplitude, double fs, int seconds)
{
    const int total = (int) (fs * seconds);
    std::vector<float> l ((size_t) total), r ((size_t) total);
    for (int i = 0; i < total; ++i)
        l[(size_t) i] = r[(size_t) i] = (float) (amplitude * std::sin (kTwoPi * f0 * i / fs));
    for (int s = 0; s < total; s += 480)
    {
        eq.serviceLinearPhase (eq.getParameters());
        float* ch[2] = { l.data() + s, r.data() + s };
        eq.process (ch, 2, std::min (480, total - s));
    }
    return l;
}
} // namespace

TEST_CASE ("The equalizer adds no distortion: THD+N at the float noise floor", "[validation][thd]")
{
    constexpr double fs = 48000.0;
    for (auto phase : { PhaseMode::Minimum, PhaseMode::Linear })
        for (double f0 : { 100.0, 1000.0, 10000.0 })
            for (double level : { 1.0, 0.1, 0.001 }) // 0, -20, -60 dBFS
            {
                EqProcessor eq;
                eq.setParameters (vocalCurve (phase));
                eq.prepare (fs, 480, 2);
                const auto y = runSine (eq, f0, level, fs, 3);
                const double d = thdN (y, 96000, 48000, f0, fs); // the last second
                INFO ((phase == PhaseMode::Linear ? "linear" : "minimum") << " phase, " << f0 << " Hz, " << 20.0 * std::log10 (level)
                                                                          << " dBFS: THD+N " << d << " dB");
                UNSCOPED_INFO ("THD+N " << (phase == PhaseMode::Linear ? "linear " : "minimum ") << f0 << " Hz "
                                        << 20.0 * std::log10 (level) << " dBFS: " << d << " dB");
                CHECK (d < -110.0);
            }
    CHECK (true);
}

TEST_CASE ("A dynamic band in its knee keeps distortion low on a steady tone", "[validation][thd]")
{
    constexpr double fs = 48000.0;
    auto p = setting ({ band (BandShape::Bell, 1000.0, 0.0, 2.0) });
    p.bands[0].rangeDb = -9.0;
    p.bands[0].detection = BandDetection::Fixed;
    p.bands[0].thresholdDb = -24.0;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 480, 2);
    // Band level -18 dB: at the end of the 6 dB knee that starts at the threshold, where the gain law is steepest.
    const auto y = runSine (eq, 1000.0, std::pow (10.0, -18.0 / 20.0), fs, 3);
    const double d = thdN (y, 96000, 48000, 1000.0, fs);
    const double gain = eq.getBlockTelemetry().bandGainDb[0];
    UNSCOPED_INFO ("dynamic band in its knee: gain " << gain << " dB, THD+N " << d << " dB");
    CHECK (gain < -2.0);
    CHECK (gain > -3.0);
    CHECK (d < -110.0);
}

TEST_CASE ("Chaos: every parameter at random, random blocks, rate changes, invalid samples", "[validation][chaos]")
{
    std::mt19937 rng (2026);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    auto pick = [&] (int n) { return std::min (n - 1, (int) (u (rng) * n)); };
    EqProcessor eq;
    std::vector<float> l (2048), r (2048);
    EqParameters p;
    long long blocks = 0, switches = 0;
    for (double fs : { 44100.0, 96000.0, 48000.0, 192000.0 })
    {
        eq.prepare (fs, 2048, 2);
        bool allOk = true;
        long long allocations = 0; // audio-thread work only (the service thread may allocate a FIR designer on first use)
        {
        const long long total = (long long) (fs * 6.0);
        for (long long pos = 0; pos < total;)
        {
            const int n = 1 + pick (2048);
            // Each group of parameters changes with its own probability per block.
            if (u (rng) < 0.3)
            {
                auto& b = p.bands[(size_t) pick (kNumBands)];
                b.frequency = 10.0 * std::pow (3000.0, u (rng));
                b.gainDb = (u (rng) * 2.0 - 1.0) * 18.0;
                b.q = 0.1 * std::pow (400.0, u (rng));
            }
            if (u (rng) < 0.05)
            {
                auto& b = p.bands[(size_t) pick (kNumBands)];
                b.used = u (rng) < 0.6;
                b.on = u (rng) < 0.8;
                b.shape = static_cast<BandShape> (pick (kNumBandShapes));
                b.slope = 6 * (1 + pick (16));
                b.placement = static_cast<StereoMode> (pick (kNumStereoModes));
                p.model = static_cast<GainModel> (pick (kNumGainModels));
            }
            if (u (rng) < 0.1)
            {
                p.scale = 1.5 * u (rng);
                p.inputGainDb = 24.0 * u (rng) - 12.0;
                p.outputGainDb = 24.0 * u (rng) - 12.0;
                p.character = static_cast<CharacterMode> (pick (kNumCharacterModes));
                p.driveDb = 24.0 * u (rng);
            }
            if (u (rng) < 0.02)
            {
                const auto before = p.phase;
                p.phase = u (rng) < 0.33 ? PhaseMode::Linear : (u (rng) < 0.5 ? PhaseMode::Natural : PhaseMode::Minimum);
                p.linearQuality = static_cast<LinearQuality> (pick (kNumLinearQualities));
                switches += p.phase != before ? 1 : 0;
            }
            if (u (rng) < 0.05)
            {
                p.gainComp = static_cast<GainCompMode> (pick (kNumGainCompModes));
                p.gainCompLoudness = u (rng) < 0.5;
                p.bypass = u (rng) < 0.1;
            }
            if (u (rng) < 0.1)
                for (auto& b : p.bands)
                {
                    b.rangeDb = u (rng) < 0.3 ? 36.0 * u (rng) - 18.0 : 0.0;
                    b.detection = static_cast<BandDetection> (pick (kNumBandDetections));
                    b.thresholdDb = 84.0 * u (rng) - 60.0;
                    b.attackMs = 0.5 * std::pow (200.0, u (rng));
                    b.releaseMs = 10.0 * std::pow (200.0, u (rng));
                    b.sidechain = u (rng) < 0.2;
                }
            eq.serviceLinearPhase (eq.getParameters()); // service-thread work, outside the count
            Listening listen;
            if (u (rng) < 0.05)
                listen = { static_cast<Listening::Mode> (pick (4)), pick (kNumBands), 20.0 * std::pow (1000.0, u (rng)), 0.5 + 10.0 * u (rng) };

            // Signal: noise, a loud tone, silence, or a burst with invalid samples.
            const int kind = pick (4);
            for (int i = 0; i < n; ++i)
            {
                float v = 0.0f;
                if (kind == 0)
                    v = (float) (0.2 * (u (rng) * 2.0 - 1.0));
                else if (kind == 1)
                    v = (float) (0.9 * std::sin (kTwoPi * 997.0 * (double) (pos + i) / fs));
                else if (kind == 3)
                    v = (i % 97 == 0) ? std::numeric_limits<float>::quiet_NaN() : ((i % 101 == 0) ? std::numeric_limits<float>::infinity() : 0.1f);
                l[(size_t) i] = v;
                r[(size_t) i] = -v;
            }
            float* ch[2] = { l.data(), r.data() };
            {
                zygote::eq::test::ScopedAllocationCounter counter;
                eq.setParameters (p);
                eq.setListening (listen);
                eq.process (ch, 2, n);
                allocations += (long long) counter.allocations();
            }
            bool ok = true; // one assertion per block (millions of per-sample assertions slow the run down)
            for (int i = 0; i < n; ++i)
                ok = ok && std::isfinite (l[(size_t) i]) && std::isfinite (r[(size_t) i])
                     && std::abs (l[(size_t) i]) < 1.0e9f; // bounded: no instability (32 bands of +27 dB can pile up)
            allOk = allOk && ok;
            if (! ok)
                break;
            pos += n;
            ++blocks;
        }
        }
        INFO ("fs " << fs);
        REQUIRE (allOk);
        CHECK (allocations == 0);
    }
    UNSCOPED_INFO ("chaos: " << blocks << " blocks, " << switches << " phase switches requested");
    CHECK (blocks > 1000);
}
