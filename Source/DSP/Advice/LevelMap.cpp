#include "DSP/Advice/LevelMap.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kHannNoiseBandwidth = 1.5;

    double bark (double hz) noexcept { return 13.0 * std::atan (0.00076 * hz) + 3.5 * std::atan ((hz / 7500.0) * (hz / 7500.0)); }

    template <typename T>
    T middle (std::vector<T> v)
    {
        if (v.empty())
            return {};
        const auto at = v.begin() + (std::ptrdiff_t) (v.size() / 2);
        std::nth_element (v.begin(), at, v.end());
        return *at;
    }
} // namespace

LevelListener::LevelListener (double sampleRate) : fs (sampleRate > 0.0 ? sampleRate : 48000.0)
{
    int order = 13;
    for (double r = fs; r > 50000.0 && order < 17; r *= 0.5)
        ++order;
    prepare (longer, order);
    prepare (shorter, order - 2);
}

void LevelListener::prepare (Window& w, int order)
{
    w.n = 1 << order;
    w.fft = std::make_unique<RealFft> (order);
    w.window.resize ((std::size_t) w.n);
    w.frame.resize ((std::size_t) w.n);
    w.bins.resize ((std::size_t) w.n / 2 + 1);
    double sum = 0.0;
    for (int i = 0; i < w.n; ++i)
        sum += w.window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * i / w.n);
    w.normalisation = 4.0 / (sum * sum) / kHannNoiseBandwidth;
    const double binHz = fs / w.n;
    for (int b = 0; b < LevelMap::kBands; ++b)
    {
        // Every bin counts by the part of it that lies inside the band.
        const double lo = LevelMap::edgeHz (b) / binHz, hi = std::min (LevelMap::edgeHz (b + 1), 0.499 * fs) / binHz;
        auto& weight = w.weight[(std::size_t) b];
        w.from[(std::size_t) b] = std::max (1, (int) std::floor (lo + 0.5));
        w.to[(std::size_t) b] = std::min (w.n / 2, (int) std::floor (hi + 0.5));
        for (int k = w.from[(std::size_t) b]; k <= w.to[(std::size_t) b]; ++k)
            weight.push_back ((float) std::max (0.0, std::min (hi, k + 0.5) - std::max (lo, k - 0.5)));
    }
}

void LevelListener::measure (Window& w, const std::vector<float>& x, int centre, int firstBand, int lastBand, float* out)
{
    const int start = centre - w.n / 2, size = (int) x.size();
    for (int i = 0; i < w.n; ++i)
    {
        const int at = start + i;
        w.frame[(std::size_t) i] = at >= 0 && at < size ? (double) x[(std::size_t) at] * w.window[(std::size_t) i] : 0.0;
    }
    w.fft->forward (w.frame.data(), w.bins.data());
    for (int b = firstBand; b < lastBand; ++b)
    {
        double p = 0.0;
        const auto& weight = w.weight[(std::size_t) b];
        const int from = w.from[(std::size_t) b];
        for (std::size_t k = 0; k < weight.size(); ++k)
            p += (double) weight[k] * std::norm (w.bins[(std::size_t) from + k]);
        out[b] = (float) std::max (LevelMap::kSilenceDb, fastPowerDb (p * w.normalisation));
    }
}

LevelMap LevelListener::listen (const float* left, const float* right, int samples, int firstBand, int lastBand, const std::atomic<bool>* stop)
{
    LevelMap map;
    const double hop = LevelMap::kHopSeconds * fs;
    map.frames = std::max (0, (int) (samples / hop));
    const auto size = (std::size_t) (map.frames * LevelMap::kBands);
    map.mid.assign (size, (float) LevelMap::kSilenceDb);
    map.side.assign (size, (float) LevelMap::kSilenceDb);
    std::vector<float> m ((std::size_t) samples), s;
    bool stereo = false;
    if (right != nullptr)
    {
        s.resize ((std::size_t) samples);
        for (std::size_t i = 0; i < m.size(); ++i)
        {
            m[i] = 0.5f * (left[i] + right[i]);
            s[i] = 0.5f * (left[i] - right[i]);
            stereo = stereo || std::abs (s[i]) > 1.0e-5f;
        }
    }
    else
        std::copy (left, left + samples, m.begin());
    for (int t = 0; t < map.frames; ++t)
    {
        if (stop != nullptr && t % 16 == 0 && stop->load (std::memory_order_relaxed))
            return map;
        const int centre = (int) std::lround ((t + 0.5) * hop);
        for (int part = 0; part < (stereo ? 2 : 1); ++part)
        {
            const auto& x = part == 0 ? m : s;
            float* row = (part == 0 ? map.mid.data() : map.side.data()) + t * LevelMap::kBands;
            if (firstBand < split)
            {
                if (t % 2 == 0) // the lows change slowly: every other frame
                    measure (longer, x, centre, firstBand, std::min (split, lastBand), row);
                else
                    std::copy (row - LevelMap::kBands, row - LevelMap::kBands + split, row);
            }
            if (lastBand > split)
                measure (shorter, x, centre, std::max (split, firstBand), lastBand, row);
        }
    }
    return map;
}

