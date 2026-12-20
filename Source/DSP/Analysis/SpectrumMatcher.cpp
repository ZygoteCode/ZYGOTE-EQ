#include "DSP/Analysis/SpectrumMatcher.h"

#include "DSP/Core/MathUtils.h"
#include "DSP/EqParameters.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
double SpectrumMatcher::bandCentreHz (int band) noexcept
{
    return kLowestHz * std::pow (2.0, (double) band / kBandsPerOctave);
}

void SpectrumMatcher::Accumulator::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    // About 0.17 s per frame: 8192 at 44.1/48 kHz, 16384 at 88.2/96 kHz, 32768 at 176.4/192 kHz.
    int order = 13;
    while (fs / (double) (1 << order) > 7.0 && order < 16)
        ++order;
    n = 1 << order;
    hop = n / 2;
    fft = std::make_unique<RealFft> (order);
    window.assign ((std::size_t) n, 0.0);
    double sumW2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / n);
        window[(std::size_t) i] = w;
        sumW2 += w * w;
    }
    // One-sided bin power that sums to the frame's mean square: 2 |X_k|^2 / (N sum w^2).
    normalisation = 2.0 / ((double) n * sumW2);
    frame.assign ((std::size_t) n, 0.0);
    ring.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) n / 2 + 1, {});
    const double df = fs / n;
    for (int b = 0; b < kBands; ++b)
    {
        const double lo = bandCentreHz (b) * std::pow (2.0, -0.5 / kBandsPerOctave);
        const double hi = bandCentreHz (b) * std::pow (2.0, 0.5 / kBandsPerOctave);
        auto& wts = binWeight[(std::size_t) b];
        wts.clear();
        binLo[(std::size_t) b] = 1;
        binHi[(std::size_t) b] = 0;
        if (lo >= 0.5 * fs)
            continue; // above Nyquist: no data
        const int k0 = std::max (1, (int) std::floor (lo / df + 0.5));
        const int k1 = std::min (n / 2 - 1, (int) std::floor (std::min (hi, 0.5 * fs) / df + 0.5));
        binLo[(std::size_t) b] = k0;
        binHi[(std::size_t) b] = k1;
        for (int k = k0; k <= k1; ++k)
        {
            const double overlap = std::min (hi, (k + 0.5) * df) - std::max (lo, (k - 0.5) * df);
            wts.push_back (std::max (0.0, overlap / df));
        }
    }
    gatePower = std::pow (10.0, kGateDb / 10.0);
    reset();
}

void SpectrumMatcher::Accumulator::reset() noexcept
{
    sum.fill (0.0);
    frames = 0;
    analysedSeconds = 0.0;
    std::fill (ring.begin(), ring.end(), 0.0);
    writePos = 0;
    sinceFrame = 0;
    filled = 0;
}

void SpectrumMatcher::Accumulator::push (const float* mono, int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        ring[(std::size_t) writePos] = sanitise ((double) mono[i]);
        writePos = (writePos + 1) % n;
        filled = std::min (n, filled + 1);
        if (++sinceFrame >= hop && filled == n)
        {
            sinceFrame = 0;
            analyseFrame();
        }
    }
}

void SpectrumMatcher::Accumulator::analyseFrame() noexcept
{
    double meanSquare = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double x = ring[(std::size_t) ((writePos + i) % n)];
        meanSquare += x * x;
        frame[(std::size_t) i] = x * window[(std::size_t) i];
    }
    meanSquare /= n;
    if (meanSquare < gatePower)
        return; // silence (or near): not part of the long-term spectrum
    fft->forward (frame.data(), bins.data());
    for (int b = 0; b < kBands; ++b)
    {
        const auto& wts = binWeight[(std::size_t) b];
        double p = 0.0;
        for (int k = binLo[(std::size_t) b], j = 0; k <= binHi[(std::size_t) b]; ++k, ++j)
            p += wts[(std::size_t) j] * std::norm (bins[(std::size_t) k]);
        sum[(std::size_t) b] += p * normalisation;
    }
    ++frames;
    analysedSeconds += (double) hop / fs;
}

SpectrumMatcher::Spectrum SpectrumMatcher::Accumulator::powers() const noexcept
{
    Spectrum p {};
    if (frames > 0)
        for (int b = 0; b < kBands; ++b)
            p[(std::size_t) b] = sum[(std::size_t) b] / (double) frames;
    return p;
}

