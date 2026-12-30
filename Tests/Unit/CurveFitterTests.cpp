#include "DSP/Bands/CurveFitter.h"
#include "DSP/Bands/EqDesign.h"
#include "DSP/Legacy/LegacyImport.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
struct Curve
{
    std::vector<double> hz, db, weight;
};

template <typename F>
Curve sample (F&& f, int points = 200)
{
    Curve c;
    for (int i = 0; i < points; ++i)
    {
        c.hz.push_back (20.0 * std::pow (1000.0, (double) i / (points - 1)));
        c.db.push_back (f (c.hz.back()));
        c.weight.push_back (1.0);
    }
    return c;
}

double worstAgainst (const CurveFit& fit, const Curve& c)
{
    EqParameters p;
    for (std::size_t i = 0; i < fit.bands.size() && i < p.bands.size(); ++i)
        p.bands[i] = fit.bands[i];
    const auto d = makeDesign (p, 48000.0);
    double worst = 0.0;
    for (std::size_t i = 0; i < c.hz.size(); ++i)
        if (c.db[i] > -12.0)
            worst = std::max (worst, std::abs (d.magnitudeDb (c.hz[i], StereoMode::Stereo, true) - c.db[i]));
    return worst;
}
} // namespace

TEST_CASE ("Curve fit finds a few bells again", "[fit]")
{
    const auto p = setting ({ band (BandShape::Bell, 120.0, 4.0, 1.2), band (BandShape::Bell, 700.0, -5.0, 2.0), band (BandShape::Bell, 4500.0, 3.0, 0.8) });
    const auto d = makeDesign (p, 48000.0);
    const auto c = sample ([&] (double f) { return d.magnitudeDb (f, StereoMode::Stereo, true); });
    CurveFitSettings s;
    s.toleranceDb = 0.05;
    const auto fit = fitCurve (c.hz, c.db, c.weight, s);
    INFO ("bands " << fit.bands.size() << " worst " << fit.worstDb);
    CHECK (fit.bands.size() <= 5);
    CHECK (fit.worstDb < 0.1);
}

TEST_CASE ("Curve fit: shelves, a drawn hump, cuts at the ends", "[fit]")
{
    const auto p = setting ({ band (BandShape::LowShelf, 150.0, -4.0, 0.7071), band (BandShape::HighShelf, 6000.0, 6.0, 0.7071), band (BandShape::Bell, 1200.0, 3.0, 1.5) });
    const auto d = makeDesign (p, 48000.0);
    auto c = sample ([&] (double f) { return d.magnitudeDb (f, StereoMode::Stereo, true); });
    CurveFitSettings s;
    s.toleranceDb = 0.15;
    auto fit = fitCurve (c.hz, c.db, c.weight, s);
    INFO ("shelves: bands " << fit.bands.size() << " worst " << fit.worstDb);
    CHECK (fit.worstDb < 0.3);
    CHECK (fit.bands.size() <= 6);

    // Freehand: straight lines, as a mouse draws them.
    c = sample ([] (double f) {
        const double o = std::log2 (f / 20.0);
        return o < 3.0 ? 0.0 : o < 4.0 ? 6.0 * (o - 3.0) : o < 5.0 ? 6.0 - 6.0 * (o - 4.0) : o < 7.0 ? -4.0 * std::sin (kPi * 0.5 * (o - 5.0)) : 0.0;
    });
    s.maxBands = 8;
    s.toleranceDb = 0.4;
    fit = fitCurve (c.hz, c.db, c.weight, s);
    INFO ("drawn: bands " << fit.bands.size() << " worst " << fit.worstDb);
    CHECK (fit.worstDb < 0.8);

    // A steep fall at both ends becomes two cuts.
    const auto cuts = makeDesign (setting ({ band (BandShape::LowCut, 90.0, 0.0, 0.7071, 24), band (BandShape::HighCut, 9000.0, 0.0, 0.7071, 12),
                                             band (BandShape::Bell, 1000.0, 4.0, 1.0) }),
                                  48000.0);
    c = sample ([&] (double f) { return cuts.magnitudeDb (f, StereoMode::Stereo, true); });
    s = {};
    fit = fitCurve (c.hz, c.db, c.weight, s);
    INFO ("cuts: bands " << fit.bands.size() << " worst " << fit.worstDb);
    REQUIRE (fit.bands.size() >= 3);
    CHECK (std::count_if (fit.bands.begin(), fit.bands.end(), [] (const auto& b) { return shapeIsCut (b.shape); }) == 2);
    CHECK (worstAgainst (fit, c) < 1.2);
}

