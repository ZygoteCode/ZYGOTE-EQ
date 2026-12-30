#include "DSP/Bands/EqDesign.h"

namespace zygote::eq::dsp
{
const char* bandShapeName (BandShape shape) noexcept
{
    switch (shape)
    {
        case BandShape::Bell:      return "Bell";
        case BandShape::LowShelf:  return "Low Shelf";
        case BandShape::HighShelf: return "High Shelf";
        case BandShape::LowCut:    return "Low Cut";
        case BandShape::HighCut:   return "High Cut";
        case BandShape::Notch:     return "Notch";
        case BandShape::BandPass:  return "Band Pass";
        case BandShape::Tilt:      return "Tilt";
        case BandShape::FlatTilt:  return "Flat Tilt";
        case BandShape::AllPass:   return "All Pass";
        case BandShape::Count:     break;
    }
    return "Bell";
}

const char* stereoModeName (StereoMode mode) noexcept
{
    switch (mode)
    {
        case StereoMode::Stereo: return "Stereo";
        case StereoMode::Mid:    return "Mid";
        case StereoMode::Side:   return "Side";
        case StereoMode::Left:   return "Left";
        case StereoMode::Right:  return "Right";
        case StereoMode::Count:  break;
    }
    return "Stereo";
}

const char* phaseModeName (PhaseMode mode) noexcept
{
    switch (mode)
    {
        case PhaseMode::Minimum: return "Zero Latency";
        case PhaseMode::Linear:  return "Linear Phase";
        case PhaseMode::Mixed:   return "Mixed Phase";
        case PhaseMode::Natural: return "Natural Phase";
        case PhaseMode::Count:   break;
    }
    return "Zero Latency";
}

const char* gainModelName (GainModel model) noexcept
{
    switch (model)
    {
        case GainModel::Sum:          return "Sum";
        case GainModel::Proportional: return "Proportional Q";
        case GainModel::Exact:        return "Exact";
        case GainModel::Count:        break;
    }
    return "Sum";
}

//==================================================================================================
namespace
{
    constexpr double kMaxFilterGainDb = 36.0;

    double powerDb (double p) noexcept { return 10.0 * std::log10 (std::max (p, 1.0e-30)); }

    double analogDb (const BandSettings& s, double gainDb, double q, double f) noexcept
    {
        if (gainDb == 0.0)
            return 0.0;
        std::array<AnalogSection, kMaxBandSections> a;
        const int n = analogBand (s.shape, s.slope, s.frequency, q, gainDb, a);
        double p = 1.0;
        for (int k = 0; k < n; ++k)
            p *= a[(std::size_t) k].magnitudeSquared (f / s.frequency);
        return powerDb (p);
    }

