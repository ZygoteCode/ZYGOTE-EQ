#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Filters/PassFilters.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
double digitalDb (const BiquadCoefficients& c, double f, double fs)
{
    const double w = kTwoPi * f / fs;
    return c.magnitudeDb (BiquadCoefficients::sinHalfSquared (w));
}

double analogDb (double f, double f0, double q, double g)
{
    return 10.0 * std::log10 (design::analogPeakingMagnitudeSquared (f / f0, q, g));
}
} // namespace

TEST_CASE ("Matched bell equals the analog bell at DC, f0 and Nyquist", "[filters][matched]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    for (double f0 : { 25.0, 251.2, 1000.0, 3981.0, 10000.0, 15849.0, 19953.0 })
        for (double q : { 0.7, 1.414, 3.06, 4.32 })
            for (double g : { -18.0, -6.0, 6.0, 18.0 })
            {
                const auto c = design::peakingMatched (f0, q, g, fs);
                INFO ("fs " << fs << " f0 " << f0 << " q " << q << " g " << g);
                CHECK (std::abs (digitalDb (c, 0.0, fs)) < 1.0e-6);
                CHECK (digitalDb (c, f0, fs) == Approx (g).margin (1.0e-5));
                CHECK (digitalDb (c, 0.5 * fs, fs) == Approx (analogDb (0.5 * fs, f0, q, g)).margin (1.0e-5));
            }
}

TEST_CASE ("Matched bell: boost and cut are exact reciprocals, 0 dB is the identity", "[filters][matched]")
{
    const double fs = 48000.0;
    for (double f0 : { 40.0, 1000.0, 12589.0, 19953.0 })
        for (double g : { 1.0, 9.0, 24.0 })
        {
            const auto boost = design::peakingMatched (f0, 3.0, g, fs);
            const auto cut = design::peakingMatched (f0, 3.0, -g, fs);
            for (double f : { 20.0, 333.0, 5000.0, 17000.0, 23000.0 })
                CHECK (std::abs (digitalDb (boost, f, fs) + digitalDb (cut, f, fs)) < 1.0e-8);
        }
    const auto flat = design::peakingMatched (1000.0, 3.0, 0.0, fs);
    CHECK (flat.b0 == 1.0);
    CHECK (flat.b1 == 0.0);
    CHECK (flat.b2 == 0.0);
    CHECK (flat.a1 == 0.0);
    CHECK (flat.a2 == 0.0);
}

TEST_CASE ("Matched bell follows the analog bell far better than the bilinear bell near Nyquist", "[filters][matched]")
{
    // Values measured by Research/Python/zeq/matched_bell.py (DEVELOPMENT_LOG 2026-12-20).
    const double fs = 48000.0;
    auto maxDeviation = [fs] (bool matched, double f0, double q, double g) {
        const auto c = matched ? design::peakingMatched (f0, q, g, fs) : design::peakingBilinear (f0, q, g, fs);
        double worst = 0.0;
        for (double f = 20.0; f < 0.4995 * fs; f *= 1.01)
            worst = std::max (worst, std::abs (digitalDb (c, f, fs) - analogDb (f, f0, q, g)));
        return worst;
    };
    CHECK (maxDeviation (true, 15849.0, 4.318, 12.0) < 0.5);
    CHECK (maxDeviation (false, 15849.0, 4.318, 12.0) > 4.0);
    CHECK (maxDeviation (true, 8000.0, 2.871, 12.0) < 0.2);
    CHECK (maxDeviation (true, 1000.0, 2.871, 12.0) < 0.01);
}

TEST_CASE ("Matched bell is finite and stable over the whole parameter grid", "[filters][matched][stability]")
{
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (double f0 = 10.0; f0 < 0.5 * fs; f0 *= 1.25)
            for (double q : { 0.1, 0.5, 0.7071, 1.414, 2.87, 4.32, 10.0, 40.0 })
                for (double g : { -48.0, -36.0, -24.0, -12.0, -3.0, -0.1, 0.1, 3.0, 12.0, 24.0, 36.0, 48.0 })
                {
                    const auto c = design::peakingMatched (f0, q, g, fs);
                    INFO ("fs " << fs << " f0 " << f0 << " q " << q << " g " << g);
                    REQUIRE (c.isFinite());
                    REQUIRE (c.isStable (0.0));
                }
}

TEST_CASE ("Butterworth cascades: -3 dB at the cutoff, Butterworth asymptotes, stable", "[filters][pass]")
{
    const double fs = GENERATE (44100.0, 96000.0);
    for (int slope = 6; slope <= 48; slope += 6)
    {
        const int order = passOrderFromSlope (slope);
        REQUIRE (order == slope / 6);
        for (double fc : { 30.0, 200.0, 2000.0 })
        {
            const auto hp = butterworthHighPass (fc, slope, fs);
            const auto lp = butterworthLowPass (fc * 4.0, slope, fs);
            auto cascadeDb = [fs] (const PassFilterDesign& d, double f) {
                double db = 0.0;
                for (int s = 0; s < d.count; ++s)
                {
                    REQUIRE (d.sections[(std::size_t) s].isStable (0.0));
                    db += digitalDb (d.sections[(std::size_t) s], f, fs);
                }
                return db;
            };
            CHECK (cascadeDb (hp, fc) == Approx (-3.0103).margin (1.0e-3));
            CHECK (cascadeDb (lp, fc * 4.0) == Approx (-3.0103).margin (1.0e-3));
            // The cascade is the bilinear transform of the analog Butterworth pre-warped at the
            // cutoff, so |H|^2 = 1 / (1 + (K / W)^(2N)) for the high-pass and 1 / (1 + (W / K)^(2N))
            // for the low-pass, with W = tan(pi f / fs) and K = tan(pi fc / fs).
            auto exactHp = [&] (double f) {
                const double r = std::tan (kPi * fc / fs) / std::tan (kPi * f / fs);
                return -10.0 * std::log10 (1.0 + std::pow (r, 2.0 * order));
            };
            auto exactLp = [&] (double f) {
                const double r = std::tan (kPi * f / fs) / std::tan (kPi * fc * 4.0 / fs);
                return -10.0 * std::log10 (1.0 + std::pow (r, 2.0 * order));
            };
            for (double ratio : { 0.25, 0.5, 2.0, 8.0 })
            {
                const double f = std::min (fc * ratio, 0.45 * fs);
                CHECK (cascadeDb (hp, f) == Approx (exactHp (f)).margin (1.0e-6));
                CHECK (cascadeDb (lp, f) == Approx (exactLp (f)).margin (1.0e-6));
            }
        }
    }
}
