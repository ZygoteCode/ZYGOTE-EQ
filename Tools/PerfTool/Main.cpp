// zygote_eq_perf - CPU cost of the ZYGOTE EQ processing modes and of the ZPBA solve.
// Prints the real-time factor (fraction of one core used to process audio in real time).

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
    const int total = (int) (fs * seconds);
    std::vector<std::vector<float>> data ((std::size_t) channels, std::vector<float> ((std::size_t) block));
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    for (auto& ch : data)
        for (auto& x : ch)
            x = u (rng);
    float* ptrs[2] = { data[0].data(), channels > 1 ? data[1].data() : nullptr };
    EqParameters q = p;
    const auto start = std::chrono::steady_clock::now();
    for (int s = 0, i = 0; s < total; s += block, ++i)
    {
        if (automate)
        {
            q.gains[(std::size_t) static_cast<int> (q.layout)][(std::size_t) (i % 31) % (std::size_t) bandLayout (q.layout).numBands] = (i % 24) - 12.0;
            eq.setParameters (q);
        }
        eq.process (ptrs, channels, block);
    }
    const double elapsed = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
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

    std::printf ("ZYGOTE EQ CPU cost (fraction of one core), 10 s of audio per row\n");
    std::printf ("%-44s %10s %10s\n", "configuration", "48 kHz", "96 kHz");
    struct Row
    {
        const char* name;
        LayoutId layout;
        BandMode mode;
        bool pass;
        int channels;
        bool automate;
    };
    const Row rows[] = {
        { "31 bands Precision, stereo", LayoutId::Third31, BandMode::Precision, false, 2, false },
        { "31 bands Precision + HP/LP 48 dB/oct, stereo", LayoutId::Third31, BandMode::Precision, true, 2, false },
        { "31 bands Classic, stereo", LayoutId::Third31, BandMode::Classic, false, 2, false },
        { "10 bands Musical, stereo", LayoutId::Octave10, BandMode::Musical, false, 2, false },
        { "31 bands Precision, stereo, automated", LayoutId::Third31, BandMode::Precision, false, 2, true },
    };
    for (const auto& r : rows)
    {
        p.layout = r.layout;
        p.mode = r.mode;
        p.hpOn = p.lpOn = r.pass;
        p.hpSlope = p.lpSlope = 48;
        p.hpFreq = 40.0;
        p.lpFreq = 16000.0;
        std::printf ("%-44s %9.2f%% %9.2f%%\n", r.name, 100.0 * measure (p, 48000.0, r.channels, 256, 10.0, r.automate),
                     100.0 * measure (p, 96000.0, r.channels, 256, 10.0, r.automate));
    }

    GraphicSolver solver;
    const int solves = 2000;
    const auto start = std::chrono::steady_clock::now();
    double sink = 0.0;
    for (int i = 0; i < solves; ++i)
    {
        p.gains[2][(std::size_t) (i % 31)] = u (rng);
        sink += solver.solve (LayoutId::Third31, BandMode::Precision, p.gains[2].data(), 1.0, 48000.0).gainDb[0];
    }
    const double us = 1.0e6 * std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / solves;
    std::printf ("ZPBA Precision solve, 31 bands: %.1f us per solve (checksum %.3f)\n", us, sink);
    return 0;
}
