#include "DSP/Metering/LoudnessMeter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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
