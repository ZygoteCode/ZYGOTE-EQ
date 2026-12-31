// The dynamic engine of 0.8.0 where it is hard: starts, pauses, changes of place, the ends of the spectrum. What a review found by
// measurement, one case for each, so that none of it comes back.

#include "DSP/EqProcessor.h"
#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Filters/Svf.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <functional>
#include <limits>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kTick = 32;

BandSettings moving (double hz, double range, BandDetection detection, double threshold = -30.0, double q = 1.5, BandShape shape = BandShape::Bell)
{
    auto b = band (shape, hz, 0.0, q);
    b.rangeDb = range;
    b.detection = detection;
    b.thresholdDb = threshold;
    return b;
}

/** Runs a signal through a setting and hands every 480 samples to `see` (time in seconds, telemetry). */
template <typename See>
void run (const EqParameters& p, std::vector<float>& l, std::vector<float>& r, See&& see)
{
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, 480, 2);
    for (int s = 0; s + 480 <= (int) l.size(); s += 480)
    {
        processStereo (eq, l, r, s, 480);
        see ((double) s / kRate, eq.getBlockTelemetry());
    }
}

/** Pink noise from 20 Hz to 20 kHz or so, about -20 dBFS. */
std::vector<float> pink (int n, unsigned seed, double gain = 0.1)
{
    const auto w = noise (n, seed, 1.0f);
    std::vector<float> x ((std::size_t) n);
    double b0 = 0.0, b1 = 0.0, b2 = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        b0 = 0.99765 * b0 + w[i] * 0.0990460;
        b1 = 0.963 * b1 + w[i] * 0.2965164;
        b2 = 0.57 * b2 + w[i] * 1.0526913;
        x[i] = (float) (gain * (b0 + b1 + b2 + w[i] * 0.1848));
    }
    return x;
}

/** The sound plays from the start, `change` happens at `at`; the largest action (dB) of the first band from there on. */
double largestAction (EqParameters p, std::vector<float> l, int at, const std::function<void (EqParameters&)>& change, const std::vector<float>* key = nullptr, std::vector<float>* output = nullptr)
{
    auto r = l;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, kTick, 2);
    double most = 0.0;
    for (int s = 0; s + kTick <= (int) l.size(); s += kTick)
    {
        if (s == at)
        {
            change (p);
            eq.setParameters (p);
        }
        const float* sc[2] = { key != nullptr ? key->data() + s : nullptr, key != nullptr ? key->data() + s : nullptr };
        processStereo (eq, l, r, s, kTick, key != nullptr ? sc : nullptr);
        if (s >= at)
            most = std::max (most, (double) std::abs (eq.getBlockTelemetry().bandActionDb[0]));
    }
    if (output != nullptr)
        *output = l;
    return most;
}

/** The loudest millisecond above 2 kHz (dBFS): what a click leaves. */
double clickDb (const std::vector<float>& x, int from, int to, double above = 2000.0, double fs = kRate)
{
    std::array<Svf, 4> hp;
    for (std::size_t k = 0; k < hp.size(); ++k)
        hp[k].setCoefficients (SvfCoefficients::fromBiquad (design::highPass (above, design::butterworthSectionQ (8, (int) k), fs)));
    double most = 0.0, sum = 0.0;
    for (int i = std::max (0, from - 9600); i < to; ++i)
    {
        double v = x[(std::size_t) i];
        for (auto& f : hp)
            v = f.process (v);
        if (i < from)
            continue;
        sum += v * v;
        if ((i - from) % 48 == 47)
        {
            most = std::max (most, sum / 48.0);
            sum = 0.0;
        }
    }
    return 10.0 * std::log10 (std::max (most, 1.0e-20));
}
} // namespace

TEST_CASE ("What the graph draws while a band moves is what is heard: every shape, slope, width and rate", "[dynamicbands][detail][one-to-one]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    std::mt19937 rng ((unsigned) fs);
    const auto any = [&rng] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
    double worst = 0.0;
    for (const auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::Tilt, BandShape::FlatTilt })
        for (int round = 0; round < 12; ++round)
        {
            // The side-chain holds the band somewhere on its way; an impulse shows the response it has there.
            constexpr int kSlopes[] { 12, 24, 48 };
            const double hz = 60.0 * std::pow (250.0, any (0.0, 1.0)), q = std::min (0.3 * std::pow (20.0, any (0.0, 1.0)), maxQFor (shape));
            auto b = moving (hz, (any (0.0, 1.0) < 0.6 ? -1.0 : 1.0) * any (3.0, round < 8 ? 18.0 : 30.0), BandDetection::Fixed, -20.0 - any (2.0, 22.0), q, shape);
            b.slope = shape == BandShape::FlatTilt ? 6 : kSlopes[round % 3];
            b.sidechain = true;
            b.freeDetection = true;
            b.detectLowHz = 500.0;
            b.detectHighHz = 2000.0;
            b.autoTime = false;
            b.attackMs = 1.0;
            const int settle = (int) (0.6 * fs) / kTick * kTick, length = (int) (0.5 * fs) / kTick * kTick;
            const auto key = sine (settle + length, 1000.0, fs, 0.1);
            std::vector<float> l ((std::size_t) (settle + length), 0.0f);
            l[(std::size_t) settle] = 0.5f;
            auto r = l;
            EqProcessor eq;
            eq.setParameters (setting ({ b }));
            eq.prepare (fs, kTick, 2);
            double gain = 0.0; // the mean of the first 10 ms of the response: a detector ripples by some hundredths of a dB
            int count = 0;
            for (int s = 0; s < (int) l.size(); s += kTick)
            {
                const float* sc[2] { key.data() + s, key.data() + s };
                processStereo (eq, l, r, s, kTick, sc);
                if (s >= settle && s < settle + (int) (0.010 * fs) && ++count > 0)
                    gain += eq.getBlockTelemetry().bandGainDb[0];
            }
            gain /= count;
            std::vector<double> ir;
            for (int i = settle; i < settle + length; ++i)
                ir.push_back (2.0 * l[(std::size_t) i]);
            BandDesign d;
            designBand (b, gain, q, fs, d);
            for (double f = 25.0; f < std::min (20000.0, 0.45 * fs); f *= 1.17)
            {
                const double w = kTwoPi * f / fs, drawn = 10.0 * std::log10 (d.digitalPower (BiquadCoefficients::sinHalfSquared (w)));
                if (drawn < -40.0)
                    continue;
                const double heard = responseDb (ir, f, fs);
                worst = std::max (worst, std::abs (heard - drawn));
                INFO (bandShapeName (shape) << " " << b.slope << " dB/oct, " << hz << " Hz, Q " << q << ", range " << b.rangeDb << ", now " << gain << " dB, " << fs << ": at " << f << " Hz heard " << heard << ", drawn " << drawn);
                CHECK (std::abs (heard - drawn) < 0.03);
            }
        }
    UNSCOPED_INFO ("largest difference " << worst << " dB at " << fs);
    CHECK (worst < 0.03);
}

