#include "DSP/Bands/SectionMatch.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    constexpr int kMaxPoints = 24;
    constexpr double kLambda = 1.0e-6;   // pull towards the bilinear section, only for degenerate systems
    constexpr double kPowerFloor = 1.0e-6;

    /** |N|^2 = p0 + p1 X + p2 X^2, |D|^2 likewise; X = tan^2(w/2) / t0. */
    struct PowerRatio
    {
        std::array<double, 3> n { 1.0, 0.0, 0.0 }, d { 1.0, 0.0, 0.0 };
        double t0 = 1.0;
    };

    double tanHalfSquared (double f, double fs) noexcept
    {
        const double t = std::tan (kPi * f / fs);
        return t * t;
    }

    /** The minimum-phase digital section of a power ratio (bilinear transform of the spectral factors). */
    BiquadCoefficients factorise (const PowerRatio& p) noexcept
    {
        auto factor = [] (const std::array<double, 3>& c, double& c2, double& c1, double& c0) {
            c0 = std::sqrt (std::max (c[0], 0.0));
            c2 = std::sqrt (std::max (c[2], 0.0));
            c1 = std::sqrt (std::max (c[1] + 2.0 * c0 * c2, 0.0));
        };
        double n2, n1, n0, d2, d1, d0;
        factor (p.n, n2, n1, n0);
        factor (p.d, d2, d1, d0);
        const double k = 1.0 / std::sqrt (p.t0), k2 = k * k;
        if (n2 == 0.0 && d2 == 0.0)
        {
            const double inv = 1.0 / (d1 * k + d0);
            return { (n1 * k + n0) * inv, (n0 - n1 * k) * inv, 0.0, (d0 - d1 * k) * inv, 0.0 };
        }
        const double inv = 1.0 / (d2 * k2 + d1 * k + d0);
        return { (n2 * k2 + n1 * k + n0) * inv, 2.0 * (n0 - n2 * k2) * inv, (n2 * k2 - n1 * k + n0) * inv,
                 2.0 * (d0 - d2 * k2) * inv, (d2 * k2 - d1 * k + d0) * inv };
    }

    /** Solves an n x n system (n <= 5) in place, partial pivoting. */
    bool solveSmall (double (&a)[5][5], double (&b)[5], int n) noexcept
    {
        for (int c = 0; c < n; ++c)
        {
            int pivot = c;
            for (int r = c + 1; r < n; ++r)
                if (std::abs (a[r][c]) > std::abs (a[pivot][c]))
                    pivot = r;
            if (! (std::abs (a[pivot][c]) > 1.0e-300))
                return false;
            if (pivot != c)
            {
                for (int k = c; k < n; ++k)
                    std::swap (a[pivot][k], a[c][k]);
                std::swap (b[pivot], b[c]);
            }
            const double inv = 1.0 / a[c][c];
            for (int r = c + 1; r < n; ++r)
            {
                const double f = a[r][c] * inv;
                for (int k = c; k < n; ++k)
                    a[r][k] -= f * a[c][k];
                b[r] -= f * b[c];
            }
        }
        for (int r = n - 1; r >= 0; --r)
        {
            double s = b[r];
            for (int k = r + 1; k < n; ++k)
                s -= a[r][k] * b[k];
            b[r] = s / a[r][r];
        }
        return true;
    }

    /** Frequencies where the section is matched: its poles, its zeros and the top of the band. */
    struct Points
    {
        std::array<double, kMaxPoints> hz {};
        int count = 0;
        double top = 20000.0;

        void add (double f) noexcept
        {
            if (count < kMaxPoints && f > 0.0 && f <= top)
                hz[(std::size_t) count++] = f;
        }
        void feature (double f, double q) noexcept
        {
            const double h = 0.5 / std::max (q, 0.25);
            const double edge = std::log (std::sqrt (1.0 + h * h) + h); // half-gain edge, as a log ratio
            for (double e : { -1.8, -0.9, -0.4, 0.0, 0.4, 0.9, 1.8 })
                add (f * std::exp (e * edge));
        }
    };

    Points matchPoints (const AnalogSection& a, double hz, double fs) noexcept
    {
        const double nyquist = 0.5 * fs;
        Points p;
        p.top = 0.985 * nyquist;
        const double fp = hz * std::sqrt (a.d0 / a.d2), qp = std::sqrt (a.d0 * a.d2) / a.d1;
        p.feature (fp, qp);
        if (a.n0 > 0.0 && a.n2 > 0.0 && a.n1 > 0.0)
        {
            const double fz = hz * std::sqrt (a.n0 / a.n2);
            if (std::abs (std::log (fz / fp)) > 1.0e-6)
                p.feature (fz, std::sqrt (a.n0 * a.n2) / a.n1);
        }
        for (double u : { 0.3, 0.5, 0.7, 0.85, 0.94, 0.985 })
            p.add (u * nyquist);
        if (p.count < 9)
            for (double u : { 0.02, 0.05, 0.12, 0.2 })
                p.add (u * nyquist);
        return p;
    }

    /** The bilinear section pre-warped at fr, as a power ratio with d[0] = 1. */
    PowerRatio bilinear (const AnalogSection& a, double hz, double fr, double t0) noexcept
    {
        const double k = fr / hz, k2 = k * k, i = 1.0 / (a.d0 * a.d0);
        const double n2 = a.n2 * k2, n1 = a.n1 * k, d2 = a.d2 * k2, d1 = a.d1 * k;
        PowerRatio p;
        p.n = { a.n0 * a.n0 * i, (n1 * n1 - 2.0 * n2 * a.n0) * i, n2 * n2 * i };
        p.d = { 1.0, (d1 * d1 - 2.0 * d2 * a.d0) * i, d2 * d2 * i };
        p.t0 = t0;
        return p;
    }

    /** Least-squares fit of a general second-order section (numerator not fixed by zeros at DC or on the axis). */
    class SecondOrderFit
    {
    public:
        SecondOrderFit (const AnalogSection& a, double hz, double fs) noexcept
        {
            const auto pts = matchPoints (a, hz, fs);
            const double fr = std::min (hz, 0.40 * fs);
            t0 = tanHalfSquared (fr, fs);
            count = pts.count;
            for (int i = 0; i < count; ++i)
            {
                x[(std::size_t) i] = tanHalfSquared (pts.hz[(std::size_t) i], fs) / t0;
                m[(std::size_t) i] = a.magnitudeSquared (pts.hz[(std::size_t) i] / hz);
            }
            m0 = (a.n0 / a.d0) * (a.n0 / a.d0);
            nyquistPower = a.magnitudeSquared (0.5 * fs / hz);
            // At the band's own frequency the response is exact, not fitted: what the graph shows there is what plays.
            anchored = hz < pts.top;
            if (anchored)
            {
                const double x0 = tanHalfSquared (hz, fs) / t0, power = a.magnitudeSquared (1.0);
                anchor = { x0, x0 * x0, -power * x0, -power * x0 * x0 };
                anchorValue = power - m0;
                anchorPower = power;
            }
            const auto blt = bilinear (a, hz, fr, t0);
            prior = { blt.n[1], blt.n[2], blt.d[1], blt.d[2] };
            // No resonance sharper than about 1.4 times the section's own (or Q 1.1 for flat ones).
            const double qd = std::sqrt (a.d0 * a.d2) / a.d1;
            const double qn = a.n0 > 0.0 && a.n2 > 0.0 && a.n1 > 0.0 ? std::sqrt (a.n0 * a.n2) / a.n1 : 0.5;
            boundD = std::min (-2.0 + 0.5 / (qd * qd), -1.2);
            boundN = std::min (-2.0 + 0.5 / (qn * qn), -1.2);
        }

        PowerRatio solve() noexcept
        {
            Unknowns t = prior;
            Weights w;
            setDenominator (prior, w);
            const Weights first = w;
            for (int pass = 0; pass < 3; ++pass)
            {
                Gram g;
                accumulate (w, g);
                t = leastSquares (g, 0b1111, {});
                if (! setDenominator (t, w))
                    break;
            }
            land (t);
            if (feasible (t))
                return ratio (t);

            // Constrained candidates: the second-order term of the denominator held at fractions of the bilinear one.
            Unknowns best = prior;
            land (best);
            if (! feasible (best))
                best = prior;
            double bestError = worstRatio (best);
            Gram g0;
            accumulate (first, g0);
            for (double c : { 6.0, 3.0, 1.5, 0.8, 0.4, 0.2, 0.1, 0.05, 0.025, 0.01, 0.003, 0.0 })
                for (bool tied : { true, false })
                {
                    if (c == 0.0 && ! tied)
                        continue; // a first-order denominator cannot carry a second-order numerator
                    const double a2 = c * prior[3];
                    Gram g = g0;
                    Unknowns u {};
                    for (int pass = 0; pass < 2; ++pass)
                    {
                        const Unknowns fixed { 0.0, tied ? nyquistPower * a2 : 0.0, 0.0, a2 };
                        u = leastSquares (g, tied ? 0b0101 : 0b0111, fixed);
                        const double lowD = 0.999 * boundD * std::sqrt (a2), lowN = 0.999 * boundN * std::sqrt (m0 * std::max (u[1], 0.0));
                        if (u[2] < lowD)
                            u = leastSquares (g, 0b0001, { 0.0, std::max (u[1], 0.0), lowD, a2 });
                        else if (u[0] < lowN)
                            u = leastSquares (g, 0b0100, { lowN, std::max (u[1], 0.0), 0.0, a2 });
                        Weights next;
                        if (pass == 1 || ! setDenominator (u, next))
                            break;
                        g = {};
                        accumulate (next, g);
                    }
                    land (u);
                    if (! feasible (u))
                        continue;
                    const double e = worstRatio (u);
                    if (e < bestError)
                    {
                        bestError = e;
                        best = u;
                    }
                }
            return ratio (best);
        }

    private:
        using Unknowns = std::array<double, 4>; // b1, b2, a1, a2
        using Weights = std::array<double, kMaxPoints>;
        struct Gram
        {
            double a[4][4] {}, r[4] {};
        };

        PowerRatio ratio (const Unknowns& t) const noexcept
        {
            PowerRatio p;
            p.n = { m0, t[0], t[1] };
            p.d = { 1.0, t[2], t[3] };
            p.t0 = t0;
            return p;
        }

        bool feasible (const Unknowns& t) const noexcept
        {
            const bool order = t[3] > 1.0e-9 * prior[3] || (t[3] == 0.0 && t[1] == 0.0);
            return order && t[3] >= 0.0 && t[1] >= 0.0 && t[2] > boundD * std::sqrt (t[3]) && t[0] > boundN * std::sqrt (m0 * t[1])
                   && (t[2] > 0.0 || t[3] > 0.0) && m0 + t[0] + t[1] > 0.0 && std::isfinite (t[0] + t[1] + t[2] + t[3]);
        }

        /** Relative weights 1 / (m D) for the next pass; false (weights unusable) if D is not positive. */
        bool setDenominator (const Unknowns& t, Weights& w) const noexcept
        {
            bool positive = true;
            for (int i = 0; i < count; ++i)
            {
                const double xi = x[(std::size_t) i];
                const double d = 1.0 + xi * (t[2] + xi * t[3]);
                positive = positive && d > 0.0;
                w[(std::size_t) i] = 1.0 / ((m[(std::size_t) i] + kPowerFloor) * std::max (d, 1.0e-9));
            }
            return positive;
        }

        void accumulate (const Weights& w, Gram& g) const noexcept
        {
            for (int i = 0; i < count; ++i)
            {
                const double xi = x[(std::size_t) i], mi = m[(std::size_t) i], wi = w[(std::size_t) i];
                const double f0 = wi * xi, f1 = f0 * xi, f2 = -mi * f0, f3 = -mi * f1, y = (mi - m0) * wi;
                const double f[4] { f0, f1, f2, f3 };
                for (int r = 0; r < 4; ++r)
                {
                    for (int c = r; c < 4; ++c)
                        g.a[r][c] += f[r] * f[c];
                    g.r[r] += f[r] * y;
                }
            }
            for (int r = 1; r < 4; ++r)
                for (int c = 0; c < r; ++c)
                    g.a[r][c] = g.a[c][r];
        }

        /** Least squares over the unknowns in `mask`, the others held at `fixed`, with the response at the band's
            frequency held exactly (a Lagrange multiplier); each column scaled to unit norm. */
        Unknowns leastSquares (const Gram& g, unsigned mask, const Unknowns& fixed) const noexcept
        {
            int col[4], n = 0;
            for (int c = 0; c < 4; ++c)
                if ((mask >> c) & 1u)
                    col[n++] = c;
            double a[5][5] {}, b[5] {}, s[4] {};
            for (int i = 0; i < n; ++i)
                s[i] = g.a[col[i]][col[i]] > 0.0 ? 1.0 / std::sqrt (g.a[col[i]][col[i]]) : 1.0;
            for (int i = 0; i < n; ++i)
            {
                double y = g.r[col[i]];
                for (int c = 0; c < 4; ++c)
                    if (! ((mask >> c) & 1u))
                        y -= g.a[col[i]][c] * fixed[(std::size_t) c];
                b[i] = y * s[i] + kLambda * prior[(std::size_t) col[i]] / s[i];
                for (int j = 0; j < n; ++j)
                    a[i][j] = g.a[col[i]][col[j]] * s[i] * s[j] + (i == j ? kLambda : 0.0);
            }
            int size = n;
            if (anchored)
            {
                double y = anchorValue, largest = 0.0;
                for (int c = 0; c < 4; ++c)
                    if (! ((mask >> c) & 1u))
                        y -= anchor[(std::size_t) c] * fixed[(std::size_t) c];
                for (int i = 0; i < n; ++i)
                    largest = std::max (largest, std::abs (anchor[(std::size_t) col[i]] * s[i]));
                if (largest > 0.0)
                {
                    for (int i = 0; i < n; ++i)
                        a[i][n] = a[n][i] = anchor[(std::size_t) col[i]] * s[i] / largest;
                    b[n] = y / largest;
                    ++size;
                }
            }
            Unknowns t = fixed;
            if (! solveSmall (a, b, size))
                return prior;
            for (int i = 0; i < n; ++i)
                t[(std::size_t) col[i]] = b[i] * s[i];
            return t;
        }

        /** Rounding in the solve leaves the anchor exact to about 1e-9; scaling the numerator would move DC, so the
            last bit goes into b1 (it exists in every section fitted here). */
        void land (Unknowns& t) const noexcept
        {
            if (! anchored)
                return;
            const double x0 = anchor[0];
            t[0] = (anchorPower * (1.0 + x0 * (t[2] + x0 * t[3])) - m0) / x0 - x0 * t[1];
        }

        /** Largest ratio between the fitted and the wanted power at the points (1 = exact). */
        double worstRatio (const Unknowns& t) const noexcept
        {
            double worst = 1.0;
            for (int i = 0; i < count; ++i)
            {
                const double mi = m[(std::size_t) i];
                if (mi < 1.0e-4)
                    continue;
                const double xi = x[(std::size_t) i];
                const double v = (m0 + xi * (t[0] + xi * t[1])) / (1.0 + xi * (t[2] + xi * t[3]));
                if (! (v > 0.0))
                    return 1.0e9;
                worst = std::max (worst, std::max (v / mi, mi / v));
            }
            return worst;
        }

        std::array<double, kMaxPoints> x {}, m {};
        int count = 0;
        double m0 = 1.0, nyquistPower = 1.0, t0 = 1.0, boundN = -1.2, boundD = -1.2;
        bool anchored = false;
        double anchorValue = 0.0, anchorPower = 1.0;
        Unknowns prior {}, anchor {};
    };

    /** Double zero at DC kept; the denominator matched at Nyquist and fitted below it. */
    BiquadCoefficients highPassSection (const AnalogSection& a, double hz, double fs) noexcept
    {
        const auto pts = matchPoints (a, hz, fs);
        const double fr = std::min (hz, 0.42 * fs);
        const double t0 = tanHalfSquared (fr, fs), k = fr / hz;
        const double n2 = a.n2 / a.d0, gain = n2 * n2;
        const double atNyquist = std::max (a.magnitudeSquared (0.5 * fs / hz) / gain, 1.0e-9);
        const double d1 = a.d1 / a.d0, d2 = a.d2 / a.d0;
        const double prior0 = 1.0 / (k * k * k * k), prior1 = (d1 * d1 - 2.0 * d2) / (k * k);
        // X^2 / (c0 + c1 X + X^2 / N) = m:  c0 + c1 X = X^2 (1 / m - 1 / N), relative weights m / X^2.
        double s00 = 0.0, s01 = 0.0, s11 = 0.0, r0 = 0.0, r1 = 0.0;
        for (int i = 0; i < pts.count; ++i)
        {
            const double f = pts.hz[(std::size_t) i];
            const double x = tanHalfSquared (f, fs) / t0;
            const double m = std::max (a.magnitudeSquared (f / hz) / gain, 1.0e-9);
            const double w = std::max (m, 1.0e-4) / (x * x), y = x * x * (1.0 / m - 1.0 / atNyquist) * w;
            const double w1 = w * x;
            s00 += w * w;
            s01 += w * w1;
            s11 += w1 * w1;
            r0 += w * y;
            r1 += w1 * y;
        }
        constexpr double lambda = 1.0e-4;
        r0 += lambda * s00 * prior0;
        r1 += lambda * s11 * prior1;
        s00 *= 1.0 + lambda;
        s11 *= 1.0 + lambda;
        const double qd = std::sqrt (d2) / d1, c2 = 1.0 / atNyquist;
        const double sharpest = std::min (-2.0 + 0.5 / (qd * qd), -1.2);
        double c0 = prior0, c1 = prior1;
        if (hz < pts.top)
        {
            // Exact at the band's own frequency: c0 + c1 X0 = y0 leaves one unknown, c0.
            const double x0 = tanHalfSquared (hz, fs) / t0;
            const double y0 = x0 * x0 * (gain / a.magnitudeSquared (1.0) - c2);
            // minimise s00 c0^2 + 2 s01 c0 c1 + s11 c1^2 - 2 r0 c0 - 2 r1 c1 with c1 = (y0 - c0) / X0
            const double u = -1.0 / x0, v = y0 / x0;
            const double den = s00 + 2.0 * s01 * u + s11 * u * u;
            c0 = den > 0.0 ? (r0 + r1 * u - s01 * v - s11 * u * v) / den : prior0;
            // Inside the region of stable sections without extra resonance: c1 >= sharpest sqrt(c0 c2), c0 > 0.
            auto valid = [&] (double c) { return c > 1.0e-6 * prior0 && v + u * c >= sharpest * std::sqrt (c * c2); };
            if (! valid (c0))
            {
                double lo = 1.0e-6 * prior0, hi = std::max (y0, lo);
                c0 = std::clamp (c0, lo * 1.01, hi);
                for (int i = 0; i < 60 && ! valid (c0); ++i)
                    c0 = 0.5 * (c0 + lo * 1.01); // a smaller c0 always raises c1
            }
            c1 = v + u * c0;
        }
        else
        {
            const double det = s00 * s11 - s01 * s01;
            c0 = det > 0.0 ? (r0 * s11 - r1 * s01) / det : prior0;
            c1 = det > 0.0 ? (r1 * s00 - r0 * s01) / det : prior1;
            if (! (c0 > 1.0e-6 * prior0) || ! std::isfinite (c0 + c1))
            {
                c0 = 1.0e-3 * prior0;
                c1 = (r1 - s01 * c0) / s11;
            }
            c1 = std::max (c1, sharpest * std::sqrt (c0 * c2));
        }
        PowerRatio p;
        p.n = { 0.0, 0.0, gain };
        p.d = { c0, c1, c2 };
        p.t0 = t0;
        return factorise (p);
    }

    /** Zeros on the unit circle at the analog zero frequency; DC and Nyquist exact, the width fitted. */
    BiquadCoefficients notchSection (const AnalogSection& a, double hz, double fs) noexcept
    {
        const double fz = std::min (hz * std::sqrt (a.n0 / a.n2), 0.499 * fs);
        const auto pts = matchPoints (a, hz, fs);
        const double t0 = tanHalfSquared (fz, fs);
        const double dc = std::max ((a.n0 / a.d0) * (a.n0 / a.d0), 1.0e-12);
        const double atNyquist = std::max (a.magnitudeSquared (0.5 * fs / hz), 1.0e-9);
        // dc (1 - X)^2 / (1 + c1 X + c2 X^2) = m, c2 = dc / N.
        const double c2 = dc / atNyquist;
        double num = 0.0, den = 0.0;
        for (int i = 0; i < pts.count; ++i)
        {
            const double f = pts.hz[(std::size_t) i];
            const double x = tanHalfSquared (f, fs) / t0, m = a.magnitudeSquared (f / hz), n = dc * (1.0 - x) * (1.0 - x);
            if (m < 1.0e-3 || n < 1.0e-9)
                continue;
            const double w = 1.0 / n, u = m * x * w, y = (n - m * (1.0 + c2 * x * x)) * w;
            num += u * y;
            den += u * u;
        }
        const double qd = std::sqrt (a.d0 * a.d2) / a.d1;
        double c1 = den > 0.0 ? num / den : 1.0 / (qd * qd) - 2.0;
        c1 = std::max (c1, std::min (-2.0 + 0.5 / (qd * qd), -1.2) * std::sqrt (c2));
        const double k2 = 1.0 / t0, k = std::sqrt (k2);
        const double g = std::sqrt (dc), d2 = std::sqrt (c2), d1 = std::sqrt (std::max (c1 + 2.0 * d2, 0.0));
        const double inv = 1.0 / (d2 * k2 + d1 * k + 1.0);
        return { g * (1.0 + k2) * inv, 2.0 * g * (1.0 - k2) * inv, g * (1.0 + k2) * inv, 2.0 * (1.0 - d2 * k2) * inv, (d2 * k2 - d1 * k + 1.0) * inv };
    }

    BiquadCoefficients allPassSection (const AnalogSection& a, double hz, double fs) noexcept
    {
        const double k = 1.0 / std::tan (kPi * std::min (hz, 0.49 * fs) / fs), k2 = k * k;
        if (a.d2 == 0.0)
        {
            const double c = (a.d0 - a.d1 * k) / (a.d0 + a.d1 * k);
            return { c, 1.0, 0.0, c, 0.0 };
        }
        const double inv = 1.0 / (a.d2 * k2 + a.d1 * k + a.d0);
        const double a1 = 2.0 * (a.d0 - a.d2 * k2) * inv, a2 = (a.d2 * k2 - a.d1 * k + a.d0) * inv;
        return { a2, a1, 1.0, a1, a2 };
    }

    /** First-order section matched at DC, Nyquist and one frequency between its pole and its zero. */
    BiquadCoefficients firstOrderSection (const AnalogSection& a, double hz, double fs) noexcept
    {
        const double fp = hz * a.d0 / a.d1;
        const double fz = a.n0 > 0.0 && a.n1 > 0.0 ? hz * a.n0 / a.n1 : fp;
        const double fm = std::clamp (std::sqrt (fp * fz), 1.0, 0.4925 * fs);
        const double t0 = tanHalfSquared (fm, fs);
        const double m0 = (a.n0 / a.d0) * (a.n0 / a.d0), m1 = a.magnitudeSquared (fm / hz), mn = a.magnitudeSquared (0.5 * fs / hz);
        if (! (std::abs (m1 - mn) > 1.0e-12 * (m1 + mn)))
            return { std::sqrt (m0), 0.0, 0.0, 0.0, 0.0 };
        const double c1 = (m0 - m1) / (m1 - mn); // positive: a first-order magnitude is monotone
        PowerRatio p;
        p.n = { m0, std::max (mn * c1, 0.0), 0.0 };
        p.d = { 1.0, std::max (c1, 1.0e-12), 0.0 };
        p.t0 = t0;
        return factorise (p);
    }
} // namespace

