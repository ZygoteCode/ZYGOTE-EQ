#include "DSP/Analysis/ProblemFinder.h"
#include "DSP/Filters/BiquadDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
constexpr double kFs = 48000.0;

std::vector<float> pinkNoise (int n, unsigned seed, double scale)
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

std::vector<float> filter (std::vector<float> x, const BiquadCoefficients& c)
{
    Biquad b;
    b.setCoefficients (c);
    for (auto& s : x)
        s = (float) b.process (s);
    return x;
}

std::vector<ProblemFinder::Finding> analyse (const std::vector<float>& x)
{
    ProblemFinder p;
    p.prepare (kFs);
    p.push (x.data(), (int) x.size());
    return p.findings (0.25);
}

const ProblemFinder::Finding* find (const std::vector<ProblemFinder::Finding>& f, ProblemFinder::Kind k)
{
    for (const auto& x : f)
        if (x.kind == k)
            return &x;
    return nullptr;
}
} // namespace

TEST_CASE ("Problem finder: pink noise has no problem, silence gives nothing", "[problems]")
{
    for (const auto& f : analyse (pinkNoise ((int) (12 * kFs), 3u, 0.05)))
    {
        INFO (f.title << " deviation " << f.deviationDb << " confidence " << f.confidence);
        CHECK (f.confidence < 0.5);
    }
    CHECK (analyse (std::vector<float> ((size_t) (12 * kFs), 0.0f)).empty());
    CHECK (analyse (pinkNoise ((int) (2 * kFs), 3u, 0.05)).empty()); // fewer than 3 s analysed
}

TEST_CASE ("Problem finder: a low-mid excess is reported as mud with its measured size", "[problems]")
{
    const auto x = filter (pinkNoise ((int) (12 * kFs), 5u, 0.05), design::peakingMatched (250.0, 1.0, 8.0, kFs));
    const auto f = analyse (x);
    const auto* mud = find (f, ProblemFinder::Kind::Mud);
    REQUIRE (mud != nullptr);
    INFO ("deviation " << mud->deviationDb << " centre " << mud->centreHz);
    CHECK (mud->deviationDb > 3.0);
    CHECK (mud->deviationDb < 9.0);
    CHECK (mud->centreHz >= 160.0);
    CHECK (mud->centreHz <= 400.0);
    CHECK (mud->confidence > 0.5);
    CHECK (std::string (mud->explanation).size() > 20);
}

TEST_CASE ("Problem finder: rumble, thin and dull material", "[problems]")
{
    // Rumble: strong 25 Hz tone on pink noise.
    auto rumble = pinkNoise ((int) (12 * kFs), 7u, 0.05);
    for (size_t n = 0; n < rumble.size(); ++n)
        rumble[n] += (float) (0.3 * std::sin (kTwoPi * 25.0 * (double) n / kFs));
    CHECK (find (analyse (rumble), ProblemFinder::Kind::Rumble) != nullptr);

    // Thin: high-pass at 250 Hz (24 dB/oct).
    auto thin = pinkNoise ((int) (12 * kFs), 8u, 0.05);
    thin = filter (thin, design::highPass (250.0, 0.5412, kFs));
    thin = filter (thin, design::highPass (250.0, 1.3066, kFs));
    CHECK (find (analyse (thin), ProblemFinder::Kind::Thin) != nullptr);

    // Dull: a broad -10 dB dip at 4 kHz.
    const auto dull = filter (pinkNoise ((int) (12 * kFs), 9u, 0.05), design::peakingMatched (4000.0, 0.7, -10.0, kFs));
    CHECK (find (analyse (dull), ProblemFinder::Kind::Dull) != nullptr);
}

TEST_CASE ("Problem finder: the input level does not change the findings", "[problems]")
{
    const auto x = filter (pinkNoise ((int) (12 * kFs), 5u, 0.05), design::peakingMatched (3500.0, 1.2, 7.0, kFs));
    auto quiet = x;
    for (auto& s : quiet)
        s *= 0.1f;
    const auto a = analyse (x), b = analyse (quiet);
    REQUIRE_FALSE (a.empty());
    REQUIRE (a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i)
    {
        CHECK (a[i].kind == b[i].kind);
        CHECK (a[i].deviationDb == Catch::Approx (b[i].deviationDb).margin (1.0e-6));
    }
}

// Diagnostic print-out (hidden; run with -s): band levels, trend and findings of a test signal.
TEST_CASE ("Problem finder diagnostic", "[.pfdiag]")
{
    const auto x = filter (pinkNoise ((int) (12 * kFs), 9u, 0.05), design::peakingMatched (4000.0, 0.7, -10.0, kFs));
    ProblemFinder p;
    p.prepare (kFs);
    p.push (x.data(), (int) x.size());
    const auto f = p.findings (0.0);
    for (int b = 0; b < ProblemFinder::kBands; ++b)
        UNSCOPED_INFO (ProblemFinder::bandCentreHz (b) << " Hz level " << p.bandLevelsDb()[(size_t) b] << " trend " << p.trendDb()[(size_t) b]);
    for (const auto& x2 : f)
        UNSCOPED_INFO ("finding " << x2.title << " dev " << x2.deviationDb << " conf " << x2.confidence);
    UNSCOPED_INFO ("analysed " << p.analysedSeconds() << " slope " << p.trendSlopeDbPerOctave());
    CHECK (p.analysedSeconds() > 0.0);
}