TEST_CASE ("Equal sounds after pauses are all alike to an automatic band", "[dynamicbands][detail][onset]")
{
    // Half a second of pink noise, half a second of pause, silent or 50 dB softer: nothing ever jumps out.
    const int n = 48000 * 11;
    const double floor = GENERATE (0.0, 0.003);
    auto source = pink (n, 3), other = pink (n, 4);
    for (std::size_t i = 0; i < source.size(); ++i)
        if ((i / 24000) % 2 == 1)
        {
            source[i] *= (float) floor;
            other[i] *= (float) floor;
        }
    struct Case
    {
        BandShape shape;
        double hz, q;
        BandSpectral spectral;
    };
    const auto c = GENERATE (Case { BandShape::Bell, 150.0, 1.0, BandSpectral::Off }, Case { BandShape::Bell, 1000.0, 1.5, BandSpectral::Off }, Case { BandShape::Bell, 3000.0, 1.5, BandSpectral::Off },
                             Case { BandShape::Bell, 12000.0, 1.5, BandSpectral::Off }, Case { BandShape::HighShelf, 5000.0, 0.7, BandSpectral::Off }, Case { BandShape::LowShelf, 150.0, 0.7, BandSpectral::Off },
                             Case { BandShape::Tilt, 1000.0, 0.7, BandSpectral::Off }, Case { BandShape::Bell, 3000.0, 0.7, BandSpectral::Medium });
    auto b = moving (c.hz, -10.0, BandDetection::Auto, 0.0, c.q, c.shape);
    b.spectral = c.spectral;
    EqProcessor eq;
    eq.setParameters (setting ({ b }));
    eq.prepare (kRate, 96, 2);
    std::array<double, 250> after {}; // mean change at every 2 ms after the onset
    int onsets = 0;
    double elsewhere = 0.0;
    int moments = 0;
    for (int s = 0; s + 96 <= n; s += 96)
    {
        processStereo (eq, source, other, s, 96);
        if (s < 48000 * 5 || (s / 24000) % 2 == 1)
            continue;
        const int at = (s % 48000) / 96;
        const double g = std::abs (eq.getBlockTelemetry().bandActionDb[0]);
        onsets += at == 0 ? 1 : 0;
        after[(std::size_t) std::min (at, 249)] += g;
        elsewhere += g;
        ++moments;
    }
    double most = 0.0;
    for (int k = 0; k < 25; ++k) // 50 ms
        most = std::max (most, after[(std::size_t) k] / onsets);
    INFO (bandShapeName (c.shape) << " " << c.hz << " Hz" << (c.spectral != BandSpectral::Off ? ", spectral" : "") << ", pauses at " << floor << ": " << most << " dB after an onset, " << elsewhere / moments << " dB on average");
    CHECK (most < 0.35);
    CHECK (elsewhere / moments < 0.12);
}