void SpectrumMatcher::Accumulator::setPowers (const Spectrum& p, double secondsAnalysed) noexcept
{
    reset();
    // Weighted as the frames it stands for, so a capture that continues averages correctly.
    frames = std::max (1L, std::lround (std::max (0.0, secondsAnalysed) * fs / hop));
    for (int b = 0; b < kBands; ++b)
        sum[(std::size_t) b] = std::max (0.0, sanitise (p[(std::size_t) b])) * (double) frames;
    analysedSeconds = secondsAnalysed;
}

namespace
{
    /** Power smoothing over +-half octaves (rectangular on the log axis), bands without data skipped. */
    SpectrumMatcher::Spectrum smoothPower (const SpectrumMatcher::Spectrum& p, double octaves) noexcept
    {
        SpectrumMatcher::Spectrum out {};
        const int half = std::max (0, (int) std::lround (0.5 * octaves * SpectrumMatcher::kBandsPerOctave));
        for (int b = 0; b < SpectrumMatcher::kBands; ++b)
        {
            if (! (p[(std::size_t) b] > 0.0))
                continue;
            double s = 0.0;
            int count = 0;
            for (int k = std::max (0, b - half); k <= std::min (SpectrumMatcher::kBands - 1, b + half); ++k)
                if (p[(std::size_t) k] > 0.0)
                {
                    s += p[(std::size_t) k];
                    ++count;
                }
            out[(std::size_t) b] = s / count;
        }
        return out;
    }
} // namespace

SpectrumMatcher::Spectrum SpectrumMatcher::matchCurve (const Spectrum& reference, const Spectrum& source, const Settings& s) noexcept
{
    Spectrum d {};
    const auto r = smoothPower (reference, std::clamp (s.smoothingOctaves, 0.0, 3.0));
    const auto q = smoothPower (source, std::clamp (s.smoothingOctaves, 0.0, 3.0));
    const double lowHz = std::max (kLowestHz, std::min (s.lowHz, s.highHz));
    const double highHz = std::max (lowHz, s.highHz);
    std::array<bool, kBands> valid {};
    double mean = 0.0;
    int count = 0;
    for (int b = 0; b < kBands; ++b)
    {
        valid[(std::size_t) b] = r[(std::size_t) b] > 1.0e-20 && q[(std::size_t) b] > 1.0e-20;
        if (! valid[(std::size_t) b])
            continue;
        d[(std::size_t) b] = 10.0 * std::log10 (r[(std::size_t) b] / q[(std::size_t) b]);
        const double f = bandCentreHz (b);
        if (f >= lowHz && f <= highHz)
        {
            mean += d[(std::size_t) b];
            ++count;
        }
    }
    if (count > 0)
        mean /= count;
    const double range = std::clamp (s.rangeDb, 0.0, 24.0);
    const double amount = std::clamp (s.amount, 0.0, 1.0);
    const double fadeOctaves = 1.0 / 3.0;
    for (int b = 0; b < kBands; ++b)
    {
        if (! valid[(std::size_t) b] || count == 0)
        {
            d[(std::size_t) b] = 0.0;
            continue;
        }
        const double f = bandCentreHz (b);
        double fade = 1.0;
        const double below = std::log2 (lowHz / f), above = std::log2 (f / highHz);
        if (below > 0.0)
            fade = below >= fadeOctaves ? 0.0 : 0.5 + 0.5 * std::cos (kPi * below / fadeOctaves);
        else if (above > 0.0)
            fade = above >= fadeOctaves ? 0.0 : 0.5 + 0.5 * std::cos (kPi * above / fadeOctaves);
        d[(std::size_t) b] = amount * fade * std::clamp (d[(std::size_t) b] - mean, -range, range);
    }
    return d;
}

double SpectrumMatcher::curveAt (const Spectrum& curve, double f) noexcept
{
    const double x = std::log2 (std::max (f, 1.0e-3) / kLowestHz) * kBandsPerOctave;
    if (x <= 0.0)
        return curve[0];
    if (x >= kBands - 1)
        return curve[(std::size_t) kBands - 1];
    const int i = (int) x;
    const double t = x - i;
    return curve[(std::size_t) i] + t * (curve[(std::size_t) i + 1] - curve[(std::size_t) i]);
}

void SpectrumMatcher::slidersFor (const Spectrum& reference, const Spectrum& source, Settings s, LayoutId layout, double* sliders) noexcept
{
    const auto& l = bandLayout (layout);
    s.smoothingOctaves = std::max (s.smoothingOctaves, l.octavesPerBand);
    const auto curve = matchCurve (reference, source, s);
    for (int b = 0; b < l.numBands; ++b)
        sliders[b] = std::clamp (curveAt (curve, l.centreHz[(std::size_t) b]), -kMaxSliderDb, kMaxSliderDb);
}

} // namespace zygote::eq::dsp
