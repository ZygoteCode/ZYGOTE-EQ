#include "DSP/AdaptiveEQ/AdaptiveBand.h"
#include "DSP/Core/Fft.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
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

TEST_CASE ("Adaptive band-pass variants against the analog prototype (measurement)", "[adaptive][bpmeasure]")
{
    // Analog BP_a(jx) = (j x / Q) / (1 - x^2 + j x / Q), x = f / f0; adaptive bell = 1 + (K - 1) BP.
    const double fs = 48000.0;
    struct Variant
    {
        const char* name;
        BiquadCoefficients (*make) (double, double, double);
    };
    const Variant variants[] = { { "bilinear", &design::bandPass },
                                 { "matched-magnitude", &design::bandPassMatched },
                                 { "matched-zero-phase", &design::bandPassMatchedZeroPhase } };
    for (double f0 : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0 })
        for (double q : { 0.7, 2.0, 6.0 })
        {
            double bpErr[3] {}, bellErr[3] {};
            for (int v = 0; v < 3; ++v)
            {
                const auto c = variants[v].make (f0, q, fs);
                const auto at = [&] (double f) { return c.response (kTwoPi * f / fs); };
                if (v > 0)
                {
                    CHECK (std::abs (at (f0)) == Approx (1.0).margin (1.0e-9));
                    CHECK (std::abs (c.b0 + c.b1 + c.b2) <= 1.0e-15 * (std::abs (c.b0) + std::abs (c.b2))); // zero at DC
                }
                if (v == 2)
                    CHECK (std::abs (std::arg (at (f0))) < 1.0e-9);
                for (double f = 20.0; f < 0.4999 * fs; f *= 1.01)
                {
                    const double x = f / f0;
                    const std::complex<double> bpa = std::complex<double> (0.0, x / q) / std::complex<double> (1.0 - x * x, x / q);
                    const auto h = at (f);
                    if (std::abs (bpa) > 0.063) // within 24 dB of the peak: where the detector's band matters
                        bpErr[v] = std::max (bpErr[v], std::abs (20.0 * std::log10 (std::abs (h) / std::abs (bpa))));
                    for (double g : { -9.0, 9.0 })
                    {
                        const double k1 = std::pow (10.0, g / 20.0) - 1.0;
                        bellErr[v] = std::max (bellErr[v], std::abs (20.0 * std::log10 (std::abs (1.0 + k1 * h) / std::abs (1.0 + k1 * bpa))));
                    }
                }
            }
            INFO ("BPM f0 " << f0 << " Q " << q << " | |BP| err (24 dB region) bilinear " << bpErr[0] << ", mag " << bpErr[1] << ", zero-phase "
                            << bpErr[2] << " | bell +-9 dB err bilinear " << bellErr[0] << ", mag " << bellErr[1] << ", zero-phase " << bellErr[2]);
            // Measured 2026-12-20 (docs/MEASUREMENTS.md): the detector uses the magnitude-matched band-pass,
            // the audio path the zero-phase one; both beat the bilinear design in every case here.
            CHECK (bpErr[1] <= bpErr[0]);
            CHECK (bellErr[2] <= bellErr[0]);
        }
}

namespace
{
/** Research model of the relative detector with free detector Q, flank spacing and flank Q. */
struct DetectorModel
{
    Biquad band, low, high;
    double aEnv = 0.0, eBand = 0.0, eLow = 0.0, eHigh = 0.0;
    DetectorModel (double f, double qDetector, double spacing, double qFlank, double fs)
    {
        band.setCoefficients (design::bandPassMatched (f, qDetector, fs));
        low.setCoefficients (design::bandPassMatched (std::max (5.0, f / spacing), qFlank, fs));
        high.setCoefficients (design::bandPassMatched (std::min (f * spacing, 0.45 * fs), qFlank, fs));
        aEnv = std::exp (-1.0 / (std::clamp (8.0 * qDetector / f, 0.005, 0.5) * fs));
    }
    double step (double x)
    {
        const double b = band.process (x), lo = low.process (x), hi = high.process (x);
        eBand = b * b + aEnv * (eBand - b * b);
        eLow = lo * lo + aEnv * (eLow - lo * lo);
        eHigh = hi * hi + aEnv * (eHigh - hi * hi);
        return 10.0 * std::log10 (std::max (eBand, 1.0e-20)) - 10.0 * std::log10 (std::max (0.5 * (eLow + eHigh), 1.0e-20));
    }
};
} // namespace