TEST_CASE ("Nothing acts only because it was switched on, moved, or became something else", "[dynamicbands][detail][starts]")
{
    // A loud low tone and, where the band is, a soft one far below its threshold.
    const auto spectral = GENERATE (BandSpectral::Off, BandSpectral::Medium);
    const double phase = GENERATE (0.0, 0.3, 0.7);
    const int n = 72000, at = 48000;
    std::vector<float> x ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        x[(std::size_t) i] = (float) (0.5 * std::sin (kTwoPi * (80.0 * i / kRate + phase)) + 0.003 * std::sin (kTwoPi * 3060.0 * i / kRate));
    auto b = moving (3000.0, -12.0, BandDetection::Fixed, -40.0);
    b.spectral = spectral;
    b.autoTime = false;
    b.attackMs = 1.0;
    auto check = [&] (const char* what, BandSettings start, const std::function<void (BandSettings&)>& f, const std::vector<float>* key = nullptr) {
        const double most = largestAction (setting ({ start }), x, at, [&f] (EqParameters& p) { f (p.bands[0]); }, key);
        INFO (what << (spectral == BandSpectral::Off ? "" : ", spectral") << ": " << most << " dB");
        CHECK (most < 0.02);
    };
    CHECK (largestAction (setting ({ b }), x, 0, [] (EqParameters&) {}) < 0.02); // the sound starts in the middle
    auto off = b;
    off.on = false;
    check ("switched on", off, [] (BandSettings& s) { s.on = true; });
    auto still = b;
    still.rangeDb = 0.0;
    check ("gets its range", still, [] (BandSettings& s) { s.rangeDb = -12.0; });
    auto shelf = b;
    shelf.shape = BandShape::HighShelf;
    shelf.q = 0.7;
    check ("another shape", shelf, [&b] (BandSettings& s) { s = b; });
    check ("into a high shelf", b, [&shelf] (BandSettings& s) { s = shelf; });
    auto left = b;
    left.placement = StereoMode::Left;
    check ("another placement", left, [] (BandSettings& s) { s.placement = StereoMode::Mid; });
    auto relative = b;
    relative.detection = BandDetection::Relative;
    relative.thresholdDb = 24.0;
    check ("another threshold", relative, [&b] (BandSettings& s) { s = b; });
    check ("a region of its own", b, [] (BandSettings& s) { s.freeDetection = true; s.detectLowHz = 2000.0; s.detectHighHz = 9000.0; });
    // The side-chain was loud when the band last heard it, now it is silent.
    auto key = sine (n, 3000.0, kRate, 0.7);
    std::fill (key.begin() + 20000, key.end(), 0.0f);
    auto keyed = b;
    keyed.sidechain = true;
    check ("back to a side-chain that has fallen silent", b, [&keyed] (BandSettings& s) { s = keyed; }, &key);
    // From where it is loud to where it is soft, at once, as another preset does it: what it read there does not count here, and
    // it does not act on what lies between.
    auto low = b;
    low.thresholdDb = 0.0;
    low.frequency = 80.0;
    check ("moved away from the loud lows", low, [&b] (BandSettings& s) { s = b; s.frequency = 9000.0; });
}

TEST_CASE ("Relative threshold: plain pink noise is in balance at every place, width and rate", "[dynamicbands][detail]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const int n = (int) (5.0 * fs);
    // White noise shaped for each rate would not be the same sound: many sines, evenly spaced in pitch.
    std::vector<float> x ((std::size_t) n, 0.0f);
    std::mt19937 rng (5);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    for (double f = 20.0; f < 20000.0; f *= std::exp2 (1.0 / 24.0))
    {
        const double w = kTwoPi * f * std::exp2 ((u (rng) - 0.5) / 24.0) / fs;
        double re = std::cos (kTwoPi * u (rng)), im = std::sqrt (std::max (0.0, 1.0 - re * re));
        const double c = std::cos (w), s = std::sin (w);
        for (auto& v : x)
        {
            v += (float) (0.01 * im);
            const double next = re * c - im * s;
            im = re * s + im * c;
            re = next;
        }
    }
    EqParameters p;
    int k = 0;
    for (const double q : { 1.0, 3.0 })
        for (const double hz : { 40.0, 150.0, 500.0, 2000.0, 4000.0, 6000.0, 8000.0, 11000.0, 15000.0 })
            p.bands[(std::size_t) k++] = moving (hz, 1.0e-3, BandDetection::Relative, 0.0, q); // so small that nothing changes for the others
    auto l = x, r = x;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, 480, 2);
    std::array<double, kNumBands> over {};
    int count = 0;
    for (int s = 0; s + 480 <= n; s += 480)
    {
        processStereo (eq, l, r, s, 480);
        if (s < 2 * (int) fs)
            continue;
        ++count;
        for (int b = 0; b < k; ++b)
            over[(std::size_t) b] += eq.getBlockTelemetry().bandLevelDb[(std::size_t) b] - eq.getBlockTelemetry().bandThresholdDb[(std::size_t) b];
    }
    for (int b = 0; b < k; ++b)
    {
        INFO (p.bands[(std::size_t) b].frequency << " Hz, Q " << p.bands[(std::size_t) b].q << ", " << fs << ": " << over[(std::size_t) b] / count << " dB over its neighbourhood");
        CHECK (std::abs (over[(std::size_t) b] / count) < 0.7);
    }
}

TEST_CASE ("Every pitch counts the same for a spectral band", "[dynamicbands][detail][spectral]")
{
    const auto spectral = GENERATE (BandSpectral::Narrow, BandSpectral::Medium, BandSpectral::Wide);
    double least = 0.0, most = -100.0;
    for (int k = 0; k <= 8; ++k)
    {
        const double f = 1000.0 * std::exp2 (k / 96.0); // a semitone in eight steps
        auto b = moving (1000.0, -12.0, BandDetection::Fixed, -30.0, 0.5);
        b.spectral = spectral;
        auto l = sine (48000, f, kRate, 0.1), r = l;
        EqProcessor eq;
        eq.setParameters (setting ({ b }));
        eq.prepare (kRate, 480, 2);
        for (int s = 0; s < 48000; s += 480)
            processStereo (eq, l, r, s, 480);
        const double change = rmsDb (l, 36000, 48000) + 20.0;
        const double sine0 = 20.0 * std::log10 (std::sqrt (0.5));
        least = std::min (least, change - sine0);
        most = std::max (most, change - sine0);
    }
    INFO ("a lone tone moves by " << most << " to " << least << " dB, by its place between two channels");
    CHECK (most - least < (spectral == BandSpectral::Narrow ? 1.0 : 0.5));
}

