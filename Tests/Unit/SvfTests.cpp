#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Filters/PassFilters.h"
#include "DSP/Filters/Svf.h"

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;

namespace
{
std::vector<BiquadCoefficients> sampleDesigns (double fs)
{
    std::vector<BiquadCoefficients> v;
    for (double f : { 20.0, 31.6, 100.0, 1000.0, 5000.0, 15849.0, 0.45 * fs })
        for (double q : { 0.5, 1.4, 4.3, 12.0 })
            for (double g : { -18.0, -3.0, 6.0, 18.0 })
            {
                v.push_back (design::peakingMatched (f, q, g, fs));
                v.push_back (design::peakingBilinear (f, q, g, fs));
                v.push_back (design::lowShelfBilinear (f, 0.7071, g, fs));
                v.push_back (design::highShelfBilinear (f, 0.7071, g, fs));
            }
    for (int slope = 6; slope <= 48; slope += 6)
        for (double f : { 25.0, 400.0, 12000.0 })
        {
            const auto hp = butterworthHighPass (f, slope, fs), lp = butterworthLowPass (f, slope, fs);
            for (int s = 0; s < hp.count; ++s)
                v.push_back (hp.sections[(std::size_t) s]);
            for (int s = 0; s < lp.count; ++s)
                v.push_back (lp.sections[(std::size_t) s]);
        }
    v.push_back (design::notch (1000.0, 4.0, fs));
    v.push_back (design::bandPass (1000.0, 4.0, fs));
    return v;
}
} // namespace

TEST_CASE ("The SVF realises exactly the same response as the biquad it is mapped from", "[filters][svf]")
{
    for (double fs : { 44100.0, 192000.0 })
        for (const auto& c : sampleDesigns (fs))
        {
            Biquad tdf;
            Svf svf;
            tdf.setCoefficients (c);
            svf.setCoefficients (SvfCoefficients::fromBiquad (c));
            std::mt19937 rng (7);
            std::normal_distribution<double> noise;
            double maxErr = 0.0, maxRef = 1.0e-12;
            for (int n = 0; n < 4000; ++n)
            {
                const double x = (n == 0 ? 1.0 : 0.0) + 0.1 * noise (rng);
                const double a = tdf.process (x), b = svf.process (x);
                maxErr = std::max (maxErr, std::abs (a - b));
                maxRef = std::max (maxRef, std::abs (a));
            }
            INFO ("fs " << fs << " b " << c.b0 << " " << c.b1 << " " << c.b2 << " a " << c.a1 << " " << c.a2);
            CHECK (maxErr <= 1.0e-9 * maxRef);
        }
}

TEST_CASE ("Identity coefficients map to an exact pass-through SVF", "[filters][svf]")
{
    Svf svf;
    svf.setCoefficients (SvfCoefficients::fromBiquad (BiquadCoefficients::identity()));
    for (double x : { 0.25, -1.0, 0.123456789, 3.0e-20 })
        CHECK (svf.process (x) == x);
}

TEST_CASE ("Alternating stable coefficient sets: the SVF state stays bounded", "[filters][svf][stability]")
{
    // Worst case for direct forms: two stable, very different sections swapped every sample.
    const double fs = 48000.0;
    const auto a = design::peakingMatched (30.0, 12.0, 18.0, fs);
    const auto b = design::peakingMatched (12000.0, 0.3, -18.0, fs);
    const auto sa = SvfCoefficients::fromBiquad (a), sb = SvfCoefficients::fromBiquad (b);
    Svf svf;
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    double maxOut = 0.0;
    for (int n = 0; n < 200000; ++n)
    {
        svf.setCoefficients ((n & 1) ? sa : sb);
        const double y = svf.process (u (rng));
        REQUIRE (std::isfinite (y));
        maxOut = std::max (maxOut, std::abs (y));
    }
    CHECK (maxOut < 1.0e4); // bounded (the static gains are at most +18 dB)
}