TEST_CASE ("Relative detector variants: contrast and noise spread (measurement)", "[.research]")
{
    const double fs = 48000.0;
    const auto noise = pinkNoise ((int) (20 * fs), 77u, 0.05);
    auto bw = [] (double q) { return 2.0 * std::asinh (1.0 / (2.0 * q)) / std::log (2.0); };
    struct Variant
    {
        const char* name;
        double qMul, minOct, octMul, flankQMul;
    };
    const Variant variants[] = { { "A wide (0.4.0)", 1.0, 0.5, 1.0, 1.0 },
                                 { "B Qd 2Q, flanks >= 1 oct, 2 BW", 2.0, 1.0, 2.0, 1.0 },
                                 { "C Qd 3Q, flanks >= 1 oct, 2 BW", 3.0, 1.0, 2.0, 1.0 },
                                 { "D Qd 2Q, flanks >= 0.75 oct, 1.5 BW", 2.0, 0.75, 1.5, 1.0 },
                                 { "E Qd 2Q, flanks >= 1 oct, 2 BW, flank Q/2", 2.0, 1.0, 2.0, 0.5 } };
    for (double f : { 250.0, 1000.0, 5000.0 })
        for (double q : { 1.0, 2.0, 4.0, 8.0 })
            for (const auto& v : variants)
            {
                const double spacing = std::pow (2.0, std::max (v.minOct, v.octMul * bw (q)));
                auto measure = [&] (double resonanceDb, double& mean, double& p5, double& p95) {
                    DetectorModel d (f, v.qMul * q, spacing, v.flankQMul * q, fs);
                    Biquad res;
                    res.setCoefficients (design::peakingMatched (f, q, resonanceDb, fs));
                    std::vector<double> readings;
                    for (size_t n = 0; n < noise.size(); ++n)
                    {
                        const double l = d.step (resonanceDb != 0.0 ? res.process (noise[n]) : noise[n]);
                        if (n > (size_t) (2 * fs) && n % 480 == 0)
                            readings.push_back (l);
                    }
                    std::sort (readings.begin(), readings.end());
                    double s = 0.0;
                    for (double r : readings)
                        s += r;
                    mean = s / (double) readings.size();
                    p5 = readings[readings.size() / 20];
                    p95 = readings[readings.size() * 19 / 20];
                };
                double m0, a0, b0, m6, a6, b6, m12, a12, b12;
                measure (0.0, m0, a0, b0);
                measure (6.0, m6, a6, b6);
                measure (12.0, m12, a12, b12);
                std::printf ("%5.0f Hz Q%-2.0f %-44s noise %+5.2f [%+5.2f %+5.2f]  +6: %+5.2f (sep %+5.2f)  +12: %+5.2f (sep %+5.2f)\n", f, q, v.name,
                             m0, a0, b0, m6 - m0, a6 - b0, m12 - m0, a12 - b0);
                (void) b6;
                (void) b12;
            }
}

TEST_CASE ("Adaptive band: focused relative detection raises the contrast of a resonance (about doubles it up to Q 3)", "[adaptive]")
{
    const double fs = 48000.0;
    const auto noise = pinkNoise ((int) (12 * fs), 21u, 0.05);
    auto meanReading = [&] (bool focused, double resonanceDb, double f, double q) {
        AdaptiveBand band;
        band.prepare (fs);
        AdaptiveBand::Settings s;
        s.enabled = true;
        s.relative = true;
        s.focused = focused;
        s.frequency = f;
        s.q = q;
        s.rangeDb = 0.0; // measure only
        band.setSettings (s);
        Biquad res;
        res.setCoefficients (design::peakingMatched (f, q, resonanceDb, fs));
        double sum = 0.0;
        int count = 0;
        for (size_t n = 0; n < noise.size(); ++n)
        {
            band.detect (resonanceDb != 0.0 ? res.process (noise[n]) : noise[n]);
            if (n > (size_t) (2 * fs) && n % 64 == 0)
            {
                sum += band.detectorDb();
                ++count;
            }
        }
        return sum / count;
    };
    for (double f : { 300.0, 3000.0 })
        for (double q : { 2.0, 6.0 })
        {
            const double wideNoise = meanReading (false, 0.0, f, q), wideRes = meanReading (false, 12.0, f, q);
            const double focusNoise = meanReading (true, 0.0, f, q), focusRes = meanReading (true, 12.0, f, q);
            INFO (f << " Hz Q " << q << ": wide " << wideNoise << " / " << wideRes << ", focused " << focusNoise << " / " << focusRes);
            CHECK (std::abs (focusNoise) < 1.5);                                // pink noise still reads about 0 dB
            CHECK (focusRes - focusNoise > (q <= 3.0 ? 1.6 : 1.3) * (wideRes - wideNoise)); // about doubled up to Q 3
            CHECK (focusRes - focusNoise > 6.5);                                 // a +12 dB resonance reads over 6.5 dB
        }
    CHECK (AdaptiveBand::pinkPower (1.0) == Approx (2.0 * std::atan (std::sqrt (3.0)) / std::sqrt (3.0)));
    CHECK (AdaptiveBand::pinkPower (0.5) == Approx (2.0));
}
