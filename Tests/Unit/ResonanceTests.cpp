#include "DSP/Analysis/ResonanceDetector.h"
#include "DSP/Filters/BiquadDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <random>
#include <string>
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

/** Band-limited sawtooth melody: notes of 0.5 s cycling through 12 pitch classes (C3..B3), with an
    optional vibrato depth in cents (5.5 Hz). */
std::vector<float> melody (int n, double vibratoCents = 0.0)
{
    std::vector<float> v ((size_t) n);
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const int note = (i / (int) (0.5 * kFs)) % 12;
        double f0 = 130.81 * std::exp2 (note / 12.0);
        f0 *= std::exp2 (vibratoCents / 1200.0 * std::sin (kTwoPi * 5.5 * i / kFs));
        phase += kTwoPi * f0 / kFs;
        double s = 0.0;
        for (int h = 1; h * f0 < 10000.0; ++h)
            s += std::sin (h * phase) / h;
        v[(size_t) i] = (float) (0.1 * s);
    }
    return v;
}

std::vector<float> throughBell (std::vector<float> x, double f, double q, double g)
{
    Biquad b;
    b.setCoefficients (design::peakingMatched (f, q, g, kFs));
    for (auto& s : x)
        s = (float) b.process (s);
    return x;
}

std::vector<ResonanceDetector::Candidate> analyse (const std::vector<float>& x)
{
    ResonanceDetector d;
    d.prepare (kFs);
    d.push (x.data(), (int) x.size());
    return d.candidates (8);
}

const ResonanceDetector::Candidate* near (const std::vector<ResonanceDetector::Candidate>& c, double f, double tolerance)
{
    for (const auto& x : c)
        if (std::abs (x.frequency / f - 1.0) <= tolerance)
            return &x;
    return nullptr;
}
} // namespace

// Acceptance tests from the research report (docs/RESEARCH.md, resonances): pink noise through a fixed
// resonance (+9 dB, Q 8, 315 Hz) gives f within 1 %, Q within 20 % and a strong confidence (>= 0.8)
// within 10 s; a sawtooth melody over the 12 pitch classes gives no strong detection; vibrato, silence,
// background noise and +-20 dB of input gain do not change the outcome.
TEST_CASE ("Resonance detector finds a fixed resonance in pink noise", "[resonance]")
{
    const auto x = throughBell (pinkNoise ((int) (10 * kFs), 1u, 0.05), 315.0, 8.0, 9.0);
    const auto c = analyse (x);
    REQUIRE_FALSE (c.empty());
    const auto* r = near (c, 315.0, 0.01);
    REQUIRE (r != nullptr);
    INFO ("f " << r->frequency << " Q " << r->q << " prominence " << r->prominenceDb << " confidence " << r->confidence
          << " (prom " << r->sProminence << ", pers " << r->sPersistence << ", stab " << r->sStability << ", harm " << r->sHarmonic
          << ", xnote " << r->sCrossNote << ")");
    CHECK (r->confidence >= 0.8);
    CHECK (r->q == Catch::Approx (8.0).epsilon (0.2));
    CHECK (r->suggestedCutDb < -2.0);
}

TEST_CASE ("Note partials of a changing melody are not reported as resonances", "[resonance]")
{
    const auto c = analyse (melody ((int) (12 * kFs)));
    for (const auto& x : c)
    {
        INFO ("candidate at " << x.frequency << " Hz, confidence " << x.confidence << " (harm " << x.sHarmonic << ", xnote "
                              << x.sCrossNote << ", pers " << x.sPersistence << ")");
        CHECK (x.confidence < 0.6);
    }
}

TEST_CASE ("A resonance under a melody with noise is found, the partials are not", "[resonance]")
{
    auto mix = melody ((int) (12 * kFs));
    const auto noise = pinkNoise ((int) mix.size(), 2u, 0.02);
    for (size_t i = 0; i < mix.size(); ++i)
        mix[i] += noise[i];
    const auto c = analyse (throughBell (mix, 315.0, 8.0, 9.0));
    for (const auto& x : c)
        UNSCOPED_INFO ("mix candidate " << x.frequency << " Hz conf " << x.confidence << " prom " << x.prominenceDb << " stab " << x.sStability << " harm " << x.sHarmonic);
    const auto* r = near (c, 315.0, 0.01);
    REQUIRE (r != nullptr);
    INFO ("resonance confidence " << r->confidence);
    CHECK (r->confidence >= 0.6);
    for (const auto& x : c)
        if (std::abs (x.frequency / 315.0 - 1.0) > 0.02)
            CHECK (x.confidence < r->confidence);
}