BiquadCoefficients matchedSection (const AnalogSection& a, double hz, double fs) noexcept
{
    if (a.allPass)
        return allPassSection (a, hz, fs);
    if (a.n2 == a.d2 && a.n1 == a.d1 && a.n0 == a.d0)
        return BiquadCoefficients::identity();
    if (a.d2 == 0.0)
        return firstOrderSection (a, hz, fs);
    BiquadCoefficients c;
    if (a.n0 == 0.0 && a.n1 == 0.0)
        c = highPassSection (a, hz, fs);
    else if (a.n1 == 0.0 && a.n0 > 0.0 && a.n2 > 0.0)
        c = notchSection (a, hz, fs);
    else
    {
        // The reciprocal section is easier when this one ends higher than it starts, or dips.
        const bool invertible = a.n0 > 0.0 && a.n1 > 0.0 && a.n2 > 0.0;
        const double low = a.n0 * a.d2, high = a.n2 * a.d0;
        const bool flip = invertible && (low < high * (1.0 - 1.0e-12) || (low <= high * (1.0 + 1.0e-12) && a.n1 < a.d1));
        AnalogSection s = a;
        if (flip)
        {
            std::swap (s.n0, s.d0);
            std::swap (s.n1, s.d1);
            std::swap (s.n2, s.d2);
        }
        auto p = SecondOrderFit (s, hz, fs).solve();
        if (flip)
        {
            const double inv = 1.0 / p.n[0];
            PowerRatio r;
            r.n = { p.d[0] * inv, p.d[1] * inv, p.d[2] * inv };
            r.d = { 1.0, p.n[1] * inv, p.n[2] * inv };
            r.t0 = p.t0;
            p = r;
        }
        c = factorise (p);
    }
    if (c.isFinite() && c.isStable (0.0))
        return c;
    const double fr = std::min (hz, 0.45 * fs);
    c = factorise (bilinear (a, hz, fr, tanHalfSquared (fr, fs)));
    return c.isFinite() && c.isStable (0.0) ? c : BiquadCoefficients::identity();
}

} // namespace zygote::eq::dsp