TEST_CASE ("One sample beyond all measure is forgotten at once", "[dynamicbands][detail][robust]")
{
    const float huge = GENERATE (1.0e10f, 1.0e30f, 3.0e38f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN());
    const auto spectral = GENERATE (BandSpectral::Off, BandSpectral::Medium);
    for (const auto detection : { BandDetection::Fixed, BandDetection::Relative, BandDetection::Auto })
    {
        auto b = moving (1000.0, -12.0, detection, detection == BandDetection::Fixed ? -20.0 : 12.0, 0.7);
        b.offsetDb = 12.0;
        b.spectral = spectral;
        auto l = noise (48000 * 6, 9, 0.02f), r = l;
        l[24000] = huge;
        EqProcessor eq;
        eq.setParameters (setting ({ b }));
        eq.prepare (kRate, 480, 2);
        for (int s = 0; s < (int) l.size(); s += 480)
        {
            processStereo (eq, l, r, s, 480);
            if (s >= 48000 * 5)
            {
                INFO ("a sample of " << huge << ", detection " << (int) detection << (spectral == BandSpectral::Off ? "" : ", spectral") << ", after " << s / 48000.0 << " s");
                REQUIRE (std::isfinite (l[(std::size_t) s]));
                CHECK (std::abs (eq.getBlockTelemetry().bandActionDb[0]) < 0.05f);
            }
        }
    }
}

TEST_CASE ("A region of its own reads a tone in it at its level, up to the top, whichever end comes first", "[dynamicbands][detail]")
{
    const double fs = GENERATE (44100.0, 48000.0, 192000.0);
    const auto region = GENERATE (std::pair { 200.0, 2000.0 }, std::pair { 5000.0, 8000.0 }, std::pair { 8000.0, 9000.0 }, std::pair { 12000.0, 16000.0 }, std::pair { 15000.0, 16000.0 });
    for (const bool crossed : { false, true })
    {
        auto b = moving (1000.0, -6.0, BandDetection::Fixed, 0.0);
        b.freeDetection = true;
        b.detectLowHz = crossed ? region.second : region.first;
        b.detectHighHz = crossed ? region.first : region.second;
        const int n = (int) (0.4 * fs) / 480 * 480;
        auto l = sine (n, std::sqrt (region.first * region.second), fs, 0.1), r = l;
        EqProcessor eq;
        eq.setParameters (setting ({ b }));
        eq.prepare (fs, 480, 2);
        for (int s = 0; s < n; s += 480)
            processStereo (eq, l, r, s, 480);
        INFO (b.detectLowHz << " .. " << b.detectHighHz << " Hz at " << fs);
        CHECK (eq.getBlockTelemetry().bandLevelDb[0] == Approx (-20.0).margin (0.1));
    }
}

TEST_CASE ("A band that acts on a low tone can be changed in any way without a click", "[dynamicbands][detail][clicks]")
{
    const auto spectral = GENERATE (BandSpectral::Off, BandSpectral::Medium);
    const int n = 72000, at = 48000;
    const auto x = sine (n, 100.0, kRate, 0.5);
    auto b = moving (150.0, -12.0, BandDetection::Fixed, -40.0, 0.7);
    b.spectral = spectral;
    struct Case
    {
        const char* what;
        std::function<void (EqParameters&)> change;
    };
    const Case cases[] {
        { "range the other way", [] (EqParameters& p) { p.bands[0].rangeDb = 12.0; } },
        { "a small range", [] (EqParameters& p) { p.bands[0].rangeDb = -1.0; } },
        { "no range", [] (EqParameters& p) { p.bands[0].rangeDb = 0.0; } },
        { "a tenth of the curve", [] (EqParameters& p) { p.scale = 0.1; } },
        { "off", [] (EqParameters& p) { p.bands[0].on = false; } },
        { "a shelf", [] (EqParameters& p) { p.bands[0].shape = BandShape::LowShelf; } },
        { "steeper", [] (EqParameters& p) { p.bands[0].slope = 24; } },
        { "in the middle only", [] (EqParameters& p) { p.bands[0].placement = StereoMode::Mid; } },
        { "from the side-chain", [] (EqParameters& p) { p.bands[0].sidechain = true; } },
        { "automatic", [] (EqParameters& p) { p.bands[0].detection = BandDetection::Auto; } },
        { "a threshold 40 dB higher", [] (EqParameters& p) { p.bands[0].thresholdDb = 0.0; } },
        { "times by hand", [] (EqParameters& p) { p.bands[0].autoTime = false; } },
        { "three octaves up", [] (EqParameters& p) { p.bands[0].frequency = 1500.0; } },
        { "narrow", [] (EqParameters& p) { p.bands[0].q = 6.0; } },
        { "whole or spectral", [spectral] (EqParameters& p) { p.bands[0].spectral = spectral == BandSpectral::Off ? BandSpectral::Medium : BandSpectral::Off; } },
    };
    for (const auto& c : cases)
    {
        std::vector<float> y;
        (void) largestAction (setting ({ b }), x, at, c.change, nullptr, &y);
        const double click = clickDb (y, at - 96, at + 19200);
        INFO (c.what << (spectral == BandSpectral::Off ? "" : ", spectral") << ": " << click << " dBFS above 2 kHz");
        CHECK (click < -73.0); // the sound itself is at -9 dBFS
    }
}

