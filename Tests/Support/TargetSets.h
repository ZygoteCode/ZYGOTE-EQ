#pragma once

#include "DSP/ZPBA/BandLayout.h"

#include <array>
#include <random>
#include <string>
#include <vector>

namespace zygote::eq::test
{
/** Battery of graphic-EQ targets used by the ZPBA tests (same families as the Python prototype:
    fixed shapes, random smooth curves and random rough curves, scaled to +-range dB). */
struct NamedTarget
{
    std::string name;
    std::array<double, dsp::kMaxBands> gains {};
};

inline std::vector<NamedTarget> targetBattery (int n, double range, unsigned seed, int randomCount = 12)
{
    std::vector<NamedTarget> out;
    auto add = [&] (const std::string& name, auto&& f) {
        NamedTarget t { name, {} };
        for (int i = 0; i < n; ++i)
            t.gains[(std::size_t) i] = f (i);
        out.push_back (t);
    };
    const double r = range;
    add ("single", [&] (int i) { return i == n / 2 ? r : 0.0; });
    add ("all +", [&] (int) { return r; });
    add ("all -", [&] (int) { return -r; });
    add ("zigzag", [&] (int i) { return i % 2 == 0 ? r : -r; });
    add ("pair", [&] (int i) { return (i == n / 2 || i == n / 2 + 1) ? r : 0.0; });
    add ("step", [&] (int i) { return i < n / 2 ? 0.5 * r : -0.5 * r; });
    add ("tilt", [&] (int i) { return -0.75 * r + 1.5 * r * i / (n - 1); });
    add ("smile", [&] (int i) { const double x = -1.0 + 2.0 * i / (n - 1); return (2.0 / 3.0) * r * x * x - 0.25 * r; });

    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-r, r);
    for (int k = 0; k < randomCount; ++k)
    {
        NamedTarget rough { "rough " + std::to_string (k), {} };
        for (int i = 0; i < n; ++i)
            rough.gains[(std::size_t) i] = u (rng);
        out.push_back (rough);

        // Smooth: Gaussian-smoothed noise (sigma 1.5 bands), normalised to the range.
        std::vector<double> raw ((std::size_t) n);
        for (auto& v : raw)
            v = u (rng);
        NamedTarget smooth { "smooth " + std::to_string (k), {} };
        double peak = 1.0e-9;
        for (int i = 0; i < n; ++i)
        {
            double acc = 0.0, wsum = 0.0;
            for (int j = -4; j <= 4; ++j)
            {
                const int idx = std::clamp (i + j, 0, n - 1);
                const double w = std::exp (-0.5 * (j / 1.5) * (j / 1.5));
                acc += w * raw[(std::size_t) idx];
                wsum += w;
            }
            smooth.gains[(std::size_t) i] = acc / wsum;
            peak = std::max (peak, std::abs (acc / wsum));
        }
        for (int i = 0; i < n; ++i)
            smooth.gains[(std::size_t) i] *= r / peak;
        out.push_back (smooth);
    }
    return out;
}

} // namespace zygote::eq::test