double earWeightDb (double hz) noexcept
{
    const double f2 = hz * hz, a = 12194.217 * 12194.217;
    const double r = a * f2 * hz / ((f2 + 20.598997 * 20.598997) * std::sqrt (f2 + 158.48932 * 158.48932) * (f2 + a));
    return 20.0 * std::log10 (std::max (r, 1.0e-9)) + 0.17;
}

Audibility::Audibility (const LevelMap& map)
{
    constexpr int n = LevelMap::kBands;
    std::array<double, n> z {};
    for (int b = 0; b < n; ++b)
    {
        ear[(std::size_t) b] = earWeightDb (LevelMap::centreHz (b));
        z[(std::size_t) b] = bark (LevelMap::centreHz (b));
    }
    threshold.resize ((std::size_t) (map.frames * n));
    level.resize ((std::size_t) map.frames);
    std::vector<float> weightedAt ((std::size_t) (map.frames * n));
    for (int t = 0; t < map.frames; ++t)
    {
        double power = 0.0;
        for (int b = 0; b < n; ++b)
        {
            const double w = fastPowerDb (dbToPower (map.midAt (t)[b]) + dbToPower (map.sideAt (t)[b])) + ear[(std::size_t) b];
            weightedAt[(std::size_t) (t * n + b)] = (float) w;
            power += dbToPower (w);
        }
        level[(std::size_t) t] = fastPowerDb (std::max (power, 1.0e-20));
    }
    std::vector<double> sorted = level;
    if (! sorted.empty())
    {
        const auto at = sorted.begin() + (std::ptrdiff_t) ((sorted.size() - 1) * 95 / 100);
        std::nth_element (sorted.begin(), at, sorted.end());
        loud = *at;
    }
    for (int t = 0; t < map.frames; ++t)
    {
        const float* weighted = weightedAt.data() + t * n;
        const double loudest = *std::max_element (weighted, weighted + n);
        // Masking spreads from every band to its neighbours: up with 10 dB per bark, down with 27.
        std::array<double, n> mask {};
        double run = -300.0;
        for (int b = 0; b < n; ++b)
        {
            run -= b > 0 ? 10.0 * (z[(std::size_t) b] - z[(std::size_t) b - 1]) : 0.0;
            mask[(std::size_t) b] = run;
            run = std::max (run, (double) weighted[b]);
        }
        run = -300.0;
        for (int b = n; --b >= 0;)
        {
            run -= b + 1 < n ? 27.0 * (z[(std::size_t) b + 1] - z[(std::size_t) b]) : 0.0;
            mask[(std::size_t) b] = std::max (mask[(std::size_t) b], run);
            run = std::max (run, (double) weighted[b]);
        }
        for (int b = 0; b < n; ++b)
            threshold[(std::size_t) (t * n + b)] = (float) stevens (std::max ({ mask[(std::size_t) b] - 12.0, loudest - 60.0, loud - 60.0 }));
    }
    std::vector<double> heard;
    for (int t = 0; t < map.frames; ++t)
        if (level[(std::size_t) t] > std::max (loud - 35.0, -100.0))
        {
            awake.push_back (t);
            heard.push_back (level[(std::size_t) t]);
        }
    usual = heard.empty() ? -120.0 : middle (heard);
    for (const int t : awake)
        for (int b = 0; b < n; ++b)
            sum += loudness (t, b, map.midAt (t)[b]) + loudness (t, b, map.sideAt (t)[b]);
}

double audibleDistance (const LevelMap& map, const IdealMap& ideal, const Audibility& ear, int firstBand, int lastBand, int firstFrame) noexcept
{
    double sum = 0.0;
    const auto& x = *ideal.source;
    for (const int t : ear.active())
    {
        if (t < firstFrame)
            continue;
        if (t >= firstFrame + map.frames)
            break;
        for (int part = 0; part < 2; ++part)
        {
            const float* less = (part == 0 ? ideal.midLess : ideal.sideLess).data() + t * LevelMap::kBands;
            const float* a = part == 0 ? map.midAt (t - firstFrame) : map.sideAt (t - firstFrame);
            const float* o = part == 0 ? x.midAt (t) : x.sideAt (t);
            for (int b = firstBand; b < lastBand; ++b)
            {
                const double wanted = (double) o[b] - less[b], d = (double) a[b] - wanted;
                if (d == 0.0 || o[b] <= -119.0f)
                    continue;
                const double w = ear.loudness (t, b, std::max (wanted, (double) a[b]));
                if (w > 0.0)
                    sum += w * (std::sqrt (d * d + 1.0) - 1.0);
            }
        }
    }
    return ear.total() > 0.0 ? sum / ear.total() : 0.0;
}

} // namespace zygote::eq::dsp
