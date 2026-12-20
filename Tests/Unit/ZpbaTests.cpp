#include "DSP/ZPBA/EqDesign.h"
#include "DSP/ZPBA/GraphicSolver.h"
#include "DSP/ZPBA/Stability.h"
#include "DSP/Analysis/ProblemFinder.h"
#include "Support/AllocationCounter.h"
#include "Support/TargetSets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstring>
#include <random>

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

namespace
{
struct DenseError
{
    double maxCentre = 0.0, maxDense = 0.0, rmsErb = 0.0, maxFilterGain = 0.0;
};

double erbRate (double f)
{
    return 21.4 * std::log10 (1.0 + 0.00437 * f); // Glasberg and Moore (1990), Cam
}

/** Errors of the graphic bands against the target curve (targetCurveDb) on a 1/96-octave grid between
    the first and the last band centre: max, ERB-rate weighted RMS (error per unit of auditory
    resolution) and max at the centres. */
DenseError denseError (LayoutId layout, BandMode mode, const std::vector<double>& sliders, double fs)
{
    EqParameters p;
    p.layout = layout;
    p.mode = mode;
    auto& g = p.gains[(size_t) static_cast<int> (layout)];
    for (size_t i = 0; i < sliders.size(); ++i)
        g[i] = sliders[i];
    GraphicSolver solver;
    const auto design = makeDesign (p, fs, solver);
    const auto& l = bandLayout (layout);
    DenseError e;
    double sumW = 0.0, sumE = 0.0;
    const double step = 1.0 / 96.0;
    for (double x = std::log2 (l.centreHz[0]); x <= std::log2 (l.centreHz[(size_t) l.numBands - 1]) + 1.0e-9; x += step)
    {
        const double f = std::pow (2.0, x);
        if (f > 0.45 * fs)
            break;
        const double err = design.bandsMagnitudeDb (f, fs) - targetCurveDb (p, f);
        const double w = erbRate (f * std::pow (2.0, step / 2)) - erbRate (f / std::pow (2.0, step / 2));
        e.maxDense = std::max (e.maxDense, std::abs (err));
        sumW += w;
        sumE += w * err * err;
    }
    e.rmsErb = std::sqrt (sumE / sumW);
    for (int i = 0; i < l.numBands; ++i)
    {
        if (l.centreHz[(size_t) i] >= 0.46 * fs)
            break;
        e.maxCentre = std::max (e.maxCentre, std::abs (design.bandsMagnitudeDb (l.centreHz[(size_t) i], fs) - sliders[(size_t) i]));
        e.maxFilterGain = std::max (e.maxFilterGain, std::abs (design.bands.gainDb[(size_t) i]));
    }
    return e;
}

std::vector<std::pair<const char*, std::vector<double>>> perceptualPatterns (LayoutId layout)
{
    const auto& l = bandLayout (layout);
    const int n = l.numBands;
    std::vector<std::pair<const char*, std::vector<double>>> out;
    std::vector<double> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = 6.0 * std::sin (1.1 * std::log2 (l.centreHz[(size_t) i] / 20.0) + 0.4);
    out.emplace_back ("smooth", v);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = (i % 2 != 0) ? 6.0 : -6.0;
    out.emplace_back ("alternating 6", v);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = (i % 2 != 0) ? 12.0 : -12.0;
    out.emplace_back ("alternating 12", v);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = i == n / 2 ? 12.0 : 0.0;
    out.emplace_back ("single 12", v);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = i < n / 2 ? 6.0 : -6.0;
    out.emplace_back ("step 12", v);
    std::mt19937 rng (5u);
    std::uniform_real_distribution<double> u (-12.0, 12.0);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = u (rng);
    out.emplace_back ("random 12", v);
    return out;
}
} // namespace

TEST_CASE ("Perceptual band mode measured against Precision", "[zpba][perceptual]")
{
    const double fs = 48000.0;
    for (auto layout : { LayoutId::Octave10, LayoutId::TwoThirds15, LayoutId::Third31 })
        for (const auto& [name, sliders] : perceptualPatterns (layout))
        {
            const auto pr = denseError (layout, BandMode::Precision, sliders, fs);
            const auto pe = denseError (layout, BandMode::Perceptual, sliders, fs);
            INFO ("PCP " << bandLayout (layout).numBands << " bands, " << name << " | Precision: centre " << pr.maxCentre << ", dense max "
                         << pr.maxDense << ", ERB rms " << pr.rmsErb << ", max filter " << pr.maxFilterGain << " | Perceptual: centre "
                         << pe.maxCentre << ", dense max " << pe.maxDense << ", ERB rms " << pe.rmsErb << ", max filter " << pe.maxFilterGain);
            // Measured 2026-12-20 (docs/MEASUREMENTS.md section 9): the ERB-weighted error falls in every
            // case; the price is a centre error (Precision keeps its 0.005 dB tolerance).
            CHECK (pe.rmsErb < pr.rmsErb);
            CHECK (pr.maxCentre <= GraphicSolver::kToleranceDb);
            CHECK (pe.maxCentre < 2.0);
        }
}