    /** The Exact model on one group of bands. */
    void solveGroup (const EqParameters& p, const int* index, int n, ResolvedBands& r) noexcept
    {
        constexpr double mu = 1.0e-3, step = 0.05;
        double target[kNumBands] {}, u[kNumBands] {}, drawn[kNumBands] {}, residual[kNumBands] {};
        static_assert (kNumBands <= 32);
        double own[kNumBands][kNumBands] {}, jacobian[kNumBands][kNumBands] {};
        for (int i = 0; i < n; ++i)
        {
            const auto b = (std::size_t) index[i];
            drawn[i] = u[i] = r.gainDb[b];
            target[i] = (p.bands[b].shape == BandShape::Bell ? 1.0 : 0.5) * r.gainDb[b];
        }
        auto evaluate = [&] (const double* gains, bool keep) {
            double cost = 0.0;
            for (int i = 0; i < n; ++i)
            {
                double sum = 0.0;
                for (int k = 0; k < n; ++k)
                {
                    const double v = analogDb (p.bands[(std::size_t) index[k]], gains[k], r.q[(std::size_t) index[k]], p.bands[(std::size_t) index[i]].frequency);
                    if (keep)
                        own[i][k] = v;
                    sum += v;
                }
                const double e = target[i] - sum, d = gains[i] - drawn[i];
                if (keep)
                    residual[i] = e;
                cost += e * e + mu * d * d;
            }
            return cost;
        };
        double cost = evaluate (u, true);
        double damping = 1.0e-6;
        for (int it = 0; it < 8 && cost > 1.0e-6; ++it)
        {
            for (int k = 0; k < n; ++k)
            {
                const double h = u[k] > 0.0 ? -step : step;
                for (int i = 0; i < n; ++i)
                    jacobian[i][k] = (analogDb (p.bands[(std::size_t) index[k]], u[k] + h, r.q[(std::size_t) index[k]],
                                                p.bands[(std::size_t) index[i]].frequency)
                                      - own[i][k])
                                     / h;
            }
            double a[kNumBands][kNumBands] {}, g[kNumBands] {};
            for (int j = 0; j < n; ++j)
            {
                for (int k = 0; k < n; ++k)
                    for (int i = 0; i < n; ++i)
                        a[j][k] += jacobian[i][j] * jacobian[i][k];
                for (int i = 0; i < n; ++i)
                    g[j] += jacobian[i][j] * residual[i];
                g[j] -= mu * (u[j] - drawn[j]);
                a[j][j] += mu;
            }
            bool improved = false;
            for (int attempt = 0; attempt < 5 && ! improved; ++attempt)
            {
                double m[kNumBands][kNumBands], d[kNumBands], trial[kNumBands];
                for (int j = 0; j < n; ++j)
                {
                    for (int k = 0; k < n; ++k)
                        m[j][k] = a[j][k];
                    m[j][j] += damping * a[j][j];
                    d[j] = g[j];
                }
                // Cholesky-free elimination: the matrix is symmetric positive definite (mu > 0).
                for (int c = 0; c < n; ++c)
                    for (int row = c + 1; row < n; ++row)
                    {
                        const double f = m[row][c] / m[c][c];
                        if (f == 0.0)
                            continue;
                        for (int k = c; k < n; ++k)
                            m[row][k] -= f * m[c][k];
                        d[row] -= f * d[c];
                    }
                for (int row = n - 1; row >= 0; --row)
                {
                    for (int k = row + 1; k < n; ++k)
                        d[row] -= m[row][k] * d[k];
                    d[row] /= m[row][row];
                }
                for (int j = 0; j < n; ++j)
                    trial[j] = std::clamp (u[j] + std::clamp (d[j], -12.0, 12.0), -kMaxFilterGainDb, kMaxFilterGainDb);
                const double c = evaluate (trial, false);
                if (c < cost)
                {
                    improved = true;
                    const double gained = cost - c;
                    std::copy (trial, trial + n, u);
                    cost = evaluate (u, true);
                    damping = std::max (1.0e-9, damping * 0.1);
                    if (gained < 1.0e-7)
                        it = 1000; // converged
                }
                else
                    damping = std::max (1.0e-3, damping * 30.0);
            }
            if (! improved)
                break;
        }
        for (int i = 0; i < n; ++i)
        {
            r.gainDb[(std::size_t) index[i]] = u[i];
            r.worstPointDb = std::max (r.worstPointDb, std::abs (residual[i]));
        }
    }
} // namespace

ResolvedBands resolveBands (const EqParameters& p) noexcept
{
    ResolvedBands r;
    const double scale = std::clamp (p.scale, 0.0, 2.0);
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto& s = p.bands[(std::size_t) b];
        const double g = shapeHasGain (s.shape) ? std::clamp (s.gainDb * scale, -2.0 * kMaxBandGainDb, 2.0 * kMaxBandGainDb) : 0.0;
        r.gainDb[(std::size_t) b] = g;
        const double q = std::clamp (s.q, kMinBandQ, maxQFor (s.shape));
        r.q[(std::size_t) b] = p.model == GainModel::Proportional && s.shape == BandShape::Bell ? proportionalQ (q, g) : q;
    }
    if (p.model != GainModel::Exact)
        return r;
    for (int mode = 0; mode < kNumStereoModes; ++mode)
    {
        int index[kNumBands] {}, n = 0;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto& s = p.bands[(std::size_t) b];
            if (s.active() && static_cast<int> (s.placement) == mode
                && (s.shape == BandShape::Bell || s.shape == BandShape::LowShelf || s.shape == BandShape::HighShelf))
                index[n++] = b;
        }
        if (n > 1)
            solveGroup (p, index, n, r);
    }
    return r;
}

EqDesign makeDesign (const EqParameters& p, double fs) noexcept
{
    EqDesign d;
    d.sampleRate = fs;
    d.resolved = resolveBands (p);
    for (int b = 0; b < kNumBands; ++b)
    {
        const auto& s = p.bands[(std::size_t) b];
        if (s.active())
            designBand (s, d.resolved.gainDb[(std::size_t) b], d.resolved.q[(std::size_t) b], fs, d.bands[(std::size_t) b]);
    }
    return d;
}

