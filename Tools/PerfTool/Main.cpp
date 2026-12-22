// zygote_eq_perf - CPU cost of the ZYGOTE EQ processing modes, of the ZPBA solve and of the
// linear-phase FIR design. Prints the real-time factor (fraction of one core used to process audio
// in real time). Linear-phase designs are made on the calling thread before each block (as an offline
// host would), so their cost is reported separately and excluded from the per-row figures.

#include "DSP/EqProcessor.h"

#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
double measure (const EqParameters& p, double fs, int channels, int block, double seconds, bool automate)
{
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, block, channels);
    GraphicSolver service;
    const int total = (int) (fs * seconds);
    std::vector<std::vector<float>> data ((std::size_t) channels, std::vector<float> ((std::size_t) block));
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    for (auto& ch : data)
        for (auto& x : ch)
            x = u (rng);
    float* ptrs[2] = { data[0].data(), channels > 1 ? data[1].data() : nullptr };
    EqParameters q = p;
    double elapsed = 0.0;
    for (int s = 0, i = 0; s < total; s += block, ++i)
    {
        if (automate)
        {
            q.gains[(std::size_t) static_cast<int> (q.layout)][(std::size_t) (i % 31) % (std::size_t) bandLayout (q.layout).numBands] = (i % 24) - 12.0;
            eq.setParameters (q);
        }
        eq.serviceLinearPhase (eq.getParameters(), service); // off the clock: the plugin does this on its service thread
        const auto start = std::chrono::steady_clock::now();
        eq.process (ptrs, channels, block);
        elapsed += std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
    }
    return elapsed / seconds;
}
} // namespace

