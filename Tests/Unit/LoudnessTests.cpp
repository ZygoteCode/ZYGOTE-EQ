#include "DSP/Core/MathUtils.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "DSP/Metering/TruePeakMeter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
struct Segment
{
    double seconds, dbfs;
};

/** Feeds a stereo 1 kHz sine with the given segments (peak level in dBFS) at 48 kHz and calls
    `each` after every 100 ms (time in seconds). */
template <typename Fn>
void feed (LoudnessMeter& m, const std::vector<Segment>& segments, Fn&& each)
{
    const double fs = 48000.0;
    std::vector<float> l (480), r (480);
    double phase = 0.0;
    long sample = 0;
    for (const auto& s : segments)
    {
        const long count = std::lround (s.seconds * fs);
        const double a = std::pow (10.0, s.dbfs / 20.0);
        for (long done = 0; done < count;)
        {
            const int n = (int) std::min<long> (480, count - done);
            for (int i = 0; i < n; ++i)
            {
                const float v = (float) (a * std::sin (phase));
                phase += kTwoPi * 1000.0 / fs;
                l[(size_t) i] = r[(size_t) i] = v;
            }
            const float* ch[2] = { l.data(), r.data() };
            m.process (ch, 2, n);
            done += n;
            const long before = sample;
            sample += n;
            if (sample / 4800 > before / 4800) // a 100 ms sub-block has just ended
                each ((double) sample / fs);
        }
    }
}
} // namespace

TEST_CASE ("K-weighting from the analog prototype reproduces the BS.1770 48 kHz coefficients", "[loudness]")
{
    const auto k = LoudnessMeter::kWeighting (48000.0);
    CHECK (k[0].b0 == Approx (1.53512485958697).margin (1.0e-12));
    CHECK (k[0].b1 == Approx (-2.69169618940638).margin (1.0e-12));
    CHECK (k[0].b2 == Approx (1.19839281085285).margin (1.0e-12));
    CHECK (k[0].a1 == Approx (-1.69065929318241).margin (1.0e-12));
    CHECK (k[0].a2 == Approx (0.73248077421585).margin (1.0e-12));
    CHECK (k[1].b0 == 1.0);
    CHECK (k[1].b1 == -2.0);
    CHECK (k[1].b2 == 1.0);
    CHECK (k[1].a1 == Approx (-1.99004745483398).margin (1.0e-12));
    CHECK (k[1].a2 == Approx (0.99007225036621).margin (1.0e-12));
}

TEST_CASE ("EBU Tech 3341 cases 1 and 2: steady 1 kHz stereo sines", "[loudness]")
{
    for (double level : { -23.0, -33.0 })
    {
        LoudnessMeter m;
        m.prepare (48000.0, 2);
        feed (m, { { 20.0, level } }, [] (double) {});
        CHECK (m.momentaryLufs() == Approx (level).margin (0.1));
        CHECK (m.shortTermLufs() == Approx (level).margin (0.1));
        CHECK (m.integratedLufs() == Approx (level).margin (0.1));
    }
}

TEST_CASE ("EBU Tech 3341 cases 3, 4 and 5: gating of integrated loudness", "[loudness]")
{
    const std::vector<std::vector<Segment>> cases {
        { { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 } },
        { { 10.0, -72.0 }, { 10.0, -36.0 }, { 60.0, -23.0 }, { 10.0, -36.0 }, { 10.0, -72.0 } },
        { { 20.0, -26.0 }, { 20.1, -20.0 }, { 20.0, -26.0 } },
    };
    for (const auto& c : cases)
    {
        LoudnessMeter m;
        m.prepare (48000.0, 2);
        feed (m, c, [] (double) {});
        CHECK (m.integratedLufs() == Approx (-23.0).margin (0.1));
    }
}

