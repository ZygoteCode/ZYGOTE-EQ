#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>

using namespace zygote::eq::dsp;

namespace
{
std::vector<std::complex<double>> directDft (const std::vector<std::complex<double>>& x, bool inverse)
{
    const int n = (int) x.size();
    std::vector<std::complex<double>> out ((std::size_t) n);
    for (int k = 0; k < n; ++k)
    {
        std::complex<double> acc {};
        for (int t = 0; t < n; ++t)
            acc += x[(std::size_t) t] * std::polar (1.0, (inverse ? 1.0 : -1.0) * kTwoPi * k * t / n);
        out[(std::size_t) k] = inverse ? acc / (double) n : acc;
    }
    return out;
}
} // namespace

TEST_CASE ("Complex FFT matches the direct DFT", "[fft]")
{
    const int order = GENERATE (1, 2, 3, 5, 8, 10);
    const int n = 1 << order;
    std::mt19937 rng (order);
    std::normal_distribution<double> g;
    std::vector<std::complex<double>> x ((std::size_t) n);
    for (auto& v : x)
        v = { g (rng), g (rng) };

    Fft fft (order);
    auto y = x;
    fft.forward (y.data());
    const auto ref = directDft (x, false);
    double maxErr = 0.0, maxRef = 0.0;
    for (int k = 0; k < n; ++k)
    {
        maxErr = std::max (maxErr, std::abs (y[(std::size_t) k] - ref[(std::size_t) k]));
        maxRef = std::max (maxRef, std::abs (ref[(std::size_t) k]));
    }
    CHECK (maxErr <= 1.0e-12 * std::max (1.0, maxRef) * order);

    fft.inverse (y.data());
    double roundTrip = 0.0;
    for (int k = 0; k < n; ++k)
        roundTrip = std::max (roundTrip, std::abs (y[(std::size_t) k] - x[(std::size_t) k]));
    CHECK (roundTrip < 1.0e-12);
}

TEST_CASE ("Real FFT matches the direct DFT and inverts exactly", "[fft]")
{
    const int order = GENERATE (2, 4, 7, 11);
    const int n = 1 << order;
    std::mt19937 rng (100 + order);
    std::normal_distribution<double> g;
    std::vector<double> x ((std::size_t) n);
    std::vector<std::complex<double>> xc ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        x[(std::size_t) i] = g (rng);
        xc[(std::size_t) i] = x[(std::size_t) i];
    }

    RealFft fft (order);
    std::vector<std::complex<double>> bins ((std::size_t) fft.numBins());
    fft.forward (x.data(), bins.data());
    const auto ref = directDft (xc, false);
    double maxErr = 0.0;
    for (int k = 0; k <= n / 2; ++k)
        maxErr = std::max (maxErr, std::abs (bins[(std::size_t) k] - ref[(std::size_t) k]));
    CHECK (maxErr < 1.0e-10 * n);

    std::vector<double> back ((std::size_t) n);
    fft.inverse (bins.data(), back.data());
    double roundTrip = 0.0;
    for (int i = 0; i < n; ++i)
        roundTrip = std::max (roundTrip, std::abs (back[(std::size_t) i] - x[(std::size_t) i]));
    CHECK (roundTrip < 1.0e-12);
}

TEST_CASE ("FFT transforms do not allocate", "[fft][realtime]")
{
    RealFft fft (12);
    std::vector<double> x (4096, 0.25), y (4096);
    std::vector<std::complex<double>> bins (2049);
    zygote::eq::test::ScopedAllocationCounter counter;
    fft.forward (x.data(), bins.data());
    fft.inverse (bins.data(), y.data());
    CHECK (counter.allocations() == 0);
}