TEST_CASE ("Hearing what one spectral band changes leaves the other one out", "[dynamicbands][detail][listening]")
{
    auto one = moving (500.0, -12.0, BandDetection::Fixed, -60.0, 1.0), two = moving (6000.0, -12.0, BandDetection::Fixed, -60.0, 1.0);
    one.spectral = two.spectral = BandSpectral::Medium;
    std::array<double, 2> high {}, low {};
    for (const bool both : { false, true })
    {
        std::vector<float> l = sine (96000, 500.0, kRate, 0.2);
        const auto top = sine (96000, 6000.0, kRate, 0.2);
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] += top[i];
        auto r = l;
        EqProcessor eq;
        eq.setParameters (both ? setting ({ one, two }) : setting ({ one }));
        eq.setListening ({ Listening::Mode::Change, 0, 1000.0, 1.0 });
        eq.prepare (kRate, 480, 2);
        for (int s = 0; s < 96000; s += 480)
            processStereo (eq, l, r, s, 480);
        const auto level = [&l] (double hz) {
            std::complex<double> sum (0.0, 0.0);
            for (int i = 48000; i < 96000; ++i)
                sum += (double) l[(std::size_t) i] * std::polar (1.0, -kTwoPi * hz * i / kRate);
            return 20.0 * std::log10 (std::max (std::abs (sum) / 24000.0 / 0.2, 1.0e-9));
        };
        low[both ? 1 : 0] = level (500.0);
        high[both ? 1 : 0] = level (6000.0);
    }
    INFO ("500 Hz " << low[0] << " and " << low[1] << " dB, 6 kHz " << high[0] << " and " << high[1] << " dB");
    CHECK (low[0] > -6.0);
    CHECK (low[1] == Approx (low[0]).margin (0.01));
    CHECK (high[1] == Approx (high[0]).margin (0.01)); // its own skirt, 3.6 octaves away
}

TEST_CASE ("Another phase mode, or a longer filter, moves no band that had nothing to do", "[dynamicbands][detail][starts][linear]")
{
    // The detectors read the sound ahead of what plays; when that distance changes, they must not take the step for a sound.
    struct Step
    {
        PhaseMode from, to;
        LinearQuality before, after;
        const char* what;
    };
    const auto step = GENERATE (Step { PhaseMode::Minimum, PhaseMode::Linear, LinearQuality::Low, LinearQuality::Low, "zero latency to linear" },
                                Step { PhaseMode::Linear, PhaseMode::Minimum, LinearQuality::Low, LinearQuality::Low, "linear to zero latency" },
                                Step { PhaseMode::Minimum, PhaseMode::Natural, LinearQuality::Low, LinearQuality::Low, "zero latency to natural" },
                                Step { PhaseMode::Linear, PhaseMode::Linear, LinearQuality::Lowest, LinearQuality::Standard, "a longer filter" },
                                Step { PhaseMode::Linear, PhaseMode::Linear, LinearQuality::Standard, LinearQuality::Lowest, "a shorter filter" });
    const auto spectral = GENERATE (BandSpectral::Off, BandSpectral::Medium);
    for (const double hz : { 3000.0, 9000.0 })
        for (const double phase : { 0.0, 0.4, 0.8 })
        {
            const int n = 96000, at = 48000;
            std::vector<float> l ((std::size_t) n);
            for (int i = 0; i < n; ++i)
                l[(std::size_t) i] = (float) (0.5 * std::sin (kTwoPi * (80.0 * i / kRate + phase)));
            auto r = l;
            auto b = moving (hz, -12.0, BandDetection::Fixed, -50.0);
            b.spectral = spectral;
            auto p = setting ({ b });
            p.phase = step.from;
            p.linearQuality = step.before;
            EqProcessor eq;
            eq.setParameters (p);
            eq.prepare (kRate, kTick, 2);
            double most = 0.0;
            for (int s = 0; s + kTick <= n; s += kTick)
            {
                if (s == at)
                {
                    p.phase = step.to;
                    p.linearQuality = step.after;
                    eq.setParameters (p);
                }
                eq.serviceLinearPhase (p);
                processStereo (eq, l, r, s, kTick);
                if (s > at / 2)
                    most = std::max (most, (double) std::abs (eq.getBlockTelemetry().bandActionDb[0]));
            }
            INFO (step.what << ", band at " << hz << " Hz" << (spectral == BandSpectral::Off ? "" : ", spectral") << ": " << most << " dB");
            CHECK (most < 0.05);
        }
}

TEST_CASE ("A band that moves slowly through its range never clicks: shelves and tilts, everywhere", "[dynamicbands][detail][clicks]")
{
    // The side-chain swells and carries the band from 0 to its whole range over a clean tone. The two settings where the fit of the
    // sections changes its mind on the way, then ordinary ones at random.
    struct Case
    {
        BandShape shape;
        int slope;
        double hz, q, range, fs, tone;
    };
    std::vector<Case> cases { { BandShape::Tilt, 48, 3687.26, 0.772, -16.29, 44100.0, 200.0 }, { BandShape::HighShelf, 24, 6516.85, 0.687, 14.22, 44100.0, 1000.0 } };
    std::mt19937 rng (2);
    const auto any = [&rng] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
    for (const auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::Tilt })
        for (const int slope : { 12, 24 })
            for (int k = 0; k < 12; ++k)
                cases.push_back ({ shape, slope, 1000.0 * std::pow (12.0, any (0.0, 1.0)), 0.5 * std::pow (3.0, any (0.0, 1.0)), (any (0.0, 1.0) < 0.7 ? -1.0 : 1.0) * any (4.0, 12.0), k % 2 == 0 ? 48000.0 : 44100.0, 200.0 });
    for (const auto& c : cases)
    {
        const int n = (int) c.fs / 480 * 480;
        auto l = sine (n, c.tone, c.fs, 0.5), r = l;
        auto key = sine (n, 1000.0, c.fs, 1.0);
        for (int i = 0; i < n; ++i)
            key[(std::size_t) i] *= (float) dbToAmplitude (-70.0 + (i < 0.3 * c.fs ? 0.0 : 60.0 * (i / c.fs - 0.3) / 0.6));
        auto b = moving (c.hz, c.range, BandDetection::Fixed, -50.0, c.q, c.shape);
        b.slope = c.slope;
        b.sidechain = b.freeDetection = true;
        b.detectLowHz = 500.0;
        b.detectHighHz = 2000.0;
        EqProcessor eq;
        eq.setParameters (setting ({ b }));
        eq.prepare (c.fs, 480, 2);
        for (int s = 0; s < n; s += 480)
        {
            const float* sc[2] { key.data() + s, key.data() + s };
            processStereo (eq, l, r, s, 480, sc);
        }
        const double click = clickDb (l, (int) (0.3 * c.fs), n, 10.0 * c.tone, c.fs);
        INFO (bandShapeName (c.shape) << " " << c.slope << " dB/oct, " << c.hz << " Hz, Q " << c.q << ", range " << c.range << ", " << c.fs << ": " << click << " dBFS");
        CHECK (eq.getBlockTelemetry().bandGainDb[0] == Catch::Approx (c.range).margin (0.5));
        CHECK (click < -66.0);
    }
}

