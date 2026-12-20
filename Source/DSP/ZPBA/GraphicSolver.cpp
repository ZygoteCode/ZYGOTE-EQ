#include "DSP/ZPBA/GraphicSolver.h"

#include "DSP/Filters/BiquadDesign.h"

namespace zygote::eq::dsp
{
const char* bandModeName (BandMode mode) noexcept
{
    switch (mode)
    {
        case BandMode::Classic:   return "Classic";
        case BandMode::Precision: return "Precision";
        case BandMode::Musical:   return "Musical";
        case BandMode::Count:     break;
    }
    return "Precision";
}

double GraphicSolver::nominalQ (LayoutId layout) noexcept
{
    return design::qFromOctaves (bandLayout (layout).octavesPerBand);
}

double GraphicSolver::precisionQ (LayoutId layout) noexcept
{
    return design::qFromOctaves (bandLayout (layout).octavesPerBand * kPrecisionBandwidthFactor);
}

double GraphicSolver::musicalQ (LayoutId layout, double gainDb, double width) noexcept
{
    // Proportional-Q: bandwidth factor 2 at 0 dB falling linearly to 1 at 12 dB and to 0.75 at
    // 15 dB and beyond, multiplied by Width (0.5 .. 2). docs/MATHEMATICAL_MODEL.md section 3.3.
    const double g = std::min (std::abs (gainDb), 15.0);
    const double factor = std::max (0.75, 2.0 - g / 12.0);
    const double octaves = bandLayout (layout).octavesPerBand * factor * std::clamp (width, 0.5, 2.0);
    return design::qFromOctaves (octaves);
}

double GraphicSolver::responseDb (const BandFilterSet& set, double f, double fs) noexcept
{
    const double w = kTwoPi * f / fs;
    const double s2 = BiquadCoefficients::sinHalfSquared (w);
    double product = 1.0;
    for (int b = 0; b < set.numBands; ++b)
        product *= design::peakingMatched (set.centreHz[(std::size_t) b], set.q[(std::size_t) b],
                                           set.gainDb[(std::size_t) b], fs)
                       .magnitudeSquared (s2);
    return 10.0 * std::log10 (std::max (product, 1.0e-300));
}

BandFilterSet GraphicSolver::solve (LayoutId layoutId, BandMode mode, const double* sliderDb, double width, double fs) noexcept
{
    const auto& layout = bandLayout (layoutId);
    BandFilterSet out;
    out.numBands = layout.numBands;
    for (int b = 0; b < layout.numBands; ++b)
    {
        const double t = std::clamp (sanitise (sliderDb[b]), -kMaxFilterGainDb, kMaxFilterGainDb);
        out.centreHz[(std::size_t) b] = layout.centreHz[(std::size_t) b];
        out.gainDb[(std::size_t) b] = t;
        switch (mode)
        {
            case BandMode::Classic:   out.q[(std::size_t) b] = nominalQ (layoutId); break;
            case BandMode::Musical:   out.q[(std::size_t) b] = musicalQ (layoutId, t, width); break;
            case BandMode::Precision:
            case BandMode::Count:     out.q[(std::size_t) b] = precisionQ (layoutId); break;
        }
    }
    if (mode == BandMode::Precision)
        solvePrecision (layout, out.gainDb.data(), fs, out);
    return out;
}

namespace
{
    /** ln(1 + e) for |e| small (third-order series; error ~ e^4 / 4 < 1e-11 for the probe step). */
    double log1pSmall (double e) noexcept
    {
        return e * (1.0 - e * (0.5 - e / 3.0));
    }

