#include "DSP/Core/Fft.h"
#include "DSP/EqProcessor.h"
#include "DSP/GainCompensation/GainCompensator.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;

namespace
{
std::vector<float> pink (int n, unsigned seed, double scale)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<float> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (auto& x : v)
    {
        // Paul Kellet's refined pink-noise filter.
        const double w = u (rng);
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        const double p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        x = (float) (scale * p);
    }
    return v;
}

double integratedLoudness (const std::vector<float>& x, double fs)
{
    LoudnessMeter m;
    m.prepare (fs, 1);
    const float* ch[1] = { x.data() };
    m.process (ch, 1, (int) x.size());
    return m.integratedLufs();
}

/** Noise with the Curve-mode reference spectrum: power density f^-1.5 and a 60 Hz second-order
    high-pass, synthesised in the frequency domain (random phases) over 2^20 samples. */
std::vector<float> referenceNoise (double fs, unsigned seed)
{
    constexpr int order = 20, n = 1 << order;
    RealFft fft (order);
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> phase (0.0, kTwoPi);
    std::vector<std::complex<double>> bins ((size_t) n / 2 + 1);
    for (int k = 1; k < n / 2; ++k)
    {
        const double f = k * fs / n;
        const double hp = 1.0 / std::sqrt (1.0 + std::pow (60.0 / f, 4.0));
        bins[(size_t) k] = std::polar (std::pow (f, -0.75) * hp, phase (rng));
    }
    std::vector<double> x ((size_t) n);
    fft.inverse (bins.data(), x.data());
    double peak = 0.0;
    for (double v : x)
        peak = std::max (peak, std::abs (v));
    std::vector<float> out ((size_t) n);
    for (int i = 0; i < n; ++i)
        out[(size_t) i] = (float) (0.25 * x[(size_t) i] / peak);
    return out;
}

/** Measured K-weighted loudness change of each battery curve on `input`, and the worst error of the
    compensator in the given mode. */
double worstPredictionError (const std::vector<float>& input, double fs, GainCompensator::Mode mode)
{
    const double inLufs = integratedLoudness (input, fs);
    const std::pair<const char*, EqParameters> battery[] = {
        { "vocal", vocalSetting() },
        { "low shelf", setting ({ band (BandShape::LowShelf, 150.0, 9.0, 0.7071) }) },
        { "high shelf", setting ({ band (BandShape::HighShelf, 3000.0, -9.0, 0.7071) }) },
        { "mid boost", setting ({ band (BandShape::Bell, 1500.0, 9.0, 0.7) }) },
        { "tilt", setting ({ band (BandShape::FlatTilt, 800.0, 9.0) }) },
        { "cuts", setting ({ band (BandShape::LowCut, 200.0, 0.0, 0.7071, 24), band (BandShape::HighCut, 6000.0, 0.0, 0.7071, 12) }) },
    };
    double worst = 0.0;
    for (const auto& [name, p] : battery)
    {
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (fs, 4096, 1);
        auto out = input;
        for (size_t s = 0; s < out.size(); s += 4096)
        {
            float* ch[1] = { out.data() + s };
            eq.process (ch, 1, (int) std::min<size_t> (4096, out.size() - s));
        }
        const double measured = integratedLoudness (out, fs) - inLufs;
        GainCompensator g;
        g.prepare (fs);
        g.setMode (mode, true);
        g.setDesign (makeDesign (p, fs));
        for (float x : input)
            g.analyse (x);
        UNSCOPED_INFO (name << ": measured " << measured << ", predicted " << g.predictedChangeDb());
        worst = std::max (worst, std::abs (g.predictedChangeDb() - measured));
    }
    return worst;
}
} // namespace

TEST_CASE ("Program-mode compensation predicts the loudness change of real curves on pink noise", "[gaincomp]")
{
    const double fs = 48000.0;
    const double worst = worstPredictionError (pink ((int) (20 * fs), 3u, 0.05), fs, GainCompensator::Mode::Program);
    INFO ("worst program-mode error " << worst << " dB");
    CHECK (worst <= 0.15);
}

TEST_CASE ("Curve-mode compensation is exact on its reference spectrum", "[gaincomp]")
{
    const double fs = 48000.0;
    const double worst = worstPredictionError (referenceNoise (fs, 8u), fs, GainCompensator::Mode::Curve);
    INFO ("worst curve-mode error " << worst << " dB");
    CHECK (worst <= 0.2);
}
TEST_CASE ("Compensation is 0 dB for a flat curve and in Off mode", "[gaincomp]")
{
    GainCompensator g;
    g.prepare (48000.0);
    EqParameters p;
    g.setDesign (makeDesign (p, 48000.0));
    g.setMode (GainCompensator::Mode::Curve, true);
    CHECK (std::abs (g.compensationDb()) < 1.0e-9);
    p = setting ({ band (BandShape::Bell, 1000.0, 9.0, 0.2) });
    g.setDesign (makeDesign (p, 48000.0));
    CHECK (g.compensationDb() < -4.0);
    g.setMode (GainCompensator::Mode::Off, true);
    CHECK (g.compensationDb() == 0.0);
}