TEST_CASE ("A sound that starts, after a long silence or in the middle, is no surge, in every phase", "[dynamicbands][detail][onset][starts]")
{
    const auto phase = GENERATE (PhaseMode::Minimum, PhaseMode::Natural, PhaseMode::Linear);
    struct Case
    {
        BandShape shape;
        double hz, q;
    };
    const auto c = GENERATE (Case { BandShape::Bell, 3000.0, 1.5 }, Case { BandShape::LowShelf, 150.0, 0.7 }, Case { BandShape::Bell, 400.0, 1.0 });
    // Sound from the first sample, a second of it; 25 s of digital silence; sound; 8 s with only the noise of the room, 40 dB below; sound.
    const auto source = pink (48000 * 4, 3), other = pink (48000 * 4, 4), room = pink (48000 * 8, 5, 0.001);
    std::vector<float> l, r;
    std::vector<int> starts;
    const auto add = [&] (int from, int count) {
        starts.push_back ((int) l.size());
        l.insert (l.end(), source.begin() + from, source.begin() + from + count);
        r.insert (r.end(), other.begin() + from, other.begin() + from + count);
    };
    add (0, 96000);
    l.resize (l.size() + 48000 * 25, 0.0f);
    r.resize (l.size(), 0.0f);
    add (96000, 48000);
    l.insert (l.end(), room.begin(), room.end());
    r.insert (r.end(), room.begin(), room.end());
    add (144000, 48000);
    auto p = setting ({ moving (c.hz, -10.0, BandDetection::Auto, 0.0, c.q, c.shape) });
    p.phase = phase;
    p.linearQuality = LinearQuality::Low;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, 96, 2);
    std::array<double, 3> most {};
    for (int s = 0; s + 96 <= (int) l.size(); s += 96)
    {
        eq.serviceLinearPhase (p);
        processStereo (eq, l, r, s, 96);
        for (std::size_t k = 0; k < 3; ++k)
            if (s >= starts[k] && s < starts[k] + 7200) // 150 ms
                most[k] = std::max (most[k], (double) std::abs (eq.getBlockTelemetry().bandGainDb[0]));
    }
    INFO (bandShapeName (c.shape) << " " << c.hz << " Hz, phase " << (int) phase << ": from the first sample " << most[0] << " dB, after 25 s of silence " << most[1] << ", after 8 s of room noise " << most[2]);
    CHECK (most[0] < 0.2);
    CHECK (most[1] < 0.4);
    CHECK (most[2] < 0.7);
}

TEST_CASE ("In linear phase nothing acts on the first sound either: the filter delays it, and the detectors wait for it", "[dynamicbands][detail][starts][linear]")
{
    for (const auto spectral : { BandSpectral::Off, BandSpectral::Medium })
        for (const double hz : { 3000.0, 9000.0 })
            for (const bool switchedOn : { false, true })
                for (const double phase : { 0.1, 0.35, 0.6 })
                {
                    const int n = 60000 / kTick * kTick, at = switchedOn ? 24000 / kTick * kTick : 0;
                    std::vector<float> l ((std::size_t) n);
                    for (int i = 0; i < n; ++i)
                        l[(std::size_t) i] = (float) (0.5 * std::sin (kTwoPi * (80.0 * i / kRate + phase)));
                    auto r = l;
                    auto b = moving (hz, -12.0, BandDetection::Fixed, -50.0);
                    b.spectral = spectral;
                    b.on = ! switchedOn;
                    auto p = setting ({ b });
                    p.phase = PhaseMode::Linear;
                    p.linearQuality = LinearQuality::Low;
                    EqProcessor eq;
                    eq.setParameters (p);
                    eq.prepare (kRate, kTick, 2);
                    double most = 0.0;
                    for (int s = 0; s < n; s += kTick)
                    {
                        if (s == at && switchedOn)
                        {
                            p.bands[0].on = true;
                            eq.setParameters (p);
                        }
                        eq.serviceLinearPhase (p);
                        processStereo (eq, l, r, s, kTick);
                        most = std::max (most, (double) std::abs (eq.getBlockTelemetry().bandActionDb[0]));
                    }
                    INFO (hz << " Hz" << (spectral == BandSpectral::Off ? "" : ", spectral") << (switchedOn ? ", switched on" : ", from the start") << ": " << most << " dB");
                    CHECK (most < 0.05);
                }
}