TEST_CASE ("Stability: peaks between bands, curve extremes and level change", "[zpba][stability]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    auto thirds = [] (EqParameters& p) -> std::array<double, kMaxBands>& { return p.gains[(size_t) static_cast<int> (LayoutId::Third31)]; };

    SECTION ("flat curve: nothing to report")
    {
        EqParameters p;
        const auto d = makeDesign (p, fs, solver);
        const auto r = analyseStability (d, p);
        CHECK (r.numPeaks == 0);
        CHECK (r.curveMaxDb == Approx (0.0).margin (1.0e-9));
        CHECK (r.maxExcessDb == Approx (0.0).margin (1.0e-9));
        CHECK (referenceLevelChangeDb (d) == Approx (0.0).margin (1.0e-9));
    }
    SECTION ("Classic: adjacent boosts add up; Precision holds the target")
    {
        EqParameters p;
        p.layout = LayoutId::Third31;
        for (int b : { 16, 17, 18 }) // 800 Hz, 1 kHz, 1.25 kHz
            thirds (p)[(size_t) b] = 12.0;
        p.mode = BandMode::Classic;
        const auto rc = analyseStability (makeDesign (p, fs, solver), p);
        p.mode = BandMode::Precision;
        const auto rp = analyseStability (makeDesign (p, fs, solver), p);
        INFO ("Classic: max " << rc.curveMaxDb << " dB at " << rc.curveMaxHz << " Hz, excess " << rc.maxExcessDb << " dB, peaks "
                              << rc.numPeaks << "; Precision: max " << rp.curveMaxDb << ", excess " << rp.maxExcessDb << ", peaks " << rp.numPeaks);
        CHECK (rc.curveMaxDb > 15.0);
        REQUIRE (rc.numPeaks >= 1);
        CHECK (rc.peaks[0].frequencyHz > 700.0);
        CHECK (rc.peaks[0].frequencyHz < 1400.0);
        CHECK (rc.peaks[0].excessDb > 3.0);
        CHECK (rp.maxExcessDb < rc.maxExcessDb);
        CHECK (rp.curveMaxDb < rc.curveMaxDb);
        CHECK (rc.sliderMaxDb == Approx (12.0));
    }
    SECTION ("level change: a +6 dB plateau, and a spectrum in a single band")
    {
        EqParameters p;
        p.layout = LayoutId::Third31;
        for (auto& v : thirds (p))
            v = 6.0;
        const auto d = makeDesign (p, fs, solver);
        std::array<double, ProblemFinder::kBands> flat {}, centres {};
        for (int b = 0; b < ProblemFinder::kBands; ++b)
            centres[(size_t) b] = ProblemFinder::bandCentreHz (b);
        CHECK (referenceLevelChangeDb (d) == Approx (6.0).margin (0.3));
        CHECK (levelChangeDb (d, flat.data(), centres.data(), ProblemFinder::kBands) == Approx (6.0).margin (0.3));

        EqParameters one;
        one.layout = LayoutId::Third31;
        thirds (one)[17] = 12.0;
        const auto d1 = makeDesign (one, fs, solver);
        std::array<double, ProblemFinder::kBands> single {};
        single.fill (-200.0);
        single[17] = -20.0;
        const double change = levelChangeDb (d1, single.data(), centres.data(), ProblemFinder::kBands);
        INFO ("single-band change " << change);
        CHECK (change > 8.0);
        CHECK (change < 12.0);
    }
    SECTION ("headroom estimate")
    {
        CHECK (estimatedHeadroomDb (-6.0, 0.0, 3.0, -1.0, 0.0) == Approx (4.0));
        CHECK (estimatedHeadroomDb (-1.0, 2.0, 3.0, 0.0, -1.0) == Approx (-3.0));
    }
}