TEST_CASE ("Old sessions: the fader curve of 0.6.0 comes back as free bands", "[legacy]")
{
    using namespace legacy;
    std::mt19937 rng (21);
    std::normal_distribution<double> gauss;
    double worstOfAll = 0.0;
    for (int n = 0; n < 24; ++n)
    {
        Settings s;
        s.layout = static_cast<LayoutId> (n % 3);
        s.mode = static_cast<BandMode> ((n / 3) % 4);
        const int bands = bandLayout (s.layout).numBands;
        // A smooth random curve of +-9 dB.
        double phase = gauss (rng), slope = 0.4 * gauss (rng);
        for (int b = 0; b < bands; ++b)
        {
            const double t = (double) b / bands;
            s.gains[(std::size_t) b] = std::round (10.0 * (5.0 * std::sin (6.0 * t + phase) + 3.0 * std::sin (13.0 * t * (1.0 + 0.2 * slope)))) / 10.0;
        }
        const auto imported = importBands (s);
        REQUIRE (! imported.empty());
        REQUIRE (imported.size() <= (std::size_t) kNumBands);
        EqParameters p;
        for (std::size_t i = 0; i < imported.size(); ++i)
            p.bands[i] = imported[i];
        const auto d = makeDesign (p, 48000.0);
        double worst = 0.0;
        for (double f = 20.0; f < 20000.0; f *= 1.03)
            worst = std::max (worst, std::abs (d.magnitudeDb (f, StereoMode::Stereo, true) - faderCurveDb (s, StereoMode::Stereo, f, 48000.0)));
        INFO ("case " << n << " bands " << imported.size() << " worst " << worst);
        CHECK (worst < 1.0);
        worstOfAll = std::max (worstOfAll, worst);
    }
    INFO ("worst of all " << worstOfAll);
    CHECK (worstOfAll < 1.0);
}

TEST_CASE ("Old sessions: pass filters, placements, adaptive bands and dynamic faders", "[legacy]")
{
    using namespace legacy;
    Settings s;
    s.hpOn = true;
    s.hpFreq = 80.0;
    s.hpSlope = 18;
    s.stereo = StereoMode::Mid;
    s.placement.fill (StereoMode::Mid);
    s.gains[20] = 4.0;
    s.placement[20] = StereoMode::Side;
    s.gains[10] = -3.0;
    s.adaptive[0].enabled = true;
    s.adaptive[0].frequency = 6500.0;
    s.adaptive[0].relative = false;
    s.adaptive[0].thresholdDb = -30.0;
    s.adaptive[0].rangeDb = 6.0;
    s.adaptive[1].enabled = true;
    s.adaptive[1].boost = true;
    s.adaptive[1].rangeDb = 4.0;
    s.dynamicsOn = true;
    s.dynamicRange[15] = -5.0;
    const auto bands = importBands (s);
    auto count = [&] (auto&& test) { return std::count_if (bands.begin(), bands.end(), test); };
    CHECK (count ([] (const auto& b) { return b.shape == BandShape::LowCut && b.slope == 18 && b.placement == StereoMode::Mid && b.frequency == 80.0; }) == 1);
    CHECK (count ([] (const auto& b) { return b.placement == StereoMode::Side && b.gainDb > 3.0 && ! b.dynamic(); }) >= 1);
    CHECK (count ([] (const auto& b) { return b.dynamic() && b.detection == BandDetection::Fixed && b.rangeDb == -6.0; }) == 1);
    CHECK (count ([] (const auto& b) { return b.dynamic() && b.gainDb == 4.0 && b.rangeDb == -4.0; }) == 1); // boost below a threshold
    CHECK (count ([] (const auto& b) { return b.dynamic() && b.detection == BandDetection::Auto && b.rangeDb == -5.0; }) == 1);
    CHECK (importBands (Settings {}).empty());
}