TEST_CASE ("A resonance seen only through the partials of a clean melody is found", "[resonance]")
{
    // Research acceptance test: the sawtooth melody through the resonance, without any noise. Only the
    // partials sample the resonance (2nd harmonics of D3, D#3 and E3 fall within its bandwidth).
    const auto c = analyse (throughBell (melody ((int) (12 * kFs)), 315.0, 8.0, 9.0));
    for (const auto& x : c)
        UNSCOPED_INFO ("candidate " << x.frequency << " Hz conf " << x.confidence << " prom " << x.prominenceDb << " Q " << x.q
                                    << (x.fromPartials ? " (partials)" : " (residual)") << " pers " << x.sPersistence << " xnote "
                                    << x.sCrossNote);
    const auto* r = near (c, 315.0, 0.03);
    REQUIRE (r != nullptr);
    CHECK (r->fromPartials);
    CHECK (r->confidence >= 0.6);
    for (const auto& x : c)
        if (std::abs (x.frequency / 315.0 - 1.0) > 0.05)
            CHECK (x.confidence < 0.6);
}
TEST_CASE ("Vibrato partials are unstable, silence gives nothing, the level does not matter", "[resonance]")
{
    for (const auto& x : analyse (melody ((int) (8 * kFs), 50.0)))
    {
        INFO ("vibrato candidate " << x.frequency << " Hz conf " << x.confidence << " prom " << x.prominenceDb << " pers " << x.sPersistence
                                    << " stab " << x.sStability << " harm " << x.sHarmonic << " xnote " << x.sCrossNote << " Q " << x.q);
        CHECK (x.confidence < 0.6);
    }

    CHECK (analyse (std::vector<float> ((size_t) (4 * kFs), 0.0f)).empty());
    for (const auto& x : analyse (pinkNoise ((int) (8 * kFs), 11u, 0.05)))
    {
        INFO ("background noise candidate " << x.frequency << " Hz conf " << x.confidence);
        CHECK (x.confidence < 0.6);
    }

    const auto base = throughBell (pinkNoise ((int) (8 * kFs), 7u, 0.05), 800.0, 10.0, 9.0);
    const auto a = analyse (base);
    REQUIRE_FALSE (a.empty());
    for (float gain : { 0.1f, 10.0f }) // -20 dB and +20 dB
    {
        auto scaled = base;
        for (auto& s : scaled)
            s *= gain;
        const auto b = analyse (scaled);
        REQUIRE (a.size() == b.size());
        for (size_t i = 0; i < a.size(); ++i)
        {
            CHECK (a[i].frequency == Catch::Approx (b[i].frequency).epsilon (1.0e-6));
            CHECK (a[i].confidence == Catch::Approx (b[i].confidence).margin (1.0e-6));
        }
    }
}

// Diagnostic dump (hidden; set ZEQ_DIAG_DIR): per-frame state of the mix case at a few bins.
namespace zygote::eq::dsp
{
struct ResonanceDetectorProbe
{
    static const std::vector<double>& averageDb (const ResonanceDetector& d) { return d.averageDb; }
    static const std::vector<double>& levelDb (const ResonanceDetector& d) { return d.prevLevelDb; }
    static const std::vector<double>& avgFloorDb (const ResonanceDetector& d) { return d.avgFloorDb; }
    static const std::vector<double>& instFloorDb (const ResonanceDetector& d) { return d.prevInstFloorDb; }
    static const std::vector<unsigned char>& mask (const ResonanceDetector& d) { return d.prevMask; }
    static int f0Count (const ResonanceDetector& d) { return d.f0Count; }
    static double f0 (const ResonanceDetector& d, int i) { return d.f0s[(size_t) i]; }
    static int n (const ResonanceDetector& d) { return d.n; }
};
} // namespace zygote::eq::dsp

TEST_CASE ("Resonance detector diagnostic dump", "[.diag]")
{
    char* env = nullptr;
    size_t envLength = 0;
    if (_dupenv_s (&env, &envLength, "ZEQ_DIAG_DIR") != 0 || env == nullptr)
        SKIP ("ZEQ_DIAG_DIR not set");
    const std::string dirString (env);
    std::free (env);
    const char* dir = dirString.c_str();
    auto mix = melody ((int) (12 * kFs));
    const auto noise = pinkNoise ((int) mix.size(), 2u, 0.02);
    for (size_t i = 0; i < mix.size(); ++i)
        mix[i] += noise[i];
    mix = throughBell (mix, 315.0, 8.0, 9.0);
    ResonanceDetector d;
    d.prepare (kFs);
    const int n = ResonanceDetectorProbe::n (d);
    const double binHz = 0.5 * kFs / n;
    const std::vector<double> watch { 133.6, 212.6, 273.8, 311.1, 316.8, 328.4 };
    std::ofstream series (std::string (dir) + "/resonance_series.csv");
    series << "frame,f0count,f0a,f0b,f0c";
    for (double f : watch)
        series << ",avg_" << f << ",inst_" << f << ",mask_" << f << ",floor_" << f;
    series << "\n";
    std::vector<int> maskCount ((size_t) n + 1, 0);
    int frame = 0;
    const int hop = n / 4;
    for (size_t pos = 0; pos + (size_t) hop <= mix.size(); pos += (size_t) hop)
    {
        if (d.push (mix.data() + pos, hop) == 0)
            continue;
        ++frame;
        const auto& m = ResonanceDetectorProbe::mask (d);
        for (int k = 0; k <= n; ++k)
            maskCount[(size_t) k] += m[(size_t) k];
        series << frame << "," << ResonanceDetectorProbe::f0Count (d);
        for (int i = 0; i < 3; ++i)
            series << "," << (i < ResonanceDetectorProbe::f0Count (d) ? ResonanceDetectorProbe::f0 (d, i) : 0.0);
        for (double f : watch)
        {
            const auto k = (size_t) std::lround (f / binHz);
            series << "," << ResonanceDetectorProbe::averageDb (d)[k] << "," << ResonanceDetectorProbe::levelDb (d)[k] << ","
                   << (int) m[k] << "," << ResonanceDetectorProbe::avgFloorDb (d)[k];
        }
        series << "\n";
    }
    std::ofstream spec (std::string (dir) + "/resonance_spectrum.csv");
    spec << "hz,avg,floor,maskshare\n";
    for (int k = 1; k <= n; ++k)
        if (k * binHz <= 2000.0)
            spec << k * binHz << "," << ResonanceDetectorProbe::averageDb (d)[(size_t) k] << "," << ResonanceDetectorProbe::avgFloorDb (d)[(size_t) k]
                 << "," << (double) maskCount[(size_t) k] / frame << "\n";
    for (const auto& c : d.candidates (8))
        UNSCOPED_INFO ("diag candidate " << c.frequency << " conf " << c.confidence << " pers " << c.sPersistence << " stab " << c.sStability);
    CHECK (frame > 0);
}
