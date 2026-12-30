// zygote_eq_perf - CPU cost of the ZYGOTE EQ engine: fraction of one core used to process audio in real time. FIR
// designs are made on the calling thread before each block (as an offline host would) and are left out of the rows;
// their time is printed separately. Run it only when the machine is otherwise idle.

#include "DSP/EqProcessor.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
using Clock = std::chrono::steady_clock;

double measure (const EqParameters& p, double fs, bool automate)
{
    constexpr int kBlock = 256;
    constexpr double kSeconds = 10.0;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, kBlock, 2);
    std::vector<float> l (kBlock), r (kBlock);
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    auto q = p;
    double elapsed = 0.0;
    for (int s = 0, i = 0; s < (int) (fs * kSeconds); s += kBlock, ++i)
    {
        for (int n = 0; n < kBlock; ++n)
        {
            l[(std::size_t) n] = u (rng);
            r[(std::size_t) n] = u (rng);
        }
        if (automate)
        {
            q.bands[0].gainDb = (i % 24) - 12.0;
            q.bands[0].frequency = 300.0 + 10.0 * (i % 100);
            eq.setParameters (q);
        }
        eq.serviceLinearPhase (eq.getParameters());
        float* ch[2] = { l.data(), r.data() };
        const auto start = Clock::now();
        eq.process (ch, 2, kBlock);
        elapsed += std::chrono::duration<double> (Clock::now() - start).count();
    }
    return elapsed / kSeconds;
}

EqParameters bells (int count, double range = 0.0)
{
    EqParameters p;
    for (int k = 0; k < count; ++k)
    {
        auto& b = p.bands[(std::size_t) k];
        b.used = true;
        b.frequency = 40.0 * std::pow (400.0, count > 1 ? (double) k / (count - 1) : 0.5);
        b.gainDb = k % 2 == 0 ? 4.0 : -4.0;
        b.q = 1.4;
        b.rangeDb = range;
    }
    return p;
}
} // namespace

int main()
{
    struct Row
    {
        const char* name;
        std::function<EqParameters()> make;
        bool automate = false;
    };
    auto with = [] (EqParameters p, auto&& change) {
        change (p);
        return p;
    };
    const Row rows[] = {
        { "no bands", [] { return EqParameters {}; } },
        { "1 bell", [] { return bells (1); } },
        { "8 bells", [] { return bells (8); } },
        { "8 bells, one of them automated", [] { return bells (8); }, true },
        { "32 bells", [] { return bells (32); } },
        { "8 dynamic bells", [] { return bells (8, -6.0); } },
        { "8 bells, natural phase", [&] { return with (bells (8), [] (EqParameters& p) { p.phase = PhaseMode::Natural; }); } },
        { "8 bells, linear phase High", [&] { return with (bells (8), [] (EqParameters& p) { p.phase = PhaseMode::Linear; }); } },
        { "8 bells, linear phase Ultra", [&] { return with (bells (8), [] (EqParameters& p) { p.phase = PhaseMode::Linear; p.linearQuality = LinearQuality::Ultra; }); } },
        { "8 bells, programme gain compensation", [&] { return with (bells (8), [] (EqParameters& p) { p.gainComp = GainCompMode::Program; }); } },
        { "8 bells, character Tape", [&] { return with (bells (8), [] (EqParameters& p) { p.character = CharacterMode::Tape; p.driveDb = 6.0; }); } },
    };
    std::printf ("ZYGOTE EQ CPU cost (fraction of one core), 10 s of stereo per row, blocks of 256, best of 3 runs\n%-44s %10s %10s\n", "", "48 kHz", "96 kHz");
    for (const auto& r : rows)
    {
        auto best = [&] (double fs) {
            double m = 1.0e9;
            for (int run = 0; run < 3; ++run)
                m = std::min (m, measure (r.make(), fs, r.automate));
            return 100.0 * m;
        };
        std::printf ("%-44s %9.2f%% %9.2f%%\n", r.name, best (48000.0), best (96000.0));
    }
    const auto p = bells (8);
    double sink = 0.0;
    auto start = Clock::now();
    for (int i = 0; i < 2000; ++i)
        sink += makeDesign (p, 48000.0 + i).resolved.gainDb[0];
    std::printf ("design of 8 bells: %.1f us (checksum %.1f)\n", 1.0e6 * std::chrono::duration<double> (Clock::now() - start).count() / 2000.0, sink);
    return 0;
}
