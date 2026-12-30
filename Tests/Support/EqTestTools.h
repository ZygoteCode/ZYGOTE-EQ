#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/EqProcessor.h"

#include <cmath>
#include <initializer_list>
#include <random>
#include <vector>

namespace zygote::eq::test
{
using namespace dsp;

/** Every shape, for loops. */
inline constexpr BandShape kAllShapes[] { BandShape::Bell,  BandShape::LowShelf, BandShape::HighShelf, BandShape::LowCut,   BandShape::HighCut,
                                          BandShape::Notch, BandShape::BandPass, BandShape::Tilt,      BandShape::FlatTilt, BandShape::AllPass };

inline BandSettings band (BandShape shape, double hz, double gainDb = 0.0, double q = 1.0, int slope = 12, StereoMode placement = StereoMode::Stereo)
{
    BandSettings b;
    b.used = b.on = true;
    b.shape = shape;
    b.frequency = hz;
    b.gainDb = gainDb;
    b.q = q;
    b.slope = slope;
    b.placement = placement;
    return b;
}

inline EqParameters setting (std::initializer_list<BandSettings> bands)
{
    EqParameters p;
    std::size_t i = 0;
    for (const auto& b : bands)
        p.bands[i++] = b;
    return p;
}

/** A vocal-style curve with every kind of band. */
inline EqParameters vocalSetting()
{
    return setting ({ band (BandShape::LowCut, 80.0, 0.0, 0.7071, 24), band (BandShape::Bell, 250.0, -3.5, 1.4), band (BandShape::Bell, 900.0, -2.0, 4.0),
                      band (BandShape::Bell, 3200.0, 4.0, 1.0), band (BandShape::HighShelf, 9000.0, 5.0, 0.7071) });
}

/** A random setting: any shape, slope, placement and value. */
inline EqParameters randomSetting (std::mt19937& rng, int count, bool placements)
{
    auto u = [&] (double lo, double hi) { return std::uniform_real_distribution<double> (lo, hi) (rng); };
    EqParameters p;
    for (int i = 0; i < count; ++i)
    {
        auto& b = p.bands[(std::size_t) i];
        b.used = b.on = true;
        b.shape = static_cast<BandShape> (std::uniform_int_distribution<int> (0, kNumBandShapes - 1) (rng));
        b.frequency = 20.0 * std::pow (1000.0, u (0.0, 1.0));
        b.gainDb = u (-18.0, 18.0);
        b.q = 0.3 * std::pow (40.0, u (0.0, 1.0));
        b.slope = 6 * std::uniform_int_distribution<int> (1, 16) (rng);
        b.placement = placements ? static_cast<StereoMode> (std::uniform_int_distribution<int> (0, kNumStereoModes - 1) (rng)) : StereoMode::Stereo;
    }
    return p;
}

inline std::vector<float> noise (int n, unsigned seed, float amplitude = 0.25f)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<float> u (-amplitude, amplitude);
    std::vector<float> v ((std::size_t) n);
    for (auto& x : v)
        x = u (rng);
    return v;
}

inline std::vector<float> sine (int n, double hz, double fs, double amplitude)
{
    std::vector<float> v ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        v[(std::size_t) i] = (float) (amplitude * std::sin (kTwoPi * hz * i / fs));
    return v;
}

/** Something like a person talking: a gliding voice through formants that change with every syllable, breaths, pauses, and an S
    now and then. */
