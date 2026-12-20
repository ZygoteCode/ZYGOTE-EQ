#include "DSP/EqProcessor.h"
#include "DSP/PhaseEngine/FirDesigner.h"
#include "Support/TargetSets.h"

#include <catch2/catch_test_macros.hpp>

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
