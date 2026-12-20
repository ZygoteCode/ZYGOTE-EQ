#include "DSP/Filters/BiquadDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
double gainDbAt (const BiquadCoefficients& c, double f, double fs)
{
    return 20.0 * std::log10 (std::abs (c.response (kTwoPi * f / fs)));
}

double measuredSineGainDb (BiquadCoefficients c, double f, double fs)
{
    Biquad b;
    b.setCoefficients (c);
    const int settle = (int) (fs * 0.5), measure = (int) (fs * 0.5);
    double inPow = 0.0, outPow = 0.0;
    for (int n = 0; n < settle + measure; ++n)
    {
        const double x = std::sin (kTwoPi * f * n / fs);
        const double y = b.process (x);
        if (n >= settle)
        {
            inPow += x * x;
            outPow += y * y;
        }
    }
    return 10.0 * std::log10 (outPow / inPow);
}
} // namespace

TEST_CASE ("Peaking filter hits its gain at f0, is flat at DC and Nyquist, and boost/cut are reciprocal", "[filters]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    for (double f0 : { 31.62, 251.2, 1000.0, 3981.0, 12589.0 })
        for (double g : { -18.0, -6.0, 3.0, 12.0 })
        {
            const auto boost = design::peakingBilinear (f0, 4.32, g, fs);
            CHECK (gainDbAt (boost, f0, fs) == Approx (g).margin (1.0e-7));
            CHECK (std::abs (gainDbAt (boost, 0.0, fs)) < 1.0e-7);
            CHECK (std::abs (gainDbAt (boost, 0.5 * fs, fs)) < 1.0e-6);
            const auto cut = design::peakingBilinear (f0, 4.32, -g, fs);
            for (double f : { 20.0, 200.0, 2000.0, 15000.0 })
                CHECK (std::abs (gainDbAt (boost, f, fs) + gainDbAt (cut, f, fs)) < 1.0e-7);
        }
}

TEST_CASE ("Shelves, pass filters and notch have the expected asymptotes", "[filters]")
{
    const double fs = 48000.0;
    const auto ls = design::lowShelfBilinear (200.0, 0.7071, 6.0, fs);
    CHECK (gainDbAt (ls, 0.0, fs) == Approx (6.0).margin (1.0e-9));
    CHECK (std::abs (gainDbAt (ls, 0.5 * fs, fs)) < 1.0e-6);
    const auto hs = design::highShelfBilinear (5000.0, 0.7071, -9.0, fs);
    CHECK (std::abs (gainDbAt (hs, 0.0, fs)) < 1.0e-9);
    CHECK (gainDbAt (hs, 0.5 * fs, fs) == Approx (-9.0).margin (1.0e-6));

    const auto lp = design::lowPass (1000.0, 0.7071, fs);
    CHECK (std::abs (gainDbAt (lp, 0.0, fs)) < 1.0e-9);
    CHECK (gainDbAt (lp, 1000.0, fs) == Approx (-3.0103).margin (1.0e-3));
    const auto hp = design::highPass (1000.0, 0.7071, fs);
    CHECK (gainDbAt (hp, 1000.0, fs) == Approx (-3.0103).margin (1.0e-3));
    CHECK (std::abs (gainDbAt (hp, 0.5 * fs, fs)) < 1.0e-6);
    const auto bp = design::bandPass (1000.0, 2.0, fs);
    CHECK (std::abs (gainDbAt (bp, 1000.0, fs)) < 1.0e-9);
    const auto nt = design::notch (1000.0, 2.0, fs);
    CHECK (std::abs (nt.response (kTwoPi * 1000.0 / fs)) < 1.0e-9);

    const auto lp1 = design::lowPassFirstOrder (1000.0, fs);
    CHECK (gainDbAt (lp1, 1000.0, fs) == Approx (-3.0103).margin (1.0e-3));
    const auto hp1 = design::highPassFirstOrder (1000.0, fs);
    CHECK (gainDbAt (hp1, 1000.0, fs) == Approx (-3.0103).margin (1.0e-3));
}

TEST_CASE ("Butterworth section Q values and bandwidth conversions", "[filters]")
{
    CHECK (design::butterworthSectionQ (2, 0) == Approx (0.70710678).margin (1.0e-8));
    CHECK (design::butterworthSectionQ (4, 0) == Approx (1.30656296).margin (1.0e-8));
    CHECK (design::butterworthSectionQ (4, 1) == Approx (0.54119610).margin (1.0e-8));
    CHECK (design::qFromOctaves (1.0) == Approx (1.41421356).margin (1.0e-8));
    CHECK (design::qFromOctaves (1.0 / 3.0) == Approx (4.318473).margin (1.0e-6));
    for (double oct : { 0.1, 1.0 / 3.0, 2.0 / 3.0, 1.0, 2.0, 3.0 })
        CHECK (design::octavesFromQ (design::qFromOctaves (oct)) == Approx (oct).margin (1.0e-10));
}

TEST_CASE ("Every design is finite and stable across the parameter space", "[filters][stability]")
{
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (double f0 : { 1.0, 10.0, 20.0, 100.0, 1000.0, 10000.0, 20000.0, 0.45 * fs, 0.4999 * fs, 1.0e9 })
            for (double q : { 0.01, 0.05, 0.3, 0.7071, 4.32, 30.0, 100.0, 1000.0 })
                for (double g : { -60.0, -48.0, -12.0, 0.0, 12.0, 48.0, 60.0 })
                {
                    for (const auto& c : { design::peakingBilinear (f0, q, g, fs), design::lowShelfBilinear (f0, q, g, fs),
                                           design::highShelfBilinear (f0, q, g, fs), design::lowPass (f0, q, fs),
                                           design::highPass (f0, q, fs), design::bandPass (f0, q, fs), design::notch (f0, q, fs),
                                           design::lowPassFirstOrder (f0, fs), design::highPassFirstOrder (f0, fs) })
                    {
                        REQUIRE (c.isFinite());
                        REQUIRE (c.isStable (0.0));
                    }
                }
}

TEST_CASE ("Closed-form magnitude agrees with the complex response and with a filtered sine", "[filters]")
{
    const double fs = 48000.0;
    const auto c = design::peakingBilinear (2500.0, 1.4, 7.5, fs);
    for (double f : { 30.0, 700.0, 2500.0, 9000.0, 21000.0 })
    {
        const double w = kTwoPi * f / fs;
        CHECK (c.magnitudeSquared (BiquadCoefficients::sinHalfSquared (w)) == Approx (std::norm (c.response (w))).epsilon (1.0e-12));
    }
    CHECK (measuredSineGainDb (c, 2500.0, fs) == Approx (7.5).margin (0.01));
    CHECK (measuredSineGainDb (c, 300.0, fs) == Approx (gainDbAt (c, 300.0, fs)).margin (0.01));
}
