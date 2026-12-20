#include "DSP/AdaptiveEQ/AdaptiveBand.h"
#include "DSP/Core/Fft.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
std::vector<double> pinkNoise (int n, unsigned seed, double scale)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<double> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = scale * (b0 + b1 + b2 + w * 0.1848);
    }
    return v;
}
} // namespace

TEST_CASE ("Adaptive band: absolute mode follows the static gain law on a steady tone", "[adaptive]")
{
    const double fs = 48000.0;
    AdaptiveBand band;
    band.prepare (fs);
    AdaptiveBand::Settings s;
    s.enabled = true;
    s.relative = false;
    s.frequency = 1000.0;
    s.q = 2.0;
    s.thresholdDb = -20.0;
    s.rangeDb = 9.0;
    band.setSettings (s);
    // 1 kHz sine with RMS -12 dBFS: band level ~ -12 dB, 8 dB over the threshold (beyond the 6 dB knee) -> -9 dB.
    const double amp = std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0);
    for (int n = 0; n < (int) fs; ++n)
    {
        const double x = amp * std::sin (kTwoPi * 1000.0 * n / fs);
        band.detect (x);
        band.process (0, x);
    }
    CHECK (band.detectorDb() == Approx (-12.0).margin (0.3));
    CHECK (band.gainDb() == Approx (-9.0).margin (0.02));
}

TEST_CASE ("Adaptive band: relative mode ignores the input gain and catches a resonance", "[adaptive]")
{
    const double fs = 48000.0;
    auto run = [fs] (double inputGainDb, bool resonance) {
        AdaptiveBand band;
        band.prepare (fs);
        AdaptiveBand::Settings s;
        s.enabled = true;
        s.relative = true;
        s.frequency = 315.0;
        s.q = 4.0;
        s.thresholdDb = 3.0;
        s.rangeDb = 12.0;
        band.setSettings (s);
        const auto noise = pinkNoise ((int) (3 * fs), 9u, std::pow (10.0, inputGainDb / 20.0) * 0.05);
        Biquad res;
        res.setCoefficients (design::peakingMatched (315.0, 8.0, 12.0, fs));
        double sum = 0.0;
        int count = 0;
        for (size_t n = 0; n < noise.size(); ++n)
        {
            const double x = resonance ? res.process (noise[n]) : noise[n];
            band.detect (x);
            band.process (0, x);
            if (n > (size_t) fs)
            {
                sum += band.gainDb();
                ++count;
            }
        }
        return sum / count;
    };
    const double clean = run (0.0, false), quiet = run (-20.0, true), loud = run (0.0, true);
    INFO ("mean gain: clean " << clean << ", resonance " << loud << ", resonance -20 dB " << quiet);
    CHECK (clean > -1.0);           // pink noise alone barely triggers
    CHECK (loud < -4.0);            // a +12 dB resonance is cut
    CHECK (std::abs (loud - quiet) < 0.5); // input gain does not matter
}

TEST_CASE ("Adaptive band: fixed band-pass coefficients keep the output bounded under any modulation", "[adaptive][stability]")
{
    const double fs = 48000.0;
    AdaptiveBand band;
    band.prepare (fs);
    AdaptiveBand::Settings s;
    s.enabled = true;
    s.relative = false;
    s.frequency = 120.0;
    s.q = 12.0;
    s.thresholdDb = -40.0;
    s.rangeDb = 24.0;
    s.attackMs = 0.5;
    s.releaseMs = 10.0;
    band.setSettings (s);
    std::mt19937 rng (4);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    double peak = 0.0;
    for (int n = 0; n < 200000; ++n)
    {
        // Bursts switching the trigger on and off as fast as possible.
        const double x = ((n / 300) % 2 == 0 ? 1.0 : 0.001) * u (rng);
        band.detect (x);
        const double y = band.process (0, x);
        REQUIRE (std::isfinite (y));
        peak = std::max (peak, std::abs (y));
    }
    CHECK (peak < 4.0);
}

TEST_CASE ("Adaptive band: a disabled band is an exact pass-through", "[adaptive]")
{
    AdaptiveBand band;
    band.prepare (48000.0);
    for (double x : { 0.5, -0.25, 0.125, 1.0e-9 })
    {
        band.detect (x);
        CHECK (band.process (0, x) == x);
    }
}
