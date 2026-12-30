#include "DSP/Analysis/LiveSpectrum.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kHannNoiseBandwidth = 1.5; // bins
    constexpr double kAttackSeconds = 0.012, kPeakHoldSeconds = 1.0, kPeakFall = 14.0;
    constexpr double kReferenceOctaves = 1.0 / 12.0;
} // namespace

void LiveSpectrum::configure (double sampleRate, const Settings& s)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    settings = s;
    int order = std::clamp (s.order, 11, 15);
    for (double r = fs; r > 50000.0 && order < 17; r *= 0.5)
        ++order;
    for (int i = 0; i < 3; ++i)
    {
        auto& w = windows[(std::size_t) i];
        const int o = std::max (order - i, 9);
        w.n = 1 << o;
        w.fft = std::make_unique<RealFft> (o);
        w.window.resize ((std::size_t) w.n);
        w.frame.assign ((std::size_t) w.n, 0.0);
        w.bins.assign ((std::size_t) w.n / 2 + 1, {});
        w.cumulated.assign ((std::size_t) w.n / 2 + 2, 0.0);
        double sum = 0.0;
        for (int k = 0; k < w.n; ++k)
        {
            w.window[(std::size_t) k] = 0.5 - 0.5 * std::cos (kTwoPi * k / w.n);
            sum += w.window[(std::size_t) k];
        }
        w.normalisation = 2.0 / sum;
    }
    ring.assign ((std::size_t) windows[0].n * 2, 0.0);
    writeAt = 0;
    fresh = 0;
    layout();
    reset();
}

void LiveSpectrum::setFrequencies (const std::vector<float>& hz)
{
    if (hz == frequencies)
        return;
    // Zooming keeps the picture: the shown levels are carried over to the new frequencies.
    const auto oldHz = frequencies;
    auto carry = [&] (std::vector<float>& v) {
        std::vector<float> out (hz.size(), (float) kFloorDb);
        if (! oldHz.empty() && v.size() == oldHz.size())
            for (std::size_t i = 0, j = 0; i < hz.size(); ++i)
            {
                while (j + 1 < oldHz.size() && oldHz[j + 1] < hz[i])
                    ++j;
                if (hz[i] >= oldHz.front() * 0.98f && hz[i] <= oldHz.back() * 1.02f)
                    out[i] = v[j];
            }
        v = std::move (out);
    };
    carry (level);
    carry (peak);
    carry (target);
    hold.assign (hz.size(), 0.0f);
    frequencies = hz;
    layout();
}

void LiveSpectrum::layout()
{
    reads.assign (frequencies.size(), {});
    if (windows[0].n == 0)
        return;
    // The longest window resolves fs / N; below about 45 times that it is needed, then half, then a quarter.
    const double resolution = fs / windows[0].n, split1 = 45.0 * resolution, split2 = 220.0 * resolution;
    const double half = std::exp2 (0.5 * std::clamp (settings.smoothingOctaves, 0.005, 1.0));
    for (std::size_t i = 0; i < frequencies.size(); ++i)
    {
        const double f = frequencies[i];
        auto& r = reads[i];
        auto share = [f] (double split) { return std::clamp (std::log2 (f / split) * 2.0 + 0.5, 0.0, 1.0); };
        const double a = share (split1), b = share (split2);
        r.first = b > 0.0 ? 1 : 0;
        r.mix = (float) (b > 0.0 ? b : a);
        for (int k = 0; k < 2; ++k)
        {
            const auto& w = windows[(std::size_t) (r.first + k)];
            const double bin = f * w.n / fs;
            r.lo[k] = (float) std::max (0.5, std::min (bin / half, bin - 1.5));
            r.hi[k] = (float) std::min (0.5 * w.n, std::max (bin * half, bin + 1.5));
        }
    }
}

void LiveSpectrum::reset() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0);
    for (auto* v : { &level, &peak, &target })
    {
        v->assign (frequencies.size(), (float) kFloorDb);
    }
    hold.assign (frequencies.size(), 0.0f);
    alive = false;
}

