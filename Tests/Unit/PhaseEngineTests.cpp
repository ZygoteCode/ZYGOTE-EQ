#include <chrono>
#include "DSP/Core/SimdDot.h"
#include "DSP/Core/SvfBlock.h"
#include "DSP/EqProcessor.h"
#include "DSP/PhaseEngine/PartitionedConvolver.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>
#include <vector>

using namespace zygote::eq::dsp;

TEST_CASE ("Partitioned convolution equals direct convolution delayed by one block", "[phase][convolution]")
{
    const int block = GENERATE (64, 256, 512);
    const int irLength = GENERATE (1, 100, 3000);
    std::mt19937 rng ((unsigned) (block * 7 + irLength));
    std::normal_distribution<double> g;
    std::vector<double> ir ((size_t) irLength), x (20000), y (x.size());
    for (auto& v : ir)
        v = g (rng);
    for (auto& v : x)
        v = g (rng);

    PartitionedConvolver conv;
    conv.prepare (block, 4096);
    conv.setImpulseResponse (ir.data(), irLength);
    std::uniform_int_distribution<int> chunk (1, 700);
    for (size_t pos = 0; pos < x.size();)
    {
        const int n = (int) std::min<size_t> ((size_t) chunk (rng), x.size() - pos);
        conv.process (x.data() + pos, y.data() + pos, n);
        pos += (size_t) n;
    }
    const int latency = conv.latency();
    double worst = 0.0, scale = 1.0e-12;
    for (size_t n = (size_t) latency; n < x.size(); ++n)
    {
        double ref = 0.0;
        const size_t m = n - (size_t) latency;
        for (int k = 0; k < irLength && (size_t) k <= m; ++k)
            ref += ir[(size_t) k] * x[m - (size_t) k];
        worst = std::max (worst, std::abs (ref - y[n]));
        scale = std::max (scale, std::abs (ref));
    }
    INFO ("block " << block << " ir " << irLength << " worst " << worst << " scale " << scale);
    CHECK (worst <= 1.0e-10 * scale);
    for (int n = 0; n < latency; ++n)
        CHECK (y[(size_t) n] == 0.0);
}

TEST_CASE ("Partitioned convolution allocates nothing while processing", "[phase][realtime]")
{
    PartitionedConvolver conv;
    conv.prepare (256, 8192);
    std::vector<double> ir (8192, 0.001), x (4096, 0.5), y (4096);
    zygote::eq::test::ScopedAllocationCounter counter;
    conv.setImpulseResponse (ir.data(), (int) ir.size());
    conv.process (x.data(), y.data(), (int) x.size());
    CHECK (counter.allocations() == 0);
}

TEST_CASE ("Partitioned convolution with a direct head equals direct convolution without delay", "[phase][convolution]")
{
    const int block = GENERATE (64, 256);
    const int irLength = GENERATE (10, 256, 300, 3000);
    std::mt19937 rng ((unsigned) (block * 11 + irLength));
    std::normal_distribution<double> g;
    std::vector<double> ir ((size_t) irLength), x (12000), y (x.size());
    for (auto& v : ir)
        v = g (rng);
    for (auto& v : x)
        v = g (rng);
    PartitionedConvolver conv;
    conv.prepare (block, 4096, true);
    REQUIRE (conv.latency() == 0);
    conv.setImpulseResponse (ir.data(), irLength);
    std::uniform_int_distribution<int> chunk (1, 500);
    for (size_t pos = 0; pos < x.size();)
    {
        const int n = (int) std::min<size_t> ((size_t) chunk (rng), x.size() - pos);
        conv.process (x.data() + pos, y.data() + pos, n);
        pos += (size_t) n;
    }
    double worst = 0.0, scale = 1.0e-12;
    for (size_t n = 0; n < x.size(); ++n)
    {
        double ref = 0.0;
        for (int k = 0; k < irLength && (size_t) k <= n; ++k)
            ref += ir[(size_t) k] * x[n - (size_t) k];
        worst = std::max (worst, std::abs (ref - y[n]));
        scale = std::max (scale, std::abs (ref));
    }
    INFO ("block " << block << " ir " << irLength << " worst " << worst << " scale " << scale);
    CHECK (worst <= 1.0e-10 * scale);
}

TEST_CASE ("The SIMD dot products return identical bits on every instruction set", "[phase][simd]")
{
    std::mt19937 rng (99u);
    std::normal_distribution<double> g;
    for (int n : { 8, 64, 256, 1024 })
        for (int trial = 0; trial < 50; ++trial)
        {
            std::vector<double> a ((size_t) n), x ((size_t) n);
            for (auto& v : a)
                v = g (rng) * std::pow (10.0, g (rng));
            for (auto& v : x)
                v = g (rng);
            const double s = zygote::eq::dsp::simd::dotSse2 (a.data(), x.data(), n);
            CHECK (zygote::eq::dsp::simd::dotScalar (a.data(), x.data(), n) == s);
            if (zygote::eq::dsp::simd::hasAvx2())
                CHECK (zygote::eq::dsp::simd::dotAvx2 (a.data(), x.data(), n) == s);
        }
    UNSCOPED_INFO ("AVX2 available: " << zygote::eq::dsp::simd::hasAvx2());
}

