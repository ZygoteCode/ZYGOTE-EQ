#include "DSP/EqProcessor.h"
#include "DSP/PhaseEngine/FirDesigner.h"
#include "Support/TargetSets.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <complex>
#include <functional>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
EqDesign sampleDesign (double fs, GraphicSolver& solver)
{
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.gains[2] = zygote::eq::test::targetBattery (31, 9.0, 17u, 2)[9].gains;
    p.hpOn = true;
    p.hpFreq = 40.0;
    p.hpSlope = 12;
    return makeDesign (p, fs, solver);
}

std::vector<double> magnitudeOf (const std::vector<double>& ir)
{
    const int n = (int) ir.size();
    int order = 0;
    while ((1 << order) < n)
        ++order;
    RealFft fft (order);
    std::vector<std::complex<double>> bins ((size_t) n / 2 + 1);
    std::vector<double> copy (ir);
    fft.forward (copy.data(), bins.data());
    std::vector<double> m (bins.size());
    for (size_t k = 0; k < bins.size(); ++k)
        m[k] = std::abs (bins[k]);
    return m;
}
} // namespace

TEST_CASE ("Linear-phase FIR is symmetric and has exactly the design magnitude on its grid", "[phase][fir]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    const auto d = sampleDesign (fs, solver);
    FirDesigner designer;
    designer.prepare (14);
    const int n = designer.size();
    std::vector<double> ir ((size_t) n);
    designer.designLinear (d, fs, ir.data());
    double asym = 0.0, peak = 0.0;
    for (int m = 1; m < n / 2; ++m)
    {
        asym = std::max (asym, std::abs (ir[(size_t) (n / 2 + m)] - ir[(size_t) (n / 2 - m)]));
        peak = std::max (peak, std::abs (ir[(size_t) (n / 2 + m)]));
    }
    CHECK (asym <= 1.0e-12 * std::max (1.0, peak));
    const auto mag = magnitudeOf (ir);
    double worst = 0.0;
    for (int k = 1; k < n / 2; ++k)
    {
        const double f = k * fs / n;
        worst = std::max (worst, std::abs (20.0 * std::log10 (mag[(size_t) k]) - d.magnitudeDb (f, fs)));
    }
    CHECK (worst < 1.0e-6);
}

TEST_CASE ("Mixed-phase FIR keeps the magnitude; alpha = 1 approaches the minimum-phase IIR", "[phase][fir]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    const auto d = sampleDesign (fs, solver);
    FirDesigner designer;
    designer.prepare (16);
    const int n = designer.size();
    std::vector<double> ir ((size_t) n);
    for (double alpha : { 0.25, 0.5, 1.0 })
    {
        designer.designMixed (d, fs, alpha, alpha >= 1.0 ? 0 : (int) ((1.0 - alpha) * n / 2), ir.data());
        const auto mag = magnitudeOf (ir);
        double worst = 0.0;
        for (int k = 4; k < n / 2; k += 7)
            worst = std::max (worst, std::abs (20.0 * std::log10 (mag[(size_t) k]) - d.magnitudeDb (k * fs / n, fs)));
        INFO ("alpha " << alpha << " magnitude deviation " << worst);
        CHECK (worst < 1.0e-6);
    }

    // alpha = 1, delay 0: compare with the impulse response of the real minimum-phase processor.
    designer.designMixed (d, fs, 1.0, 0, ir.data());
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.gains[2] = zygote::eq::test::targetBattery (31, 9.0, 17u, 2)[9].gains;
    p.hpOn = true;
    p.hpFreq = 40.0;
    p.hpSlope = 12;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 4096, 1);
    std::vector<float> imp (8192, 0.0f);
    imp[0] = 1.0f;
    for (int s = 0; s < 8192; s += 4096)
    {
        float* ch[1] = { imp.data() + s };
        eq.process (ch, 1, 4096);
    }
    double err = 0.0, ref = 0.0;
    for (int i = 0; i < 8192; ++i)
    {
        err += (ir[(size_t) i] - imp[(size_t) i]) * (ir[(size_t) i] - imp[(size_t) i]);
        ref += (double) imp[(size_t) i] * imp[(size_t) i];
    }
    INFO ("relative error energy " << err / ref);
    CHECK (err / ref < 1.0e-4);
}