TEST_CASE ("EBU Tech 3341 cases 9 and 12: short-term and momentary windows", "[loudness]")
{
    {
        LoudnessMeter m;
        m.prepare (48000.0, 2);
        std::vector<Segment> s;
        for (int i = 0; i < 5; ++i)
        {
            s.push_back ({ 1.34, -20.0 });
            s.push_back ({ 1.66, -30.0 });
        }
        double worst = 0.0;
        int checks = 0;
        feed (m, s, [&] (double t) {
            if (t > 3.05)
            {
                worst = std::max (worst, std::abs (m.shortTermLufs() + 23.0));
                ++checks;
            }
        });
        CHECK (checks > 100);
        CHECK (worst <= 0.1);
    }
    {
        LoudnessMeter m;
        m.prepare (48000.0, 2);
        std::vector<Segment> s;
        for (int i = 0; i < 25; ++i)
        {
            s.push_back ({ 0.18, -20.0 });
            s.push_back ({ 0.22, -30.0 });
        }
        double worst = 0.0;
        int checks = 0;
        feed (m, s, [&] (double t) {
            if (t > 1.05)
            {
                worst = std::max (worst, std::abs (m.momentaryLufs() + 23.0));
                ++checks;
            }
        });
        CHECK (checks > 80);
        CHECK (worst <= 0.1);
    }
}

TEST_CASE ("True-peak meter: inter-sample peaks within BS.1770 accuracy", "[loudness][truepeak]")
{
    using namespace zygote::eq::dsp;
    const double fs = 48000.0;
    auto measure = [fs] (double f, double phase, double amplitude) {
        TruePeakMeter meter;
        std::vector<float> l ((size_t) fs), r ((size_t) fs);
        float samplePeak = 0.0f;
        for (size_t n = 0; n < l.size(); ++n)
        {
            l[n] = r[n] = (float) (amplitude * std::sin (2.0 * kPi * f * (double) n / fs + phase));
            samplePeak = std::max (samplePeak, std::abs (l[n]));
        }
        const float* ch[2] = { l.data(), r.data() };
        meter.process (ch, 2, (int) l.size());
        return std::pair<double, double> { 20.0 * std::log10 ((double) meter.take()), 20.0 * std::log10 ((double) samplePeak) };
    };
    const auto [tp997, sp997] = measure (997.0, 0.3, 0.5);
    CHECK (tp997 == Approx (-6.0206).margin (0.05));
    // fs/4 with a 45 degree offset: every sample sits 3 dB below the true peak.
    const auto [tpQuarter, spQuarter] = measure (fs / 4.0, kPi / 4.0, 1.0);
    INFO ("fs/4: true peak " << tpQuarter << " dBTP, sample peak " << spQuarter << " dBFS");
    CHECK (spQuarter == Approx (-3.01).margin (0.02));
    CHECK (tpQuarter == Approx (0.0).margin (0.15));
    // Close to Nyquist the 4x interpolation may under-read, by less than 0.8 dB.
    const auto [tp20k, sp20k] = measure (20000.0, 0.7, 1.0);
    INFO ("20 kHz: true peak " << tp20k << " dBTP, sample peak " << sp20k << " dBFS");
    CHECK (tp20k > -0.8);
    CHECK (tp20k < 0.3);
}

TEST_CASE ("Loudness: the SSE2 stereo path reads exactly what the scalar path reads", "[loudness]")
{
    // A third, silent channel sends the meter through the scalar loop with the same sums.
    zygote::eq::dsp::LoudnessMeter stereo, scalar;
    stereo.prepare (48000.0, 2);
    scalar.prepare (48000.0, 3);
    std::vector<float> l (480), r (480), z (480, 0.0f);
    unsigned seed = 7;
    auto noise = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return (float) ((double) (seed >> 8) / 16777216.0 - 0.5);
    };
    for (int block = 0; block < 400; ++block)
    {
        for (int i = 0; i < 480; ++i)
        {
            l[(size_t) i] = 0.3f * noise();
            r[(size_t) i] = 0.2f * noise();
        }
        const float* two[2] = { l.data(), r.data() };
        const float* three[3] = { l.data(), r.data(), z.data() };
        stereo.process (two, 2, 480);
        scalar.process (three, 3, 480);
        REQUIRE (stereo.momentaryLufs() == scalar.momentaryLufs());
    }
    CHECK (stereo.shortTermLufs() == scalar.shortTermLufs());
    CHECK (stereo.integratedLufs() == scalar.integratedLufs());
    CHECK (stereo.integratedLufs() > -40.0);
}