TEST_CASE ("The wavefront SVF kernel matches the per-sample cascade bit for bit", "[phase][simd]")
{
    namespace simd = zygote::eq::dsp::simd;
    if (! simd::hasAvx2())
        SKIP ("no AVX2 on this machine");
    std::mt19937 rng (2024u);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    for (int trial = 0; trial < 400; ++trial)
    {
        const int count = (int) (rng() % 40u);           // 0 .. 39 live sections
        const int lanes = 1 + (int) (rng() % 2u);
        const int lane = (int) (rng() % 2u);
        const int n = 1 + (int) (rng() % 32u);
        std::vector<double> coeffs ((size_t) (24 * ((count + 3) / 4) + 24), 0.0);
        std::vector<int> slot ((size_t) count + 1);
        for (int j = 0; j < count; ++j)
        {
            // Stable, plausible sections: small c2 and c3, m0 near 1.
            double* g = coeffs.data() + (j / 4) * 24 + (j % 4);
            g[0] = 0.5 + 0.4 * u (rng);
            g[4] = 0.3 * u (rng);
            g[8] = 0.1 * u (rng);
            g[12] = 1.0 + 0.2 * u (rng);
            g[16] = 0.5 * u (rng);
            g[20] = 0.5 * u (rng);
            slot[(size_t) j] = 2 * j + (int) (rng() % 2u); // sparse slots, as with skipped sections
        }
        std::vector<double> statesA ((size_t) (4 * (2 * count + 2)), 0.0);
        for (auto& s : statesA)
            s = 0.1 * u (rng);
        auto statesB = statesA;
        std::vector<double> x0 ((size_t) n), x1 ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            x0[(size_t) i] = u (rng);
            x1[(size_t) i] = u (rng);
        }
        auto a0 = x0, a1 = x1, b0 = x0, b1 = x1; // in place, as the equalizer runs it
        const simd::SvfCascade ca { coeffs.data(), statesA.data(), slot.data(), count };
        const simd::SvfCascade cb { coeffs.data(), statesB.data(), slot.data(), count };
        double* pa[2] = { a0.data(), a1.data() };
        double* pb[2] = { b0.data(), b1.data() };
        simd::svfBlockScalar (ca, lanes, lane, pa, pa, n);
        simd::svfBlockAvx2 (cb, lanes, lane, pb, pb, n);
        bool same = a0 == b0 && a1 == b1 && statesA == statesB;
        CHECK (same);
        if (! same)
        {
            UNSCOPED_INFO ("count " << count << " lanes " << lanes << " n " << n);
            break;
        }
    }
}

TEST_CASE ("SVF cascade kernels: speed (measurement)", "[.perf]")
{
    namespace simd = zygote::eq::dsp::simd;
    std::mt19937 rng (5u);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    const int count = 31;
    std::vector<double> coeffs ((size_t) (24 * 8), 0.0);
    std::vector<int> slot ((size_t) count);
    for (int j = 0; j < count; ++j)
    {
        double* g = coeffs.data() + (j / 4) * 24 + (j % 4);
        g[0] = 0.9; g[4] = 0.05; g[8] = 0.002; g[12] = 1.0; g[16] = 0.01 * u (rng); g[20] = 0.01 * u (rng);
        slot[(size_t) j] = j;
    }
    for (int lanes = 1; lanes <= 2; ++lanes)
        for (int kernel = 0; kernel < 2; ++kernel)
        {
            std::vector<double> states ((size_t) (4 * count), 0.0);
            const simd::SvfCascade c { coeffs.data(), states.data(), slot.data(), count };
            std::vector<double> x0 (32), x1 (32);
            double* p[2] = { x0.data(), x1.data() };
            const int blocks = 48000 * 10 / 32;
            double best = 1.0e9;
            for (int run = 0; run < 3; ++run)
            {
                const auto t0 = std::chrono::steady_clock::now();
                for (int b = 0; b < blocks; ++b)
                {
                    for (int i = 0; i < 32; ++i)
                    {
                        x0[(size_t) i] = u (rng);
                        x1[(size_t) i] = u (rng);
                    }
                    if (kernel == 0)
                        simd::svfBlockScalar (c, lanes, 0, p, p, 32);
                    else
                        simd::svfBlockAvx2 (c, lanes, 0, p, p, 32);
                }
                best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
            }
            WARN ((kernel == 0 ? "scalar" : "avx2") << ", lanes " << lanes << ": " << 100.0 * best / 10.0 << " % of a core (31 sections, 48 kHz)");
        }
}

TEST_CASE ("Equalizer cost with and without the wavefront kernel (measurement)", "[.perf]")
{
    using namespace zygote::eq::dsp;
    for (int stereoMode = 0; stereoMode < 2; ++stereoMode)
        for (int allowed = 0; allowed < 2; ++allowed)
        {
            simd::setAvx2Allowed (allowed == 1);
            EqParameters p;
            std::mt19937 rng (7u);
            std::uniform_real_distribution<double> g (-9.0, 9.0);
            for (auto& set : p.gains)
                for (auto& v : set)
                    v = g (rng);
            p.stereo = stereoMode == 0 ? StereoMode::Stereo : StereoMode::Mid;
            double best = 1.0e9;
            for (int run = 0; run < 3; ++run)
            {
                EqProcessor eq;
                eq.setParameters (p);
                eq.prepare (48000.0, 256, 2);
                std::vector<float> l (256), r (256);
                float* ptr[2] = { l.data(), r.data() };
                std::uniform_real_distribution<float> u (-0.5f, 0.5f);
                double seconds = 0.0;
                for (int b = 0; b < 48000 * 10 / 256; ++b)
                {
                    for (int i = 0; i < 256; ++i)
                    {
                        l[(size_t) i] = u (rng);
                        r[(size_t) i] = u (rng);
                    }
                    const auto t0 = std::chrono::steady_clock::now();
                    eq.process (ptr, 2, 256);
                    seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                }
                best = std::min (best, seconds);
            }
            WARN ((stereoMode == 0 ? "stereo" : "mid") << (allowed ? ", wavefront AVX2: " : ", per-sample SSE2: ") << 100.0 * best / 10.0 << " % of a core");
        }
    simd::setAvx2Allowed (true);
}