const EqDesign& DesignFollower::update (const EqParameters& p, double fs) noexcept
{
    design.sampleRate = fs;
    design.resolved = resolveBands (p);
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto b = (std::size_t) k;
        const auto& s = p.bands[b];
        const double g = design.resolved.gainDb[b], q = design.resolved.q[b];
        renewed[b] = madeRate != fs || ! sameStatic (made[b], s) || (s.active() && (madeGain[b] != g || madeQ[b] != q));
        if (! renewed[b])
            continue;
        made[b] = s;
        madeGain[b] = g;
        madeQ[b] = q;
        design.bands[b] = {};
        if (s.active())
            designBand (s, g, q, fs, design.bands[b]);
    }
    madeRate = fs;
    return design;
}

double EqDesign::bandMagnitudeDb (int band, double f, bool analog) const noexcept
{
    const auto& b = bands[(std::size_t) band];
    if (b.count == 0)
        return 0.0;
    return powerDb (analog ? b.analogPower (f) : b.digitalPower (BiquadCoefficients::sinHalfSquared (kTwoPi * f / sampleRate)));
}

double EqDesign::magnitudeDb (double f, StereoMode placement, bool analog) const noexcept
{
    const double s2 = BiquadCoefficients::sinHalfSquared (kTwoPi * f / sampleRate);
    double p = 1.0;
    for (const auto& b : bands)
        if (b.count > 0 && (b.placement == StereoMode::Stereo || b.placement == placement))
            p *= analog ? b.analogPower (f) : b.digitalPower (s2);
    return powerDb (p);
}

double EqDesign::stageMagnitude (double f, StereoMode placement, bool analog) const noexcept
{
    const double s2 = BiquadCoefficients::sinHalfSquared (kTwoPi * f / sampleRate);
    double p = 1.0;
    for (const auto& b : bands)
        if (b.count > 0 && b.placement == placement)
            p *= analog ? b.analogPower (f) : b.digitalPower (s2);
    return std::sqrt (p);
}

std::complex<double> EqDesign::stageAnalogResponse (double f, StereoMode placement) const noexcept
{
    std::complex<double> h (1.0, 0.0);
    for (const auto& b : bands)
        if (b.count > 0 && b.placement == placement)
            h *= b.analogResponse (f);
    return h;
}

std::complex<double> EqDesign::digitalResponse (double f, StereoMode placement) const noexcept
{
    const double w = kTwoPi * f / sampleRate;
    std::complex<double> h (1.0, 0.0);
    for (const auto& b : bands)
        if (b.count > 0 && (b.placement == StereoMode::Stereo || b.placement == placement))
            h *= b.digitalResponse (w);
    return h;
}

std::complex<double> EqDesign::analogResponse (double f, StereoMode placement) const noexcept
{
    std::complex<double> h (1.0, 0.0);
    for (const auto& b : bands)
        if (b.count > 0 && (b.placement == StereoMode::Stereo || b.placement == placement))
            h *= b.analogResponse (f);
    return h;
}

bool EqDesign::uses (StereoMode placement) const noexcept
{
    for (const auto& b : bands)
        if (b.count > 0 && b.placement == placement)
            return true;
    return false;
}

double EqDesign::programmePower (double f) const noexcept
{
    const double s2 = BiquadCoefficients::sinHalfSquared (kTwoPi * f / sampleRate);
    double both = 1.0, left = 1.0, right = 1.0;
    for (const auto& b : bands)
    {
        if (b.count == 0 || b.placement == StereoMode::Side)
            continue;
        const double p = b.digitalPower (s2);
        if (b.placement == StereoMode::Left)
            left *= p;
        else if (b.placement == StereoMode::Right)
            right *= p;
        else
            both *= p;
    }
    return both * 0.5 * (left + right);
}

double levelChangeDb (const EqDesign& design, const double* bandLevelsDb, const double* centresHz, int numBands) noexcept
{
    double num = 0.0, den = 0.0;
    for (int b = 0; b < numBands; ++b)
    {
        const double fc = centresHz[b];
        if (fc * std::exp2 (1.0 / 9.0) > 0.45 * design.sampleRate || ! (bandLevelsDb[b] > -150.0))
            continue;
        const double power = std::pow (10.0, bandLevelsDb[b] / 10.0);
        double h2 = 0.0;
        for (double k : { -1.0, 0.0, 1.0 })
            h2 += design.programmePower (fc * std::exp2 (k / 9.0)) / 3.0;
        num += power * h2;
        den += power;
    }
    return den > 0.0 ? 10.0 * std::log10 (std::max (num, 1.0e-300) / den) : 0.0;
}

} // namespace zygote::eq::dsp
