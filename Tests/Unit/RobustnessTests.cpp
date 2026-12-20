#include "DSP/EqProcessor.h"
#include "Support/TargetSets.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;

TEST_CASE ("Below the supported rates, unrealisable top bands are left flat and the rest still solves", "[zpba][robustness]")
{
    // 32 kHz is outside the supported 44.1-192 kHz range; the processor must stay sane anyway.
    GraphicSolver solver;
    const auto battery = zygote::eq::test::targetBattery (31, 12.0, 5u, 2);
    for (const auto& t : battery)
    {
        const auto set = solver.solve (LayoutId::Third31, BandMode::Precision, t.gains.data(), 1.0, 32000.0);
        for (int b = 0; b < set.numBands; ++b)
        {
            REQUIRE (std::isfinite (set.gainDb[(std::size_t) b]));
            if (set.centreHz[(std::size_t) b] >= 0.46 * 32000.0)
                CHECK (set.gainDb[(std::size_t) b] == 0.0);
        }
        CHECK (set.maxCentreErrorDb < 0.05);
    }
}

TEST_CASE ("Non-finite parameters and input samples are neutralised", "[processor][robustness]")
{
    EqProcessor eq;
    EqParameters p;
    p.gains[2][10] = std::numeric_limits<double>::quiet_NaN();
    p.gains[2][11] = std::numeric_limits<double>::infinity();
    p.scale = std::numeric_limits<double>::quiet_NaN();
    p.hpFreq = -5.0;
    p.hpOn = true;
    eq.setParameters (p);
    eq.prepare (48000.0, 256, 2);
    std::vector<float> l (4096, 0.1f), r (4096, -0.1f);
    l[100] = std::numeric_limits<float>::quiet_NaN();
    r[200] = std::numeric_limits<float>::infinity();
    float* ch[2] = { l.data(), r.data() };
    for (int s = 0; s < 4096; s += 256)
    {
        float* block[2] = { l.data() + s, r.data() + s };
        eq.process (block, 2, 256);
    }
    (void) ch;
    for (int i = 0; i < 4096; ++i)
    {
        REQUIRE (std::isfinite (l[(std::size_t) i]));
        REQUIRE (std::isfinite (r[(std::size_t) i]));
    }
}
