#include "DSP/Analysis/LiveSpectrum.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
std::vector<float> axis()
{
    std::vector<float> hz;
    for (int i = 0; i < 600; ++i)
        hz.push_back ((float) (20.0 * std::pow (1000.0, i / 599.0)));
    return hz;
}
/** Feeds a signal in 5 ms pieces as a 200 Hz screen would. */
void play (LiveSpectrum& s, const std::vector<float>& x, double fs)
{
    const int step = (int) (0.005 * fs);
    for (int at = 0; at + step <= (int) x.size(); at += step)
    {
        s.push (x.data() + at, step);
        s.update (0.005, 0.0);
    }
}
} // namespace

TEST_CASE ("Live spectrum: a sine reads its level at every frequency and rate", "[spectrum]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double f : { 60.0, 200.0, 290.0, 1000.0, 1300.0, 5000.0, 15000.0 })
        {
            LiveSpectrum s;
            s.configure (fs, {});
            s.setFrequencies (axis());
            play (s, sine ((int) (0.8 * fs), f, fs, 0.5), fs);
            float best = -200.0f, at = 0.0f;
            const auto hz = axis();
            for (std::size_t i = 0; i < hz.size(); ++i)
                if (s.levels()[i] > best)
                {
                    best = s.levels()[i];
                    at = hz[i];
                }
            INFO ("fs " << fs << " f " << f << " reads " << best << " dB at " << at);
            CHECK (best == Approx (-6.02).margin (0.5));
            CHECK (std::abs (std::log2 (at / f)) < (f < 100.0 ? 0.2 : 0.06));
        }
}

TEST_CASE ("Live spectrum: white noise rises 3 dB per octave without steps between the windows", "[spectrum]")
{
    const double fs = 48000.0;
    LiveSpectrum s;
    LiveSpectrum::Settings set;
    set.smoothingOctaves = 1.0 / 3.0;
    s.configure (fs, set);
    s.setFrequencies (axis());
    // Mean over time of the shown level.
    const auto x = noise ((int) (8.0 * fs), 3, 0.5f);
    std::vector<double> mean (600, 0.0);
    int count = 0;
    for (int at = 0; at + 240 <= (int) x.size(); at += 240)
    {
        s.push (x.data() + at, 240);
        s.update (0.005, 0.0);
        if (at > 48000)
        {
            for (std::size_t i = 0; i < 600; ++i)
                mean[i] += s.levels()[i];
            ++count;
        }
    }
    const auto hz = axis();
    double reference = 0.0;
    for (std::size_t i = 0; i < 600; ++i)
    {
        mean[i] = mean[i] / count - 10.0 * std::log10 (hz[i] / 1000.0);
        if (std::abs (hz[i] - 3000.0f) < 20.0f)
            reference = mean[i];
    }
    for (std::size_t i = 0; i < 600; ++i)
        if (hz[i] > 150.0f && hz[i] < 18000.0f)
        {
            INFO (hz[i] << " Hz: " << mean[i] - reference);
            REQUIRE (std::abs (mean[i] - reference) < 1.6);
        }
}

TEST_CASE ("Live spectrum: rises at once, falls at the set speed, rests on silence", "[spectrum]")
{
    const double fs = 48000.0;
    LiveSpectrum s;
    LiveSpectrum::Settings set;
    set.fallDbPerSecond = 40.0;
    s.configure (fs, set);
    s.setFrequencies ({ 5000.0f });
    play (s, sine (4800, 5000.0, fs, 1.0), fs);
    CHECK (s.levels()[0] > -1.0f);
    CHECK (s.isAlive());
    play (s, std::vector<float> (24000, 0.0f), fs); // half a second of silence
    CHECK (s.levels()[0] == Approx (-20.0).margin (2.5));
    CHECK (s.peaks()[0] > -1.0f); // the peak line waits a second
    play (s, std::vector<float> (48000 * 8, 0.0f), fs);
    CHECK_FALSE (s.isAlive());
}
