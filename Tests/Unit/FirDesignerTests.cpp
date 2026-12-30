#include "DSP/EqProcessor.h"
#include "DSP/PhaseEngine/FirDesigner.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <cmath>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;

namespace
{
std::vector<double> gridOf (const EqDesign& d, double fs, int points)
{
    std::vector<double> m ((size_t) points / 2 + 1);
    for (int k = 0; k <= points / 2; ++k)
        m[(size_t) k] = std::pow (10.0, d.magnitudeDb (std::min (k * fs / points, 0.5 * fs * (1.0 - 1.0e-9)), StereoMode::Stereo) / 20.0);
    return m;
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
    const auto d = makeDesign (vocalSetting(), fs);
    FirDesigner designer;
    designer.prepare (14);
    const int n = designer.size();
    std::vector<double> ir ((size_t) n);
    const auto grid = gridOf (d, fs, n);
    designer.designLinear (grid.data(), ir.data());
    double asym = 0.0, peak = 0.0;
    for (int m = 1; m < n / 2; ++m)
    {
        asym = std::max (asym, std::abs (ir[(size_t) (n / 2 + m)] - ir[(size_t) (n / 2 - m)]));
        peak = std::max (peak, std::abs (ir[(size_t) (n / 2 + m)]));
    }
    CHECK (asym <= 1.0e-12 * std::max (1.0, peak));
    const auto mag = magnitudeOf (ir);
    double worst = 0.0;
    for (int k = 20; k < n / 2; ++k)
    {
        const double f = k * fs / n;
        worst = std::max (worst, std::abs (20.0 * std::log10 (mag[(size_t) k]) - d.magnitudeDb (f)));
    }
    CHECK (worst < 1.0e-6);
}

TEST_CASE ("Mixed-phase FIR keeps the magnitude; alpha = 1 approaches the minimum-phase IIR", "[phase][fir]")
{
    const double fs = 48000.0;
    const auto d = makeDesign (vocalSetting(), fs);
    FirDesigner designer;
    designer.prepare (16);
    const int n = designer.size();
    std::vector<double> ir ((size_t) n);
    const auto grid = gridOf (d, fs, n);
    for (double alpha : { 0.25, 0.5, 1.0 })
    {
        designer.designMixed (grid.data(), alpha, alpha >= 1.0 ? 0 : (int) ((1.0 - alpha) * n / 2), ir.data());
        const auto mag = magnitudeOf (ir);
        double worst = 0.0;
        for (int k = 80; k < n / 2; k += 7)
            worst = std::max (worst, std::abs (20.0 * std::log10 (mag[(size_t) k]) - d.magnitudeDb (k * fs / n)));
        INFO ("alpha " << alpha << " magnitude deviation " << worst);
        CHECK (worst < 1.0e-6);
    }

    // alpha = 1, delay 0: compare with the impulse response of the real minimum-phase processor.
    designer.designMixed (grid.data(), 1.0, 0, ir.data());
    const auto p = vocalSetting();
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