TEST_CASE ("A spectral band beside a loud low tone does at first no more than it does for good", "[dynamicbands][detail][starts][spectral]")
{
    const double hz = GENERATE (250.0, 600.0, 3000.0), threshold = GENERATE (-50.0, -60.0);
    const bool jumps = GENERATE (false, true);
    const int n = 96000, at = 48000;
    double most = 0.0, good = 0.0; // what it does for good, or did where it was before
    for (const double phase : { 0.0, 0.25, 0.5, 0.75 })
    {
        std::vector<float> l ((std::size_t) n);
        for (int i = 0; i < n; ++i)
            l[(std::size_t) i] = (float) (0.5 * std::sin (kTwoPi * (60.0 * i / kRate + phase)));
        auto r = l;
        auto b = moving (hz, -12.0, BandDetection::Fixed, threshold, 1.0);
        b.spectral = BandSpectral::Medium;
        auto p = setting ({ b });
        if (jumps)
            p.bands[0].frequency = 12000.0;
        else
            p.bands[0].on = false;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (kRate, kTick, 2);
        for (int s = 0; s < n; s += kTick)
        {
            if (s == at)
            {
                p.bands[0] = b;
                eq.setParameters (p);
            }
            processStereo (eq, l, r, s, kTick);
            const double g = std::abs (eq.getBlockTelemetry().bandActionDb[0]);
            if (s >= at)
                most = std::max (most, g);
            if (s >= n - 9600 || (s >= at - 9600 && s < at))
                good = std::max (good, g);
        }
    }
    INFO (hz << " Hz, threshold " << threshold << (jumps ? ", jumped here" : ", switched on") << ": at first " << most << " dB, for good " << good << " dB");
    CHECK (most < good + 0.25);
}

TEST_CASE ("Relative threshold: it does not jump anywhere on the way from the lows to the highs", "[dynamicbands][detail]")
{
    // A very wide band on a sound with heavy lows: its neighbourhoods reach beyond both ends of the spectrum.
    const int n = 48000 * 3;
    auto x = pink (n, 3, 0.05);
    for (int i = 0; i < n; ++i)
        x[(std::size_t) i] += (float) (0.3 * std::sin (kTwoPi * 33.0 * i / kRate));
    EqParameters p;
    std::vector<double> places;
    for (double hz = 300.0; hz < 1700.0; hz *= std::exp2 (1.0 / 12.0))
        places.push_back (hz);
    REQUIRE (places.size() <= (std::size_t) kNumBands);
    for (std::size_t k = 0; k < places.size(); ++k)
        p.bands[k] = moving (places[k], 1.0e-3, BandDetection::Relative, 0.0, 0.5);
    auto l = x, r = x;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, 480, 2);
    std::vector<double> threshold (places.size(), 0.0);
    int count = 0;
    for (int s = 0; s + 480 <= n; s += 480)
    {
        processStereo (eq, l, r, s, 480);
        if (s < 48000)
            continue;
        ++count;
        for (std::size_t k = 0; k < places.size(); ++k)
            threshold[k] += eq.getBlockTelemetry().bandThresholdDb[k];
    }
    for (std::size_t k = 0; k + 1 < places.size(); ++k)
    {
        INFO (places[k] << " Hz: " << threshold[k] / count << " dB, " << places[k + 1] << " Hz: " << threshold[k + 1] / count << " dB");
        CHECK (std::abs (threshold[k + 1] - threshold[k]) / count < 5.0); // steep where a neighbourhood with the loud lows comes in, but no step
    }
}

TEST_CASE ("Hearing the change of one band gives the same bits however the host cuts its blocks, also when the band comes to rest", "[dynamicbands][detail][listening][realtime]")
{
    const int engine = GENERATE (0, 1, 2); // 0.7.0, whole, spectral
    auto b = moving (1000.0, -12.0, BandDetection::Fixed, -40.0, 1.0);
    b.classic = engine == 0;
    b.spectral = engine == 2 ? BandSpectral::Medium : BandSpectral::Off;
    b.autoTime = false;
    b.attackMs = 1.0;
    b.releaseMs = 20.0;
    const int n = 48000;
    auto x = sine (n, 1000.0, kRate, 0.2);
    for (int i = 20000; i < n; ++i)
        x[(std::size_t) i] *= 1.0e-3f; // it comes to rest
    const auto play = [&] (unsigned seed) {
        std::mt19937 rng (seed);
        auto l = x, r = x;
        EqProcessor eq;
        eq.setParameters (setting ({ b }));
        eq.setListening ({ Listening::Mode::Change, 0, 1000.0, 1.0 });
        eq.prepare (kRate, 960, 2);
        for (int s = 0; s < n;)
        {
            const int count = std::min (n - s, seed == 0 ? 960 : 1 + (int) (rng() % 90));
            processStereo (eq, l, r, s, count);
            s += count;
        }
        return l;
    };
    const auto whole = play (0);
    for (const unsigned seed : { 1u, 2u, 3u })
        CHECK (play (seed) == whole);
    CHECK (std::all_of (whole.begin() + 40000, whole.end(), [] (float v) { return v == 0.0f; })); // at rest it changes nothing
}

TEST_CASE ("Automating the strength of the curve keeps dynamic bands in place: the change follows, nothing else does", "[dynamicbands][detail]")
{
    // The level is steady and far above the threshold: the whole range is in use, so what plays is the range of the moment.
    const auto spectral = GENERATE (BandSpectral::Off, BandSpectral::Medium);
    auto b = moving (1000.0, -10.0, BandDetection::Fixed, -60.0, 1.0);
    b.spectral = spectral;
    auto p = setting ({ b });
    const int n = 96000;
    auto l = sine (n, 1000.0, kRate, 0.3), r = l;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, 96, 2);
    double worst = 0.0;
    for (int s = 0; s < n; s += 96)
    {
        p.scale = 1.0 + 0.8 * std::sin (kTwoPi * 0.7 * s / kRate);
        eq.setParameters (p);
        processStereo (eq, l, r, s, 96);
        if (s > 24000)
            worst = std::max (worst, std::abs (eq.getBlockTelemetry().bandActionDb[0] + 10.0 * p.scale));
    }
    INFO ((spectral == BandSpectral::Off ? "whole" : "spectral") << ": at most " << worst << " dB behind");
    CHECK (worst < 1.2); // 20 ms behind a curve that moves by at most 35 dB a second
    CHECK (clickDb (l, 24000, n, 3000.0) < -75.0);
}

