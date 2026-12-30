#include "DSP/Advice/Signature.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    constexpr int B = Signature::B;
    constexpr double kPriorTracks = 4.0; // an ordinary spread counts as much as four tracks
    constexpr double kColour = 5.0, kSmoothOctaves = 0.9;

    /** How much finished songs differ at a frequency (standard deviation, dB): measured on 65 of them (docs/ADVICE.md section 4). */
    double ordinarySpread (double hz) noexcept
    {
        const double x = std::log2 (hz / 1000.0);
        return 3.2 + 1.1 * std::max (0.0, -x - 1.0) + 1.6 * std::max (0.0, x - 1.5);
    }

    /** Solves A y = r for a symmetric positive definite A (B * B, overwritten). */
    void solve (std::vector<double>& a, Signature::Levels& r) noexcept
    {
        auto at = [&a] (int i, int j) -> double& { return a[(std::size_t) (i * B + j)]; };
        for (int j = 0; j < B; ++j)
        {
            double d = at (j, j);
            for (int k = 0; k < j; ++k)
                d -= at (j, k) * at (j, k);
            d = std::sqrt (std::max (d, 1.0e-9));
            at (j, j) = d;
            for (int i = j + 1; i < B; ++i)
            {
                double v = at (i, j);
                for (int k = 0; k < j; ++k)
                    v -= at (i, k) * at (j, k);
                at (i, j) = v / d;
            }
        }
        for (int i = 0; i < B; ++i)
        {
            double v = r[(std::size_t) i];
            for (int k = 0; k < i; ++k)
                v -= at (i, k) * r[(std::size_t) k];
            r[(std::size_t) i] = v / at (i, i);
        }
        for (int i = B; --i >= 0;)
        {
            double v = r[(std::size_t) i];
            for (int k = i + 1; k < B; ++k)
                v -= at (k, i) * r[(std::size_t) k];
            r[(std::size_t) i] = v / at (i, i);
        }
    }
    double octaves (int i, int j) noexcept { return std::abs (i - j) / (double) LevelMap::kPerOctave; }

    /** Average level of the middle register: the reference of every spectrum here. */
    double middleOf (const Signature::Levels& level) noexcept
    {
        double sum = 0.0;
        int n = 0;
        for (int b = LevelMap::bandOf (250.0); b <= LevelMap::bandOf (4000.0); ++b)
            if (level[(std::size_t) b] > -115.0)
            {
                sum += level[(std::size_t) b];
                ++n;
            }
        return n > 0 ? sum / n : 0.0;
    }
} // namespace

Signature::Levels Signature::mean() const noexcept
{
    Levels m {};
    for (int b = 0; b < B; ++b)
    {
        double sum = 0.0;
        int n = 0;
        for (const auto& t : tracks)
            if (t.level[(std::size_t) b] > -115.0)
            {
                sum += t.level[(std::size_t) b];
                ++n;
            }
        m[(std::size_t) b] = n > 0 ? sum / n : -120.0;
    }
    return m;
}

std::vector<double> Signature::covariance() const
{
    const auto m = mean();
    const double n = (double) tracks.size();
    std::vector<double> s ((std::size_t) (B * B), 0.0);
    for (int i = 0; i < B; ++i)
        for (int j = 0; j < B; ++j)
        {
            double sum = 0.0;
            for (const auto& t : tracks)
            {
                const auto away = [&] (int b) { return t.level[(std::size_t) b] > -115.0 && m[(std::size_t) b] > -115.0 ? std::clamp (t.level[(std::size_t) b] - m[(std::size_t) b], -20.0, 20.0) : 0.0; };
                sum += away (i) * away (j);
            }
            // The estimate of a few tracks is too small by (n - 1) / n; the ordinary spread fills in.
            const double usual = ordinarySpread (LevelMap::centreHz (i)) * ordinarySpread (LevelMap::centreHz (j)) * std::exp (-octaves (i, j) / 0.8);
            s[(std::size_t) (i * B + j)] = (sum + kPriorTracks * usual) / (std::max (0.0, n - 1.0) + kPriorTracks);
        }
    return s;
}

Signature::Levels Signature::spread() const
{
    Levels r {};
    const auto s = covariance();
    for (int b = 0; b < B; ++b)
        r[(std::size_t) b] = std::sqrt (s[(std::size_t) (b * B + b)]);
    return r;
}

Signature::Levels Signature::correction (const Levels& level, double amount) const
{
    Levels away {}, out {};
    if (tracks.empty())
        return out;
    const auto m = mean();
    auto a = covariance();
    double top = -200.0;
    for (const double l : level)
        top = std::max (top, l);
    const double middle = middleOf (level), more = 1.0 + 1.0 / (double) tracks.size();
    std::array<bool, B> there {};
    auto colour = [] (int i, int j) { return kColour * kColour * std::exp (-0.5 * (octaves (i, j) / kSmoothOctaves) * (octaves (i, j) / kSmoothOctaves)); };
    for (int b = 0; b < B; ++b)
    {
        there[(std::size_t) b] = level[(std::size_t) b] > top - 65.0 && m[(std::size_t) b] > -115.0;
        away[(std::size_t) b] = there[(std::size_t) b] ? m[(std::size_t) b] - (level[(std::size_t) b] - middle) : 0.0;
    }
    for (int i = 0; i < B; ++i)
        for (int j = 0; j < B; ++j)
        {
            auto& v = a[(std::size_t) (i * B + j)];
            const bool both = there[(std::size_t) i] && there[(std::size_t) j];
            // The overall level is free (a large common variance); a band without sound says nothing.
            v = both ? v * more + colour (i, j) + 1.0e4 : 0.0;
            if (i == j)
                v += both ? 0.25 : 1.0;
        }
    solve (a, away);
    double sum = 0.0, weights = 0.0;
    for (int i = 0; i < B; ++i)
    {
        double v = 0.0;
        for (int j = 0; j < B; ++j)
            if (there[(std::size_t) j])
                v += colour (i, j) * away[(std::size_t) j];
        out[(std::size_t) i] = v;
        if (there[(std::size_t) i])
        {
            const double w = std::exp (0.0690775527898 * (level[(std::size_t) i] - top + earWeightDb (LevelMap::centreHz (i))));
            sum += w * v;
            weights += w;
        }
    }
    // What the correction does to the loudness is not colour: the bands that carry the sound stay on average where they are.
    for (int i = 0; i < B; ++i)
        out[(std::size_t) i] = amount * std::clamp (out[(std::size_t) i] - (weights > 0.0 ? sum / weights : 0.0), -12.0, 12.0);
    return out;
}

void AverageLevels::add (const float* left, const float* right, int samples)
{
    add (listener.listen (left, right, samples));
}

void AverageLevels::add (const LevelMap& map)
{
    const Audibility ear (map);
    for (const int t : ear.active())
    {
        for (int b = 0; b < B; ++b)
            power[(std::size_t) b] += dbToPower (map.midAt (t)[b]) + dbToPower (map.sideAt (t)[b]);
        ++frames;
    }
}

Signature::Levels AverageLevels::levels() const noexcept
{
    Signature::Levels l {};
    l.fill (-120.0);
    if (frames == 0)
        return l;
    for (int b = 0; b < B; ++b)
        l[(std::size_t) b] = std::max (-120.0, fastPowerDb (power[(std::size_t) b] / (double) frames));
    const double middle = middleOf (l);
    for (auto& v : l)
        v = v > -115.0 ? v - middle : -120.0;
    return l;
}

} // namespace zygote::eq::dsp