inline std::vector<float> talking (double seconds, std::uint32_t seed = 1, double sLevel = 0.2)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    std::normal_distribution<double> g;
    constexpr double kRate = 48000.0;
    const int n = (int) (seconds * kRate);
    std::vector<float> x ((std::size_t) n, 0.0f);
    double phase = 0.0, f0 = 120.0, target = 120.0, envelope = 0.0, want = 0.0, low1 = 0.0, low2 = 0.0;
    double formant[3] { 500.0, 1500.0, 2600.0 }, goal[3] { 500.0, 1500.0, 2600.0 }, s1[3] {}, s2[3] {};
    double hiss1 = 0.0, hiss2 = 0.0;
    int left = 0;
    bool hissing = false;
    for (int i = 0; i < n; ++i)
    {
        if (--left <= 0)
        {
            const double what = u (rng);
            hissing = what > 0.86;
            want = what < 0.16 ? 0.0 : (hissing ? 0.0 : 0.45 + 0.55 * u (rng));
            left = (int) (kRate * (what < 0.16 ? 0.22 + 0.25 * u (rng) : (hissing ? 0.09 : 0.11 + 0.12 * u (rng))));
            target = 95.0 + 75.0 * u (rng);
            goal[0] = 300.0 + 500.0 * u (rng);
            goal[1] = 900.0 + 1300.0 * u (rng);
            goal[2] = 2300.0 + 900.0 * u (rng);
        }
        f0 += 0.0004 * (target - f0);
        envelope += 0.0012 * (want - envelope);
        phase += f0 / kRate;
        double source = 0.02 * g (rng);
        if (phase >= 1.0)
        {
            phase -= 1.0;
            source += 6.0;
        }
        low1 += 0.16 * (source - low1);
        low2 += 0.22 * (low1 - low2);
        double y = 0.25 * low2;
        for (int k = 0; k < 3; ++k)
        {
            formant[k] += 0.0006 * (goal[k] - formant[k]);
            const double r = std::exp (-kPi * (60.0 + 50.0 * k) / kRate), c = 2.0 * r * std::cos (kTwoPi * formant[k] / kRate);
            const double v = (1.0 - r) * low2 * 14.0 + c * s1[k] - r * r * s2[k];
            s2[k] = s1[k];
            s1[k] = v;
            y += v * (k == 0 ? 1.0 : (k == 1 ? 0.45 : 0.25));
        }
        const double w = g (rng);
        hiss1 += 0.55 * (w - hiss1);
        hiss2 += 0.55 * (hiss1 - hiss2);
        x[(std::size_t) i] = (float) (0.10 * envelope * y + (hissing ? sLevel * (w - hiss2) : 0.0) + 2.0e-5 * w);
    }
    return x;
}

inline void processStereo (EqProcessor& eq, std::vector<float>& l, std::vector<float>& r, int start, int count, const float* const* sidechain = nullptr)
{
    float* ch[2] = { l.data() + start, r.data() + start };
    eq.process (ch, 2, count, sidechain, sidechain != nullptr ? 2 : 0);
}

inline void processAll (EqProcessor& eq, std::vector<float>& l, std::vector<float>& r, int block)
{
    for (int s = 0; s < (int) l.size(); s += block)
        processStereo (eq, l, r, s, std::min (block, (int) l.size() - s));
}

inline double rmsDb (const std::vector<float>& v, int from, int to)
{
    double e = 0.0;
    for (int i = from; i < to; ++i)
        e += (double) v[(std::size_t) i] * v[(std::size_t) i];
    return 10.0 * std::log10 (std::max (e / std::max (1, to - from), 1.0e-30));
}

/** Largest step between neighbouring samples of the second difference: a click detector. */
inline double largestJump (const std::vector<float>& v, int from, int to)
{
    double worst = 0.0;
    for (int i = std::max (from, 2); i < to; ++i)
        worst = std::max (worst, std::abs ((double) v[(std::size_t) i] - 2.0 * v[(std::size_t) i - 1] + v[(std::size_t) i - 2]));
    return worst;
}

/** Response of a filter from its impulse response, dB at f. */
inline double responseDb (const std::vector<double>& ir, double f, double fs)
{
    std::complex<double> acc (0.0, 0.0);
    for (std::size_t i = 0; i < ir.size(); ++i)
        acc += ir[i] * std::polar (1.0, -kTwoPi * f * (double) i / fs);
    return 20.0 * std::log10 (std::max (std::abs (acc), 1.0e-12));
}

/** The impulse response left -> left (or any pair) of a processor in its current state. */
inline std::vector<double> impulseResponse (EqProcessor& eq, int length, int from = 0, int to = 0, float amplitude = 0.5f)
{
    std::vector<float> l ((std::size_t) length, 0.0f), r ((std::size_t) length, 0.0f);
    (from == 0 ? l : r)[0] = amplitude;
    processAll (eq, l, r, 256);
    const auto& out = to == 0 ? l : r;
    std::vector<double> ir ((std::size_t) length);
    for (int i = 0; i < length; ++i)
        ir[(std::size_t) i] = out[(std::size_t) i] / amplitude;
    return ir;
}

} // namespace zygote::eq::test