TEST_CASE ("An automatic de-esser knows a voice after its first word and holds every S back from then on", "[dynamicbands][detail]")
{
    const auto phase = GENERATE (PhaseMode::Minimum, PhaseMode::Linear);
    for (const std::uint32_t seed : { 3u, 7u, 20u })
    {
        const auto voice = talking (10.0, seed, 0.5);
        const int n = (int) voice.size() / 96 * 96;
        // Where an S is: the highs are louder than the lows.
        auto highs = voice, lows = voice;
        for (const bool high : { true, false })
        {
            auto& x = high ? highs : lows;
            auto y = x;
            EqProcessor eq;
            eq.setParameters (setting ({ band (high ? BandShape::LowCut : BandShape::HighCut, high ? 4500.0 : 2000.0, 0.0, 0.7071, 48) }));
            eq.prepare (kRate, 96, 2);
            for (int s = 0; s < n; s += 96)
                processStereo (eq, x, y, s, 96);
        }
        auto b = moving (7500.0, -6.0, BandDetection::Auto, 0.0, 2.5);
        b.offsetDb = 3.0;
        auto p = setting ({ b });
        p.phase = phase;
        p.linearQuality = LinearQuality::Low;
        auto l = voice, r = voice;
        EqProcessor eq;
        eq.setParameters (p);
        eq.prepare (kRate, 96, 2);
        const int late = eq.getLatencySamples() / 96;
        std::vector<double> action;
        for (int s = 0; s < n; s += 96)
        {
            eq.serviceLinearPhase (p);
            processStereo (eq, l, r, s, 96);
            action.push_back (std::abs (eq.getBlockTelemetry().bandGainDb[0]));
        }
        // Every S of at least 40 ms after the first second: the most it is held back.
        int sounds = 0, held = 0, length = 0;
        double most = 0.0, elsewhere = 0.0;
        int moments = 0;
        for (int k = 500; k + late < (int) action.size(); ++k)
        {
            const double high = rmsDb (highs, k * 96, k * 96 + 96), low = rmsDb (lows, k * 96, k * 96 + 96);
            if (high > low + 3.0 && high > -45.0)
            {
                ++length;
                most = std::max (most, action[(std::size_t) (k + late)]);
                continue;
            }
            if (length >= 20)
            {
                ++sounds;
                held += most > 3.0 ? 1 : 0;
            }
            if (length == 0 && low > -40.0)
            {
                elsewhere += action[(std::size_t) (k + late)];
                ++moments;
            }
            length = 0;
            most = 0.0;
        }
        INFO ("voice " << seed << ", phase " << (int) phase << ": " << held << " of " << sounds << " S held back, " << elsewhere / std::max (1, moments) << " dB elsewhere");
        REQUIRE (sounds > 4);
        CHECK (held >= sounds - 1);
        CHECK (elsewhere / std::max (1, moments) < 1.0);
    }
}

TEST_CASE ("A band whose level jumps all the time, as under the pulses of a voice, is known as soon as any other", "[dynamicbands][detail]")
{
    // The highs of a vowel are its pulses, 120 a second: for a quick detector 20 dB up and down each time. Once a second comes an S.
    const int n = 48000 * 6;
    const auto voice = noise (n, 3, 1.0f), hiss = noise (n, 4, 1.0f);
    std::vector<float> x ((std::size_t) n);
    double low = 0.0, y1 = 0.0, y2 = 0.0, s0 = 0.0;
    const double g = std::tan (kPi * 7500.0 / kRate), k = 0.7;
    const auto isS = [] (int i) { return i % 48000 >= 36000 && i % 48000 < 40000; };
    for (int i = 0; i < n; ++i)
    {
        low += 0.03 * (voice[(std::size_t) i] - low);
        s0 += 0.004 * ((isS (i) ? 0.12 : 0.0) - s0);
        const double in = (i % 400 == 0 ? 0.15 : 0.0) + s0 * hiss[(std::size_t) i];
        const double v1 = (y1 + g * (in - y2)) / (1.0 + g * (g + k)), v2 = y2 + g * v1;
        y1 = 2.0 * v1 - y1;
        y2 = 2.0 * v2 - y2;
        x[(std::size_t) i] = (float) (0.5 * low + v1);
    }
    auto b = moving (7500.0, -6.0, BandDetection::Auto, 0.0, 2.5);
    b.offsetDb = 3.0;
    auto l = x, r = x;
    std::array<double, 6> most {};
    run (setting ({ b }), l, r, [&] (double t, const EqBlockTelemetry& tel) {
        if (const int i = (int) std::lround (t * kRate); isS (i))
            most[(std::size_t) (i / 48000)] = std::max (most[(std::size_t) (i / 48000)], (double) std::abs (tel.bandGainDb[0]));
    });
    for (std::size_t s = 0; s < most.size(); ++s)
    {
        INFO ("S number " << s + 1 << ": " << most[s] << " dB");
        CHECK (most[s] > 4.0);
    }
}
