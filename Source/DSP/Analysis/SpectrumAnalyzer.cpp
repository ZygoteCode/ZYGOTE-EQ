#include "DSP/Analysis/SpectrumAnalyzer.h"

#include "DSP/Core/MathUtils.h"

namespace zygote::eq::dsp
{
void SpectrumAnalyzer::configure (double sampleRate, int fftOrder, int overlap, double averagingSeconds, double peakFallDbPerSecond)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int order = std::clamp (fftOrder, 10, 15);
    n = 1 << order;
    hop = n / std::clamp (overlap, 1, 8);
    fft = std::make_unique<RealFft> (order);
    window.resize ((std::size_t) n);
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * i / n); // periodic Hann
        sum += window[(std::size_t) i];
    }
    normalisation = 2.0 / sum;
    const double hopSeconds = hop / fs;
    alpha = averagingSeconds > 0.0 ? std::exp (-hopSeconds / averagingSeconds) : 0.0;
    peakFallPerFrame = std::pow (10.0, -std::max (0.0, peakFallDbPerSecond) * hopSeconds / 10.0);
    ring.assign ((std::size_t) n, 0.0);
    frame.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) (n / 2 + 1), {});
    average.assign ((std::size_t) (n / 2 + 1), 0.0);
    peak.assign ((std::size_t) (n / 2 + 1), 0.0);
    prefixAverage.assign ((std::size_t) (n / 2 + 2), 0.0);
    prefixPeak.assign ((std::size_t) (n / 2 + 2), 0.0);
    reset();
}

void SpectrumAnalyzer::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0);
    std::fill (average.begin(), average.end(), 0.0);
    std::fill (peak.begin(), peak.end(), 0.0);
    std::fill (prefixAverage.begin(), prefixAverage.end(), 0.0);
    std::fill (prefixPeak.begin(), prefixPeak.end(), 0.0);
    writePos = 0;
    sinceFrame = 0;
    primed = false;
}

int SpectrumAnalyzer::push (const float* samples, int count)
{
    if (! fft)
        return 0;
    int frames = 0;
    for (int i = 0; i < count; ++i)
    {
        ring[(std::size_t) writePos] = sanitise ((double) samples[i]);
        writePos = (writePos + 1) % n;
        if (++sinceFrame >= hop)
        {
            sinceFrame = 0;
            analyseFrame();
            ++frames;
        }
    }
    return frames;
}

void SpectrumAnalyzer::analyseFrame()
{
    for (int i = 0; i < n; ++i)
        frame[(std::size_t) i] = ring[(std::size_t) ((writePos + i) % n)] * window[(std::size_t) i];
    fft->forward (frame.data(), bins.data());
    const int m = n / 2 + 1;
    for (int k = 0; k < m; ++k)
    {
        const double a = std::abs (bins[(std::size_t) k]) * normalisation;
        const double p = a * a;
        auto& avg = average[(std::size_t) k];
        avg = primed ? p + alpha * (avg - p) : p;
        peak[(std::size_t) k] = std::max (p, peak[(std::size_t) k] * peakFallPerFrame);
        prefixAverage[(std::size_t) k + 1] = prefixAverage[(std::size_t) k] + avg;
        prefixPeak[(std::size_t) k + 1] = prefixPeak[(std::size_t) k] + peak[(std::size_t) k];
    }
    primed = true;
}

double SpectrumAnalyzer::smoothedDb (double f, double octaveFraction, bool usePeak) const noexcept
{
    if (average.empty())
        return kFloorDb;
    const auto& prefix = usePeak ? prefixPeak : prefixAverage;
    const auto& data = usePeak ? peak : average;
    const int last = numBins() - 1;
    const double bin = f / binHz();
    const double half = std::exp2 (0.5 * std::max (0.0, octaveFraction));
    const int k1 = std::clamp ((int) std::ceil (bin / half), 1, last);
    const int k2 = std::clamp ((int) std::floor (bin * half), 1, last);
    double power;
    if (k2 >= k1)
        power = (prefix[(std::size_t) k2 + 1] - prefix[(std::size_t) k1]) / (double) (k2 - k1 + 1);
    else
    {
        // Band narrower than one bin: linear interpolation of the power between neighbours.
        const int k = std::clamp ((int) std::floor (bin), 1, last - 1);
        const double t = std::clamp (bin - k, 0.0, 1.0);
        power = data[(std::size_t) k] + t * (data[(std::size_t) k + 1] - data[(std::size_t) k]);
    }
    return powerToDb (power);
}

double SpectrumAnalyzer::bandDb (double f, double octaves) const noexcept
{
    if (average.empty())
        return kFloorDb;
    constexpr double kHannNoiseBandwidth = 1.5, kReference = 1.0 / 12.0;
    const double bin = f / binHz(), half = std::exp2 (0.5 * octaves);
    auto below = [this] (double x) { // power of everything below bin position x; bin b covers b - 0.5 .. b + 0.5
        x = std::clamp (x + 0.5, 0.0, (double) numBins());
        const auto i = std::min ((std::size_t) x, average.size() - 1);
        return prefixAverage[i] + (x - (double) i) * (prefixAverage[i + 1] - prefixAverage[i]);
    };
    const double lo = std::max (0.5, std::min (bin / half, bin - 1.5)), hi = std::min (0.5 * n, std::max (bin * half, bin + 1.5));
    return powerToDb (std::max (0.0, below (hi) - below (lo)) / kHannNoiseBandwidth * std::min (1.0, kReference / octaves));
}

} // namespace zygote::eq::dsp
