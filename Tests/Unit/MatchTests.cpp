// Match EQ: long-term spectra and the curve that moves a programme towards a reference.

#include "DSP/Analysis/SpectrumMatcher.h"
#include "DSP/Filters/Biquad.h"
#include "DSP/Bands/CurveFitter.h"
#include "DSP/Bands/EqDesign.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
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
    return setting ({ band (BandShape::LowShelf, 140.0, 4.0, 0.7071), band (BandShape::Bell, 500.0, -5.0, 0.9), band (BandShape::Bell, 2500.0, 4.0, 0.8),
                      band (BandShape::HighShelf, 8000.0, -3.0, 0.7071) });
}

std::vector<float> through (const EqDesign& d, const std::vector<float>& x)
{
    std::vector<Biquad> chain;
    for (const auto& b : d.bands)
        for (int k = 0; k < b.count; ++k)
        {
            chain.emplace_back();
            chain.back().setCoefficients (b.digital[(size_t) k]);
        }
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

/** Largest difference between the match curve and the known one (level-neutral over [low, high]). */
double worstError (const EqDesign& d, const SpectrumMatcher::Spectrum& curve, const SpectrumMatcher::Settings& s, double from, double to)
{
    double mean = 0.0, worst = 0.0;
    int count = 0;
    for (int b = 0; b < SpectrumMatcher::kBands; ++b)
    {
        const double f = SpectrumMatcher::bandCentreHz (b);
        if (f >= s.lowHz && f <= s.highHz)
        {
            mean += d.magnitudeDb (f);
            ++count;
        }
    }
    mean /= count;
    for (double f = from; f <= to; f *= 1.1)
        worst = std::max (worst, std::abs (SpectrumMatcher::curveAt (curve, f) - (d.magnitudeDb (f) - mean)));
    return worst;
}
} // namespace

TEST_CASE ("Match EQ recovers a known curve from the same programme through it", "[match]")
{
    const double fs = 48000.0;
    const auto p = knownCurve();
    const auto design = makeDesign (p, fs);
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
    const auto curve = SpectrumMatcher::matchCurve (ref.powers(), src.powers(), s);
    const double worst = worstError (design, curve, s, 45.0, 15000.0);
    INFO ("worst error " << worst << " dB");
    CHECK (worst < 0.35);

    // As free bands: a handful is enough, and they give the curve back.
    std::vector<double> hz, db, weight;
    for (double f = 30.0; f < 18000.0; f *= 1.04)
    {
        hz.push_back (f);
        db.push_back (SpectrumMatcher::curveAt (curve, f));
        weight.push_back (1.0);
    }
    const auto fit = fitCurve (hz, db, weight, {});
    INFO ("bands " << fit.bands.size() << ", worst " << fit.worstDb << " dB");
    CHECK (fit.bands.size() <= 10);
    CHECK (fit.worstDb < 0.6);
}

TEST_CASE ("Match EQ with independent programme and reference noise", "[match]")
{
    const double fs = 48000.0;
    const auto design = makeDesign (knownCurve(), fs);
    const auto source = pink ((int) (30 * fs), 41u);
    const auto reference = through (design, pink ((int) (30 * fs), 42u));
    SpectrumMatcher::Accumulator src, ref;
    src.prepare (fs);
    ref.prepare (fs);
    src.push (source.data(), (int) source.size());
    ref.push (reference.data(), (int) reference.size());
    SpectrumMatcher::Settings s;
    const auto curve = SpectrumMatcher::matchCurve (ref.powers(), src.powers(), s);
    const double worst = worstError (design, curve, s, 63.0, 15000.0);
    INFO ("worst error " << worst << " dB");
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
    SECTION ("amount 0 gives a flat curve; the range limits it")
    {
        SpectrumMatcher::Spectrum r {}, q {};
        for (int b = 0; b < SpectrumMatcher::kBands; ++b)
        {
            q[(size_t) b] = 1.0e-6;
            r[(size_t) b] = 1.0e-6 * std::pow (10.0, (b < 120 ? 20.0 : -20.0) / 10.0);
        }
        SpectrumMatcher::Settings s;
        s.amount = 0.0;
        for (double v : SpectrumMatcher::matchCurve (r, q, s))
            CHECK (v == 0.0);
        s.amount = 1.0;
        s.rangeDb = 3.0;
        for (double v : SpectrumMatcher::matchCurve (r, q, s))
            CHECK (std::abs (v) <= 3.0 + 1.0e-12);
    }
}
