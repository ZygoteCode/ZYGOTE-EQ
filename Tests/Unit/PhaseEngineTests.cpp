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