TEST_CASE ("Linear-phase FIR corrected at the fader centres (measurement)", "[.research]")
{
    using namespace zygote::eq::dsp;
    const double fs = 48000.0;
    const auto& bl = bandLayout (LayoutId::Third31);
    struct Pattern { const char* name; double (*gain) (int b); };
    const Pattern patterns[] = {
        { "smooth 6", [] (int b) { return 6.0 * std::sin (b * 0.35); } },
        { "alt +-6", [] (int b) { return (b % 2 == 0) ? 6.0 : -6.0; } },
        { "alt +-12", [] (int b) { return (b % 2 == 0) ? 12.0 : -12.0; } },
        { "random +-12", [] (int b) { return 12.0 * std::sin (b * 2.39996 + 1.0) * std::cos (b * 0.77); } },
    };
    for (int qi = 0; qi < kNumLinearQualities; ++qi)
    {
        const int n = LinearPhaseEngine::firLength (fs, static_cast<LinearQuality> (qi));
        int order = 0;
        while ((1 << order) < n)
            ++order;
        FirDesigner designer;
        designer.prepare (order, LinearPhaseEngine::kFirOversample);
        std::vector<double> ir ((size_t) n);
        for (const auto& pat : patterns)
        {
            EqParameters p;
            for (int b = 0; b < bl.numBands; ++b)
                p.gains[(size_t) static_cast<int> (LayoutId::Third31)][(size_t) b] = pat.gain (b);
            GraphicSolver solver;
            const auto design = makeDesign (p, fs, solver);
            auto worstAt = [&] (double& rms) {
                double worst = 0.0, sum = 0.0;
                for (int b = 0; b < bl.numBands; ++b)
                {
                    const double f = bl.centreHz[(size_t) b];
                    const double want = design.magnitudeDb (f, fs);
                    const double got = 20.0 * std::log10 (std::max (std::abs (FirDesigner::symmetricAmplitude (ir.data(), n, f, fs)), 1.0e-9));
                    worst = std::max (worst, std::abs (want - got));
                    sum += (want - got) * (want - got);
                }
                rms = std::sqrt (sum / bl.numBands);
                return worst;
            };
            designer.designLinearWindowed (design, fs, LinearPhaseEngine::kFirTaper, ir.data());
            double rmsBefore = 0.0, rmsAfter = 0.0;
            const double before = worstAt (rmsBefore);
            const auto t0 = std::chrono::steady_clock::now();
            designer.designLinearCorrected (design, fs, LinearPhaseEngine::kFirTaper, bl.centreHz.data(), bl.numBands, ir.data());
            const double ms = 1000.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            const double after = worstAt (rmsAfter);
            std::printf ("quality %d (%6d taps) %-12s centres: before %6.2f dB (rms %5.2f)   after %6.2f dB (rms %5.2f)   %.1f ms\n", qi, n, pat.name,
                         before, rmsBefore, after, rmsAfter, ms);
        }
    }
}

TEST_CASE ("Natural phase: accuracy against the analog prototype for each delay (measurement)", "[.research]")
{
    using namespace zygote::eq::dsp;
    const double fs = 48000.0;
    const int n = 16384;
    FirDesigner designer;
    designer.prepare (14, LinearPhaseEngine::kFirOversample);
    const int m = designer.gridSize();
    std::vector<std::complex<double>> grid ((size_t) (m / 2 + 1));
    std::vector<double> ir ((size_t) n);
    const auto layout = (size_t) static_cast<int> (LayoutId::Third31);
    struct Curve { const char* name; std::function<void (EqParameters&)> set; };
    const Curve curves[] = {
        { "vocal", [layout] (EqParameters& p) { p.gains[layout][10] = -3.0; p.gains[layout][22] = 4.0; p.gains[layout][28] = 6.0; } },
        { "HP48 40 Hz + LP12 16 kHz", [] (EqParameters& p) { p.hpOn = p.lpOn = true; p.hpFreq = 40.0; p.hpSlope = 48; p.lpFreq = 16000.0; p.lpSlope = 12; } },
        { "alternating +-12", [layout] (EqParameters& p) { for (int b = 0; b < 31; ++b) p.gains[layout][(size_t) b] = (b % 2 == 0) ? 12.0 : -12.0; } },
        { "air +12 at 16k and 20k", [layout] (EqParameters& p) { p.gains[layout][29] = 12.0; p.gains[layout][30] = 12.0; } },
    };
    for (const auto& c : curves)
    {
        EqParameters p;
        c.set (p);
        GraphicSolver solver;
        const auto design = makeDesign (p, fs, solver);
        for (int k = 0; k <= m / 2; ++k)
            grid[(size_t) k] = design.analogResponse ((double) k * fs / m);
        for (int delay : { 32, 64, 128, 192, 256, 384, 512 })
        {
            designer.designFromComplexGrid (grid.data(), delay, 0.25, ir.data());
            double magErr = 0.0, phaseErr = 0.0, pre = 0.0, total = 0.0;
            for (double f = 20.0; f < 20000.0; f *= std::exp2 (1.0 / 24.0))
            {
                // FIR response with the delay removed, against the analog prototype.
                std::complex<double> acc;
                for (int t = 0; t < n; ++t)
                    acc += ir[(size_t) t] * std::polar (1.0, -kTwoPi * f * (t - delay) / fs);
                const auto want = design.analogResponse (f);
                magErr = std::max (magErr, std::abs (20.0 * std::log10 (std::abs (acc) / std::abs (want))));
                if (std::abs (want) > 1.0e-3 && f > 100.0)
                    phaseErr = std::max (phaseErr, std::abs (std::arg (acc / want)) * 180.0 / kPi);
            }
            for (int t = 0; t < n; ++t)
            {
                total += ir[(size_t) t] * ir[(size_t) t];
                if (t < delay)
                    pre += ir[(size_t) t] * ir[(size_t) t];
            }
            std::printf ("%-26s delay %4d (%5.2f ms): magnitude error %6.3f dB, phase error %6.2f deg (100 Hz-20 kHz), energy before the delay %6.1f dB\n",
                         c.name, delay, 1000.0 * delay / fs, magErr, phaseErr, 10.0 * std::log10 (std::max (pre / total, 1.0e-30)));
        }
    }
}