void LiveSpectrum::push (const float* samples, int count) noexcept
{
    if (ring.empty())
        return;
    for (int i = 0; i < count; ++i)
    {
        ring[writeAt] = sanitise ((double) samples[i]);
        writeAt = writeAt + 1 == ring.size() ? 0 : writeAt + 1;
    }
    fresh += count;
}

void LiveSpectrum::transform (Window& w) noexcept
{
    const auto size = ring.size();
    std::size_t at = (writeAt + size - (std::size_t) w.n) % size;
    for (int i = 0; i < w.n; ++i)
    {
        w.frame[(std::size_t) i] = ring[at] * w.window[(std::size_t) i];
        at = at + 1 == size ? 0 : at + 1;
    }
    w.fft->forward (w.frame.data(), w.bins.data());
    const double k = w.normalisation * w.normalisation / kHannNoiseBandwidth;
    double sum = 0.0;
    for (std::size_t b = 0; b < w.bins.size(); ++b)
    {
        w.cumulated[b] = sum;
        sum += k * std::norm (w.bins[b]);
    }
    w.cumulated[w.bins.size()] = sum;
}

double LiveSpectrum::bandPower (const Window& w, float lo, float hi) noexcept
{
    // Bin b covers b - 0.5 .. b + 0.5.
    auto at = [&w] (double x) {
        x = std::clamp (x + 0.5, 0.0, (double) w.bins.size());
        const auto i = std::min ((std::size_t) x, w.bins.size() - 1);
        const double t = x - (double) i;
        return w.cumulated[i] + t * (w.cumulated[i + 1] - w.cumulated[i]);
    };
    return std::max (0.0, at (hi) - at (lo));
}

void LiveSpectrum::update (double dt, double minInterval) noexcept
{
    dt = std::clamp (dt, 0.0, 0.25);
    sinceTransform += dt;
    if (fresh > 0 && sinceTransform >= minInterval)
    {
        fresh = 0;
        sinceTransform = 0.0;
        for (auto& w : windows)
            transform (w);
        const double nyquist = 0.5 * fs;
        const double wide = 10.0 * std::log10 (kReferenceOctaves / std::max (kReferenceOctaves, settings.smoothingOctaves));
        for (std::size_t i = 0; i < reads.size(); ++i)
        {
            const auto& r = reads[i];
            if (frequencies[i] >= nyquist)
            {
                target[i] = (float) kFloorDb;
                continue;
            }
            // The mean of three overlapping bands has soft edges: single bins that enter or leave do not show.
            auto read = [&] (int k) {
                const auto& w = windows[(std::size_t) (r.first + k)];
                const float shift = std::max (0.0f, (r.hi[k] - r.lo[k] - 4.0f) * 0.3f);
                if (shift == 0.0f)
                    return bandPower (w, r.lo[k], r.hi[k]);
                return (bandPower (w, r.lo[k], r.hi[k]) + bandPower (w, r.lo[k] - shift, r.hi[k] - shift) + bandPower (w, r.lo[k] + shift, r.hi[k] + shift)) / 3.0;
            };
            double p = r.mix < 1.0f ? (1.0 - r.mix) * read (0) : 0.0;
            if (r.mix > 0.0f)
                p += r.mix * read (1);
            target[i] = (float) std::max (kFloorDb, 10.0 * std::log10 (p + 1.0e-15) + wide);
        }
    }
    else if (sinceTransform > 0.15)
        std::fill (target.begin(), target.end(), (float) kFloorDb); // no audio arrives: the picture falls to rest

    const float rise = (float) (1.0 - std::exp (-dt / kAttackSeconds)), fall = (float) (settings.fallDbPerSecond * dt), peakFall = (float) (kPeakFall * dt);
    alive = false;
    for (std::size_t i = 0; i < level.size(); ++i)
    {
        level[i] = target[i] > level[i] ? level[i] + rise * (target[i] - level[i]) : std::max (target[i], level[i] - fall);
        if (level[i] >= peak[i])
        {
            peak[i] = level[i];
            hold[i] = 0.0f;
        }
        else if ((hold[i] += (float) dt) > (float) kPeakHoldSeconds)
            peak[i] = std::max (level[i], peak[i] - peakFall);
        alive = alive || level[i] > -118.0f;
    }
}

} // namespace zygote::eq::dsp