    constexpr double kTenOverLn10 = 4.34294481903251827651; // 10 / ln 10
} // namespace

void GraphicSolver::solvePrecision (const BandLayout& layout, const double* sliders, double fs, BandFilterSet& out) noexcept
{
    // Bands whose centre lies above 0.46 fs cannot be realised (only possible below the supported
    // 44.1 kHz, where the 20 kHz band sits at 0.452 fs): they are left out of the system and kept flat.
    int n = 0;
    while (n < layout.numBands && layout.centreHz[(std::size_t) n] < 0.46 * fs)
        ++n;
    for (int b = n; b < layout.numBands; ++b)
        out.gainDb[(std::size_t) b] = 0.0;

    std::array<double, kMaxBands> target {};
    bool allZero = true;
    for (int i = 0; i < n; ++i)
    {
        target[(std::size_t) i] = sliders[i];
        allZero = allZero && sliders[i] == 0.0;
        const double w = kTwoPi * layout.centreHz[(std::size_t) i] / fs;
        sinHalf2[(std::size_t) i] = BiquadCoefficients::sinHalfSquared (w);
    }
    out.iterations = 0;
    out.maxCentreErrorDb = 0.0;
    out.clamped = false;
    if (allZero)
        return; // flat: every filter gain stays exactly 0 dB (identity sections)

    const double q = out.q[0];
    auto& g = out.gainDb; // starts at the slider values
    constexpr double h = 0.01; // dB probe step for the Jacobian

    // Summed response at every centre for the gains in `gains`; fills `magnitude` (|H_b(f_i)|^2)
    // and returns the max |target - response|, writing the residual.
    auto evaluate = [&] (const std::array<double, kMaxBands>& gains, bool fillMagnitude) {
        for (int b = 0; b < n; ++b)
            sections[(std::size_t) b] = design::peakingMatched (layout.centreHz[(std::size_t) b], q, gains[(std::size_t) b], fs);
        double worst = 0.0;
        for (int i = 0; i < n; ++i)
        {
            double product = 1.0;
            for (int b = 0; b < n; ++b)
            {
                const double m = sections[(std::size_t) b].magnitudeSquared (sinHalf2[(std::size_t) i]);
                if (fillMagnitude)
                    magnitude[(std::size_t) i][(std::size_t) b] = m;
                product *= m;
            }
            const double r = target[(std::size_t) i] - 10.0 * std::log10 (std::max (product, 1.0e-300));
            residual[(std::size_t) i] = r;
            worst = std::max (worst, std::abs (r));
        }
        return worst;
    };

    double err = evaluate (g, true);
    for (int it = 0; it < kMaxIterations && err > kToleranceDb; ++it)
    {
        // Jacobian J[i][b] = d(dB response of band b at f_i) / d(g_b), by a one-sided probe.
        for (int b = 0; b < n; ++b)
        {
            const double gb = g[(std::size_t) b];
            const double step = (gb + h <= kMaxFilterGainDb) ? h : -h;
            probe[(std::size_t) b] = design::peakingMatched (layout.centreHz[(std::size_t) b], q, gb + step, fs);
            for (int i = 0; i < n; ++i)
            {
                const double m1 = probe[(std::size_t) b].magnitudeSquared (sinHalf2[(std::size_t) i]);
                const double ratio = m1 / magnitude[(std::size_t) i][(std::size_t) b];
                jacobian[(std::size_t) i][(std::size_t) b] = kTenOverLn10 * log1pSmall (ratio - 1.0) / step;
            }
        }
        for (int i = 0; i < n; ++i)
            delta[(std::size_t) i] = residual[(std::size_t) i];
        if (! solveLinearSystem (jacobian, delta, n))
            break;

        // Damped Newton step: halve the step while the worst error grows (at most 4 times).
        double scale = 1.0;
        double newErr = err;
        for (int attempt = 0; attempt < 5; ++attempt)
        {
            for (int b = 0; b < n; ++b)
                trial[(std::size_t) b] = std::clamp (g[(std::size_t) b] + scale * delta[(std::size_t) b], -kMaxFilterGainDb, kMaxFilterGainDb);
            newErr = evaluate (trial, false);
            if (newErr < err || attempt == 4)
                break;
            scale *= 0.5;
        }
        out.iterations = it + 1;
        if (! (newErr < err))
            break; // no progress: keep the best solution found
        g = trial;
        err = evaluate (g, true);
    }

    out.maxCentreErrorDb = err;
    for (int b = 0; b < n; ++b)
        out.clamped = out.clamped || std::abs (g[(std::size_t) b]) >= kMaxFilterGainDb;
}

bool solveLinearSystem (std::array<std::array<double, kMaxBands>, kMaxBands>& a, std::array<double, kMaxBands>& b, int n) noexcept
{
    for (int col = 0; col < n; ++col)
    {
        int pivot = col;
        double best = std::abs (a[(std::size_t) col][(std::size_t) col]);
        for (int r = col + 1; r < n; ++r)
            if (std::abs (a[(std::size_t) r][(std::size_t) col]) > best)
            {
                best = std::abs (a[(std::size_t) r][(std::size_t) col]);
                pivot = r;
            }
        if (! (best > 1.0e-12))
            return false;
        if (pivot != col)
        {
            std::swap (a[(std::size_t) pivot], a[(std::size_t) col]);
            std::swap (b[(std::size_t) pivot], b[(std::size_t) col]);
        }
        const double inv = 1.0 / a[(std::size_t) col][(std::size_t) col];
        for (int r = col + 1; r < n; ++r)
        {
            const double factor = a[(std::size_t) r][(std::size_t) col] * inv;
            if (factor == 0.0)
                continue;
            for (int c = col; c < n; ++c)
                a[(std::size_t) r][(std::size_t) c] -= factor * a[(std::size_t) col][(std::size_t) c];
            b[(std::size_t) r] -= factor * b[(std::size_t) col];
        }
    }
    for (int r = n - 1; r >= 0; --r)
    {
        double s = b[(std::size_t) r];
        for (int c = r + 1; c < n; ++c)
            s -= a[(std::size_t) r][(std::size_t) c] * b[(std::size_t) c];
        b[(std::size_t) r] = s / a[(std::size_t) r][(std::size_t) r];
    }
    return true;
}

} // namespace zygote::eq::dsp
