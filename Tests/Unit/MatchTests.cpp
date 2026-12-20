// Match EQ: long-term spectra and the curve that moves a programme towards a reference.

#include "DSP/Analysis/SpectrumMatcher.h"
#include "DSP/Filters/Biquad.h"
#include "DSP/ZPBA/EqDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
std::vector<float> pink (int n, unsigned seed, double scale = 0.05)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<float> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = (float) (scale * (b0 + b1 + b2 + w * 0.1848));
    }
    return v;
}

EqParameters knownCurve()
{
    EqParameters p;
    p.layout = LayoutId::Third31;
    p.mode = BandMode::Precision;
    auto& g = p.gains[(size_t) static_cast<int> (LayoutId::Third31)];
    for (int b = 0; b < 31; ++b)
        g[(size_t) b] = 5.0 * std::sin (0.25 * b + 1.0);
    return p;
}

std::vector<float> through (const EqDesign& d, const std::vector<float>& x)
{
    std::vector<Biquad> chain ((size_t) d.bands.numBands);
    for (int b = 0; b < d.bands.numBands; ++b)
        chain[(size_t) b].setCoefficients (d.bandSections[(size_t) b]);
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = x[i];
        for (auto& s : chain)
            v = s.process (v);
        y[i] = (float) v;
    }
    return y;
}

/** The known curve at the band centres minus its mean over the matched range (the matcher is
    level-neutral over [low, high]). */
std::vector<double> expectedSliders (const EqDesign& d, double fs, const SpectrumMatcher::Settings& s)
{
    double mean = 0.0;
    int count = 0;
    for (int b = 0; b < SpectrumMatcher::kBands; ++b)
    {
        const double f = SpectrumMatcher::bandCentreHz (b);
        if (f >= s.lowHz && f <= s.highHz)
        {
            mean += d.bandsMagnitudeDb (f, fs);
            ++count;
        }
    }
    mean /= count;
    const auto& l = bandLayout (LayoutId::Third31);
    std::vector<double> e ((size_t) l.numBands);
    for (int b = 0; b < l.numBands; ++b)
        e[(size_t) b] = d.bandsMagnitudeDb (l.centreHz[(size_t) b], fs) - mean;
    return e;
}
} // namespace

TEST_CASE ("Match EQ recovers a known curve from the same programme through it", "[match]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    const auto p = knownCurve();
    const auto design = makeDesign (p, fs, solver);
    const auto source = pink ((int) (12 * fs), 31u);
    const auto reference = through (design, source);

    SpectrumMatcher::Accumulator src, ref;
    src.prepare (fs);
    ref.prepare (fs);
    src.push (source.data(), (int) source.size());
    ref.push (reference.data(), (int) reference.size());
    REQUIRE (src.seconds() > 11.0);

    SpectrumMatcher::Settings s;
    s.lowHz = 30.0;
    s.highHz = 18000.0;
    std::vector<double> sliders (31);
    SpectrumMatcher::slidersFor (ref.powers(), src.powers(), s, LayoutId::Third31, sliders.data());
    const auto expected = expectedSliders (design, fs, s);
    const auto& l = bandLayout (LayoutId::Third31);
    double worst = 0.0;
    for (int b = 0; b < 31; ++b)
        if (l.centreHz[(size_t) b] >= 40.0 && l.centreHz[(size_t) b] <= 16000.0)
            worst = std::max (worst, std::abs (sliders[(size_t) b] - expected[(size_t) b]));
    INFO ("worst slider error " << worst << " dB");
    CHECK (worst < 0.25);
}

TEST_CASE ("Match EQ with independent programme and reference noise", "[match]")
{
    const double fs = 48000.0;
    GraphicSolver solver;
    const auto design = makeDesign (knownCurve(), fs, solver);
    const auto source = pink ((int) (30 * fs), 41u);
    const auto reference = through (design, pink ((int) (30 * fs), 42u));
    SpectrumMatcher::Accumulator src, ref;
    src.prepare (fs);
    ref.prepare (fs);
    src.push (source.data(), (int) source.size());
    ref.push (reference.data(), (int) reference.size());
    SpectrumMatcher::Settings s;
    std::vector<double> sliders (31);
    SpectrumMatcher::slidersFor (ref.powers(), src.powers(), s, LayoutId::Third31, sliders.data());
    const auto expected = expectedSliders (design, fs, s);
    const auto& l = bandLayout (LayoutId::Third31);
    double worst = 0.0;
    for (int b = 0; b < 31; ++b)
        if (l.centreHz[(size_t) b] >= 63.0 && l.centreHz[(size_t) b] <= 16000.0)
            worst = std::max (worst, std::abs (sliders[(size_t) b] - expected[(size_t) b]));
    INFO ("worst slider error " << worst << " dB");
    CHECK (worst < 1.0);
}

TEST_CASE ("Match EQ spectra: silence gate, rate independence, amount and range", "[match]")
{
    SECTION ("silence is not averaged in")
    {
        SpectrumMatcher::Accumulator a;
        a.prepare (48000.0);
        std::vector<float> zeros (48000 * 5, 0.0f);
        a.push (zeros.data(), (int) zeros.size());
        CHECK_FALSE (a.hasData());
        const auto x = pink (48000 * 2, 7u);
        a.push (x.data(), (int) x.size());
        CHECK (a.hasData());
        CHECK (a.seconds() < 2.1);
    }
    SECTION ("band powers add up to the mean square at every supported rate")
    {
        double reference = 0.0;
        for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            SpectrumMatcher::Accumulator a;
            a.prepare (fs);
            std::vector<float> x ((size_t) (3 * fs));
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (kTwoPi * 1000.0 * (double) i / fs));
            a.push (x.data(), (int) x.size());
            const auto pw = a.powers();
            double total = 0.0, nearTone = 0.0;
            for (int b = 0; b < SpectrumMatcher::kBands; ++b)
            {
                total += pw[(size_t) b];
                if (std::abs (std::log2 (SpectrumMatcher::bandCentreHz (b) / 1000.0)) < 0.25)
                    nearTone += pw[(size_t) b];
            }
            INFO ("fs " << fs << ": total " << total << ", within 1/4 octave " << nearTone);
            CHECK (total == Approx (0.125).epsilon (0.02)); // 0.5^2 / 2
            CHECK (nearTone / total > 0.99);
            if (reference == 0.0)
                reference = nearTone;
            CHECK (10.0 * std::log10 (nearTone / reference) == Approx (0.0).margin (0.1));
        }
    }
    SECTION ("amount 0 gives flat sliders; the range limits them")
    {
        SpectrumMatcher::Spectrum r {}, q {};
        for (int b = 0; b < SpectrumMatcher::kBands; ++b)
        {
            q[(size_t) b] = 1.0e-6;
            r[(size_t) b] = 1.0e-6 * std::pow (10.0, (b < 120 ? 20.0 : -20.0) / 10.0);
        }
        SpectrumMatcher::Settings s;
        s.amount = 0.0;
        std::vector<double> sliders (31);
        SpectrumMatcher::slidersFor (r, q, s, LayoutId::Third31, sliders.data());
        for (double v : sliders)
            CHECK (v == 0.0);
        s.amount = 1.0;
        s.rangeDb = 3.0;
        SpectrumMatcher::slidersFor (r, q, s, LayoutId::Third31, sliders.data());
        for (double v : sliders)
            CHECK (std::abs (v) <= 3.0 + 1.0e-12);
    }
}