int main()
{
    EqParameters p;
    std::mt19937 rng (7);
    std::uniform_real_distribution<double> u (-9.0, 9.0);
    for (auto& set : p.gains)
        for (auto& g : set)
            g = u (rng);

    // Calibration: a fixed scalar biquad workload, so a monitor can tell a slower machine (load, clock)
    // from slower code (scripts/perf_check.ps1 divides by the ratio to the baseline's calibration).
    {
        double best = 1.0e9, sink = 0.0;
        for (int run = 0; run < 5; ++run)
        {
            const auto start = std::chrono::steady_clock::now();
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0, acc = 0.0;
            for (int i = 0; i < (1 << 23); ++i)
            {
                const double x = (double) ((i * 2654435761u) >> 16) * 1.0e-5;
                const double y = 0.2 * x + 0.1 * x1 - 0.05 * x2 + 1.6 * y1 - 0.7 * y2;
                x2 = x1;
                x1 = x;
                y2 = y1;
                y1 = y;
                acc += y;
            }
            sink += acc;
            best = std::min (best, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
        }
        std::printf ("calibration: %.2f ms (checksum %.3g)\n", best, sink);
    }
    std::printf ("ZYGOTE EQ CPU cost (fraction of one core), 10 s of audio per row, blocks of 256, best of 3 runs\n");
    std::printf ("%-56s %10s %10s\n", "configuration", "48 kHz", "96 kHz");
    struct Row
    {
        const char* name;
        LayoutId layout;
        BandMode mode;
        bool pass;
        bool automate;
        PhaseMode phase = PhaseMode::Minimum;
        LinearQuality quality = LinearQuality::High;
        int adaptiveBands = 0;
        GainCompMode gainComp = GainCompMode::Off;
        bool flat = false;
        bool dynamics = false;
        CharacterMode character = CharacterMode::Clean;
    };
    const Row rows[] = {
        { "31 bands flat (every slider 0 dB), stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum,
          LinearQuality::High, 0, GainCompMode::Off, true },
        { "31 bands Precision, stereo", LayoutId::Third31, BandMode::Precision, false, false },
        { "31 bands Precision + HP/LP 48 dB/oct, stereo", LayoutId::Third31, BandMode::Precision, true, false },
        { "31 bands Classic, stereo", LayoutId::Third31, BandMode::Classic, false, false },
        { "10 bands Musical, stereo", LayoutId::Octave10, BandMode::Musical, false, false },
        { "31 bands Precision, stereo, automated", LayoutId::Third31, BandMode::Precision, false, true },
        { "31 bands + 4 adaptive bands, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum, LinearQuality::High, 4 },
        { "31 bands + programme gain compensation, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum,
          LinearQuality::High, 0, GainCompMode::Program },
        { "31 bands linear phase Standard, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Linear, LinearQuality::Standard },
        { "31 bands linear phase High, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Linear, LinearQuality::High },
        { "31 bands linear phase Max, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Linear, LinearQuality::Max },
        { "31 bands linear phase Ultra, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Linear, LinearQuality::Ultra },
        { "31 bands linear phase Lowest (512 taps), stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Linear, LinearQuality::Lowest },
        { "31 bands natural phase Standard, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Natural, LinearQuality::Standard },
        { "31 bands natural phase High, stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Natural, LinearQuality::High },
        { "31 bands + character Subtle (8x oversampled), stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum,
          LinearQuality::High, 0, GainCompMode::Off, false, false, CharacterMode::Subtle },
        { "31 bands + character Tape (8x oversampled), stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum,
          LinearQuality::High, 0, GainCompMode::Off, false, false, CharacterMode::Tape },
        { "31 bands + dynamic faders on all 31 (temporal), stereo", LayoutId::Third31, BandMode::Precision, false, false, PhaseMode::Minimum,
          LinearQuality::High, 0, GainCompMode::Off, false, true },
        { "everything: linear High + 4 adaptive + programme GC", LayoutId::Third31, BandMode::Precision, true, false, PhaseMode::Linear,
          LinearQuality::High, 4, GainCompMode::Program },
    };
    const auto curve = p.gains;
    for (const auto& r : rows)
    {
        p.gains = curve;
        if (r.flat)
            for (auto& set : p.gains)
                set.fill (0.0);
        p.layout = r.layout;
        p.dynamics.enabled = r.dynamics;
        p.character = r.character;
        p.driveDb = r.character != CharacterMode::Clean ? 6.0 : 0.0;
        for (auto& v : p.dynamicRange[(std::size_t) static_cast<int> (LayoutId::Third31)])
            v = r.dynamics ? -6.0 : 0.0;
        p.dynamics.thresholdDb = -3.0; // temporal: the bands move most of the time
        p.mode = r.mode;
        p.hpOn = p.lpOn = r.pass;
        p.hpSlope = p.lpSlope = 48;
        p.hpFreq = 40.0;
        p.lpFreq = 16000.0;
        p.phase = r.phase;
        p.linearQuality = r.quality;
        p.gainComp = r.gainComp;
        for (int k = 0; k < kNumAdaptiveBands; ++k)
        {
            p.adaptive[(std::size_t) k].enabled = k < r.adaptiveBands;
            p.adaptive[(std::size_t) k].frequency = 250.0 * std::pow (3.0, k);
        }
        // Minimum of three runs: other processes only ever add time.
        auto best = [&] (double fs) {
            double m = 1.0e9;
            for (int run = 0; run < 3; ++run)
                m = std::min (m, measure (p, fs, 2, 256, 10.0, r.automate));
            return m;
        };
        std::printf ("%-56s %9.2f%% %9.2f%%\n", r.name, 100.0 * best (48000.0), 100.0 * best (96000.0));
    }

    GraphicSolver solver;
    const int solves = 2000;
    auto start = std::chrono::steady_clock::now();
    double sink = 0.0;
    for (auto mode : { BandMode::Precision, BandMode::Perceptual })
    {
        start = std::chrono::steady_clock::now();
        for (int i = 0; i < solves; ++i)
        {
            p.gains[2][(std::size_t) (i % 31)] = u (rng);
            sink += solver.solve (LayoutId::Third31, mode, p.gains[2].data(), 1.0, 48000.0).gainDb[0];
        }
        const double us = 1.0e6 * std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / solves;
        std::printf ("ZPBA %s solve, 31 bands: %.1f us per solve (checksum %.3f)\n", bandModeName (mode), us, sink);
    }

    // Linear-phase design time (service thread work) per quality at 48 kHz.
    for (int q = 0; q < kNumLinearQualities; ++q)
    {
        EqProcessor eq;
        p.phase = PhaseMode::Linear;
        p.linearQuality = static_cast<LinearQuality> (q);
        p.adaptive = {};
        p.gainComp = GainCompMode::Off;
        eq.setParameters (p);
        eq.prepare (48000.0, 256, 2);
        GraphicSolver service;
        std::vector<float> l (256), r (256);
        float* ptrs[2] = { l.data(), r.data() };
        int designs = 0;
        double designTime = 0.0;
        for (int i = 0; i < 400; ++i)
        {
            auto q2 = eq.getParameters();
            q2.gains[2][(std::size_t) (i % 31)] = u (rng);
            eq.setParameters (q2);
            start = std::chrono::steady_clock::now();
            const bool designed = eq.serviceLinearPhase (eq.getParameters(), service);
            if (designed)
            {
                designTime += std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
                ++designs;
            }
            eq.process (ptrs, 2, 256);
        }
        std::printf ("Linear-phase design (%s, %d taps at 48 kHz): %.2f ms per design (%d designs)\n",
                     q == 0 ? "Standard" : (q == 1 ? "High" : (q == 2 ? "Max" : "Ultra")), LinearPhaseEngine::firLength (48000.0, static_cast<LinearQuality> (q)),
                     designs > 0 ? 1000.0 * designTime / designs : 0.0, designs);
    }
    return 0;
}
