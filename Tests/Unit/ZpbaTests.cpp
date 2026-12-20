#include "DSP/ZPBA/EqDesign.h"
#include "DSP/ZPBA/GraphicSolver.h"
#include "Support/AllocationCounter.h"
#include "Support/TargetSets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstring>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
struct Metrics
{
    double centreError = 0.0, overshoot = 0.0;
};

/** Error at the band centres and overshoot between adjacent centres (1/48-octave grid), as in
    Research/Python/zeq/zpba_variants.py. */
Metrics measure (const BandFilterSet& set, const std::array<double, kMaxBands>& t, double fs)
{
    Metrics m;
    const int n = set.numBands;
    for (int i = 0; i < n; ++i)
        m.centreError = std::max (m.centreError, std::abs (GraphicSolver::responseDb (set, set.centreHz[(std::size_t) i], fs) - t[(std::size_t) i]));
    for (int i = 0; i + 1 < n; ++i)
    {
        const double lo = std::min (t[(std::size_t) i], t[(std::size_t) i + 1]);
        const double hi = std::max (t[(std::size_t) i], t[(std::size_t) i + 1]);
        for (double f = set.centreHz[(std::size_t) i]; f <= set.centreHz[(std::size_t) i + 1]; f *= std::exp2 (1.0 / 48.0))
        {
            const double h = GraphicSolver::responseDb (set, f, fs);
            m.overshoot = std::max ({ m.overshoot, h - hi, lo - h });
        }
    }
    return m;
}
} // namespace

TEST_CASE ("Precision mode honours every slider at its band centre (+-12 dB battery)", "[zpba]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    const auto layout = GENERATE (LayoutId::Third31, LayoutId::TwoThirds15, LayoutId::Octave10);
    const int n = bandLayout (layout).numBands;
    GraphicSolver solver;
    double worstCentre = 0.0, worstOvershoot = 0.0, worstGain = 0.0;
    int worstIterations = 0;
    for (const auto& t : zygote::eq::test::targetBattery (n, 12.0, 1234u))
    {
        const auto set = solver.solve (layout, BandMode::Precision, t.gains.data(), 1.0, fs);
        const auto m = measure (set, t.gains, fs);
        INFO ("fs " << fs << " layout " << n << " target " << t.name);
        CHECK (m.centreError < 0.05);
        CHECK_FALSE (set.clamped);
        worstCentre = std::max (worstCentre, m.centreError);
        worstOvershoot = std::max (worstOvershoot, m.overshoot);
        worstIterations = std::max (worstIterations, set.iterations);
        for (int b = 0; b < n; ++b)
            worstGain = std::max (worstGain, std::abs (set.gainDb[(std::size_t) b]));
    }
    UNSCOPED_INFO ("fs " << fs << " bands " << n << ": max centre error " << worstCentre << " dB, overshoot " << worstOvershoot
                         << " dB, max filter gain " << worstGain << " dB, iterations " << worstIterations);
    CHECK (worstOvershoot < 1.0);
    CHECK (worstIterations <= GraphicSolver::kMaxIterations);
}

TEST_CASE ("Classic summation deviates from the sliders; Precision removes the deviation", "[zpba]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    std::array<double, kMaxBands> allUp {};
    allUp.fill (12.0);
    const auto classic = solver.solve (LayoutId::Third31, BandMode::Classic, allUp.data(), 1.0, fs);
    const auto precise = solver.solve (LayoutId::Third31, BandMode::Precision, allUp.data(), 1.0, fs);
    const auto mc = measure (classic, allUp, fs), mp = measure (precise, allUp, fs);
    CHECK (mc.centreError > 5.0); // overlapping constant-Q bands add up (measured 9.0 dB in Python)
    CHECK (mp.centreError < 0.05);
    for (int b = 0; b < 31; ++b)
    {
        CHECK (classic.gainDb[(std::size_t) b] == 12.0);
        CHECK (classic.q[(std::size_t) b] == Approx (GraphicSolver::nominalQ (LayoutId::Third31)));
    }
}

TEST_CASE ("Solver is deterministic and allocation-free; flat sliders give identity bands", "[zpba][realtime]")
{
    GraphicSolver solver;
    const auto battery = zygote::eq::test::targetBattery (31, 12.0, 99u, 2);
    const auto a = solver.solve (LayoutId::Third31, BandMode::Precision, battery[10].gains.data(), 1.0, 48000.0);
    BandFilterSet b;
    {
        zygote::eq::test::ScopedAllocationCounter counter;
        b = solver.solve (LayoutId::Third31, BandMode::Precision, battery[10].gains.data(), 1.0, 48000.0);
        CHECK (counter.allocations() == 0);
    }
    CHECK (std::memcmp (a.gainDb.data(), b.gainDb.data(), sizeof (double) * kMaxBands) == 0);

    std::array<double, kMaxBands> flat {};
    const auto f = solver.solve (LayoutId::Third31, BandMode::Precision, flat.data(), 1.0, 48000.0);
    for (int i = 0; i < 31; ++i)
        CHECK (f.gainDb[(std::size_t) i] == 0.0);
    CHECK (f.iterations == 0);
}

TEST_CASE ("Musical mode: wide bands for small moves, narrower for large ones", "[zpba]")
{
    const double qSmall = GraphicSolver::musicalQ (LayoutId::Third31, 1.0, 1.0);
    const double qLarge = GraphicSolver::musicalQ (LayoutId::Third31, 12.0, 1.0);
    CHECK (qSmall < qLarge);
    CHECK (qLarge == Approx (GraphicSolver::nominalQ (LayoutId::Third31)).epsilon (1.0e-12));
    CHECK (GraphicSolver::musicalQ (LayoutId::Third31, 6.0, 2.0) < GraphicSolver::musicalQ (LayoutId::Third31, 6.0, 1.0));
}

TEST_CASE ("Target curve passes through the sliders without overshoot", "[zpba]")
{
    EqParameters p;
    p.layout = LayoutId::Octave10;
    const double sliders[10] = { 0, 6, -6, 12, 12, 0, -12, 3, 9, -3 };
    for (int i = 0; i < 10; ++i)
        p.gains[(std::size_t) LayoutId::Octave10][(std::size_t) i] = sliders[i];
    const auto& l = bandLayout (p.layout);
    for (int i = 0; i < 10; ++i)
        CHECK (targetCurveDb (p, l.centreHz[(std::size_t) i]) == Approx (sliders[i]).margin (1.0e-9));
    for (int i = 0; i < 9; ++i)
    {
        const double lo = std::min (sliders[i], sliders[i + 1]) - 1.0e-9, hi = std::max (sliders[i], sliders[i + 1]) + 1.0e-9;
        for (double f = l.centreHz[(std::size_t) i]; f <= l.centreHz[(std::size_t) i + 1]; f *= 1.02)
        {
            const double v = targetCurveDb (p, f);
            CHECK (v >= lo);
            CHECK (v <= hi);
        }
    }
    p.scale = 0.5;
    CHECK (targetCurveDb (p, l.centreHz[3]) == Approx (6.0).margin (1.0e-9));
}
