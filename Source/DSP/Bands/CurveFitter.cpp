#include "DSP/Bands/CurveFitter.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    using Vec = std::vector<double>;

    class Fitter
    {
    public:
        Fitter (const Vec& hzIn, const Vec& targetIn, const Vec& weightIn, const CurveFitSettings& settings)
            : hz (hzIn), target (targetIn), weight (weightIn), s (settings), points ((int) hzIn.size())
        {
            weight.resize ((std::size_t) points, 1.0);
            residual = target;
        }

        CurveFit run()
        {
            CurveFit out;
            if (points < 4)
                return out;
            if (s.allowCuts)
                takeCuts();
            if (s.allowShelves)
                takeShelves();
            for (int guard = 0; guard < 3 * s.maxBands && (int) bands.size() < s.maxBands; ++guard)
            {
                if (worst() <= s.toleranceDb || ! addBell())
                    break;
                refine (10);
                prune();
            }
            refine (40);
            prune();
            for (const auto& b : bands)
                out.bands.push_back (b);
            std::sort (out.bands.begin(), out.bands.end(), [] (const auto& a, const auto& b) { return a.frequency < b.frequency; });
            out.worstDb = worst();
            double e = 0.0, w = 0.0;
            for (int i = 0; i < points; ++i)
            {
                e += weight[(std::size_t) i] * residual[(std::size_t) i] * residual[(std::size_t) i];
                w += weight[(std::size_t) i];
            }
            out.rmsDb = w > 0.0 ? std::sqrt (e / w) : 0.0;
            return out;
        }

    private:
        static BandSettings make (BandShape shape, double f, double g, double q, int slope = 12)
        {
            BandSettings b;
            b.used = b.on = true;
            b.shape = shape;
            b.frequency = f;
            b.gainDb = g;
            b.q = q;
            b.slope = slope;
            return b;
        }

        void curveOf (const BandSettings& b, Vec& out) const
        {
            std::array<AnalogSection, kMaxBandSections> a;
            const int n = shapeHasGain (b.shape) && b.gainDb == 0.0 ? 0 : analogBand (b.shape, b.slope, b.frequency, b.q, b.gainDb, a);
            out.resize ((std::size_t) points);
            for (int i = 0; i < points; ++i)
            {
                double p = 1.0;
                for (int k = 0; k < n; ++k)
                    p *= a[(std::size_t) k].magnitudeSquared (hz[(std::size_t) i] / b.frequency);
                out[(std::size_t) i] = 10.0 * std::log10 (std::max (p, 1.0e-12));
            }
        }

        double worst() const
        {
            double w = 0.0;
            for (int i = 0; i < points; ++i)
                if (weight[(std::size_t) i] > 0.0)
                    w = std::max (w, std::min (1.0, weight[(std::size_t) i]) * std::abs (residual[(std::size_t) i]));
            return w;
        }

        void recompute()
        {
            curves.resize (bands.size());
            residual = target;
            for (std::size_t k = 0; k < bands.size(); ++k)
            {
                curveOf (bands[k], curves[k]);
                for (int i = 0; i < points; ++i)
                    residual[(std::size_t) i] -= curves[k][(std::size_t) i];
            }
        }

        /** A steep fall towards one end becomes a cut; the fit ignores what lies far below it. */
        void takeCuts()
        {
            for (bool low : { true, false })
            {
                auto at = [&] (int i) { return low ? i : points - 1 - i; }; // from the end inwards
                if (target[(std::size_t) at (0)] > -9.0)
                    continue;
                int deep = -1, edge = -1;
                for (int i = 0; i < points; ++i)
                {
                    const double t = target[(std::size_t) at (i)];
                    if (deep < 0 && t > -15.0)
                        deep = i;
                    if (t > -3.0)
                    {
                        edge = i;
                        break;
                    }
                }
                if (edge <= 0)
                    continue; // the whole curve is low: a level, not a cut
                deep = std::clamp (deep < 0 ? 0 : deep, 0, edge - 1);
                const double octaves = std::abs (std::log2 (hz[(std::size_t) at (edge)] / hz[(std::size_t) at (deep)]));
                const double fall = target[(std::size_t) at (edge)] - target[(std::size_t) at (deep)];
                const double perOctave = octaves > 1.0e-3 ? fall / octaves : 96.0;
                if (perOctave < 4.0)
                    continue; // a slope, not a cut
                const int slope = std::clamp (6 * (int) std::lround (1.25 * perOctave / 6.0), 6, kMaxSlope);
                bands.push_back (make (low ? BandShape::LowCut : BandShape::HighCut, hz[(std::size_t) at (edge)], 0.0, 0.7071, slope));
                for (int i = 0; i < points; ++i)
                    if (target[(std::size_t) at (i)] < -12.0 && i <= edge)
                        weight[(std::size_t) at (i)] *= 0.02;
            }
            if (! bands.empty())
            {
                recompute();
                refine (15);
            }
        }

        void takeShelves()
        {
            const std::size_t before = bands.size();
            const double span = std::log2 (hz.back() / hz.front());
            for (bool low : { true, false })
            {
                auto at = [&] (int i) { return (std::size_t) (low ? i : points - 1 - i); };
                // Level of the outer half octave, and where the curve has lost half of it.
                double level = 0.0, sum = 0.0;
                for (int i = 0; i < points && std::abs (std::log2 (hz[at (i)] / hz[at (0)])) <= 0.5; ++i)
                {
                    level += weight[at (i)] * residual[at (i)];
                    sum += weight[at (i)];
                }
                if (! (sum > 0.05))
                    continue;
                level /= sum;
                if (std::abs (level) < std::max (0.3, s.toleranceDb))
                    continue;
                int i = 0;
                while (i < points - 1 && residual[at (i)] / level > 0.5)
                    ++i;
                const double f = hz[at (i)];
                if (std::abs (std::log2 (f / hz[at (0)])) > 0.75 * span)
                    continue; // nearly the whole spectrum: bells and the other shelf describe it better
                bands.push_back (make (low ? BandShape::LowShelf : BandShape::HighShelf, f, level, 0.7071));
            }
            if (bands.size() > before)
            {
                recompute();
                refine (20);
                prune();
            }
        }

        bool addBell()
        {
            // The deviation with the largest height, weighted a little by its width.
            int best = -1;
            double height = 0.0;
            for (int i = 0; i < points; ++i)
            {
                const double h = std::min (1.0, weight[(std::size_t) i]) * std::abs (residual[(std::size_t) i]);
                if (h > height)
                {
                    height = h;
                    best = i;
                }
            }
            if (best < 0)
                return false;
            const double peak = residual[(std::size_t) best];
            int lo = best, hi = best;
            while (lo > 0 && residual[(std::size_t) lo - 1] / peak > 0.5)
                --lo;
            while (hi < points - 1 && residual[(std::size_t) hi + 1] / peak > 0.5)
                ++hi;
            const double octaves = std::max (0.08, std::log2 (hz[(std::size_t) hi] / hz[(std::size_t) lo]));
            const double r = std::exp2 (octaves);
            const double q = std::clamp (std::sqrt (r) / (r - 1.0), s.minQ, s.maxQ);
            const double centre = std::sqrt (hz[(std::size_t) hi] * hz[(std::size_t) lo]);
            bands.push_back (make (BandShape::Bell, octaves > 0.7 ? centre : hz[(std::size_t) best], std::clamp (peak, -kMaxBandGainDb, kMaxBandGainDb), q));
            recompute();
            return true;
        }

        void prune()
        {
            const auto before = bands.size();
            bands.erase (std::remove_if (bands.begin(), bands.end(),
                                         [] (const BandSettings& b) { return shapeHasGain (b.shape) && std::abs (b.gainDb) < 0.05; }),
                         bands.end());
            if (bands.size() != before)
                recompute();
        }

        static int freeOf (const BandSettings& b) { return shapeIsCut (b.shape) ? 2 : 3; }

        void move (BandSettings& b, int parameter, double amount) const
        {
            // Cuts: frequency, Q. Others: frequency, Q, gain.
            if (parameter == 0)
                b.frequency = std::clamp (b.frequency * std::exp2 (amount), std::max (kMinBandHz, 0.5 * hz.front()), std::min (kMaxBandHz, 1.5 * hz.back()));
            else if (parameter == 1)
            {
                const bool bell = b.shape == BandShape::Bell;
                b.q = std::clamp (b.q * std::exp2 (amount), bell ? s.minQ : 0.35, bell ? s.maxQ : 1.6);
            }
            else
                b.gainDb = std::clamp (b.gainDb + amount, -kMaxBandGainDb, kMaxBandGainDb);
        }

        double costOf (const Vec& r) const
        {
            double c = 0.0;
            for (int i = 0; i < points; ++i)
                c += weight[(std::size_t) i] * r[(std::size_t) i] * r[(std::size_t) i];
            return c;
        }

        /** Levenberg-Marquardt over the parameters of every band. */
        void refine (int iterations)
        {
            if (bands.empty())
                return;
            recompute();
            double cost = costOf (residual), damping = 1.0e-2;
            Vec moved;
            for (int it = 0; it < iterations; ++it)
            {
                int n = 0;
                for (const auto& b : bands)
                    n += freeOf (b);
                std::vector<Vec> jacobian;
                jacobian.reserve ((std::size_t) n);
                for (std::size_t k = 0; k < bands.size(); ++k)
                    for (int p = 0; p < freeOf (bands[k]); ++p)
                    {
                        constexpr double h[3] = { 0.01, 0.02, 0.05 };
                        BandSettings b = bands[k];
                        move (b, p, h[p]);
                        double step = h[p];
                        if (b == bands[k])
                        {
                            move (b, p, -h[p]); // at a limit: look the other way
                            step = -h[p];
                        }
                        curveOf (b, moved);
                        Vec column ((std::size_t) points);
                        for (int i = 0; i < points; ++i)
                            column[(std::size_t) i] = (moved[(std::size_t) i] - curves[k][(std::size_t) i]) / step;
                        jacobian.push_back (std::move (column));
                    }
                std::vector<Vec> a ((std::size_t) n, Vec ((std::size_t) n, 0.0));
                Vec g ((std::size_t) n, 0.0);
                for (int r = 0; r < n; ++r)
                {
                    for (int c = r; c < n; ++c)
                    {
                        double sum = 0.0;
                        for (int i = 0; i < points; ++i)
                            sum += weight[(std::size_t) i] * jacobian[(std::size_t) r][(std::size_t) i] * jacobian[(std::size_t) c][(std::size_t) i];
                        a[(std::size_t) r][(std::size_t) c] = a[(std::size_t) c][(std::size_t) r] = sum;
                    }
                    for (int i = 0; i < points; ++i)
                        g[(std::size_t) r] += weight[(std::size_t) i] * jacobian[(std::size_t) r][(std::size_t) i] * residual[(std::size_t) i];
                }
                bool improved = false;
                double gained = 0.0;
                for (int attempt = 0; attempt < 6 && ! improved; ++attempt)
                {
                    auto m = a;
                    auto d = g;
                    for (int r = 0; r < n; ++r)
                        m[(std::size_t) r][(std::size_t) r] += damping * a[(std::size_t) r][(std::size_t) r] + 1.0e-9;
                    for (int c = 0; c < n; ++c)
                        for (int r = c + 1; r < n; ++r)
                        {
                            const double f = m[(std::size_t) r][(std::size_t) c] / m[(std::size_t) c][(std::size_t) c];
                            if (f == 0.0)
                                continue;
                            for (int k = c; k < n; ++k)
                                m[(std::size_t) r][(std::size_t) k] -= f * m[(std::size_t) c][(std::size_t) k];
                            d[(std::size_t) r] -= f * d[(std::size_t) c];
                        }
                    for (int r = n - 1; r >= 0; --r)
                    {
                        for (int k = r + 1; k < n; ++k)
                            d[(std::size_t) r] -= m[(std::size_t) r][(std::size_t) k] * d[(std::size_t) k];
                        d[(std::size_t) r] /= m[(std::size_t) r][(std::size_t) r];
                    }
                    auto trial = bands;
                    int index = 0;
                    for (auto& b : trial)
                        for (int p = 0; p < freeOf (b); ++p)
                        {
                            constexpr double limit[3] = { 0.5, 0.8, 4.0 };
                            move (b, p, std::clamp (d[(std::size_t) index++], -limit[p], limit[p]));
                        }
                    std::swap (bands, trial);
                    recompute();
                    const double c = costOf (residual);
                    if (c < cost)
                    {
                        improved = true;
                        gained = cost - c;
                        cost = c;
                        damping = std::max (1.0e-6, damping * 0.3);
                    }
                    else
                    {
                        std::swap (bands, trial);
                        recompute();
                        damping *= 6.0;
                    }
                }
                if (! improved || gained < 1.0e-5 * cost + 1.0e-9)
                    break;
            }
        }

        const Vec hz, target;
        Vec weight, residual;
        CurveFitSettings s;
        int points = 0;
        std::vector<BandSettings> bands;
        std::vector<Vec> curves;
    };
} // namespace

CurveFit fitCurve (const std::vector<double>& hz, const std::vector<double>& targetDb, const std::vector<double>& weight, const CurveFitSettings& settings)
{
    return Fitter (hz, targetDb, weight, settings).run();
}

} // namespace zygote::eq::dsp
