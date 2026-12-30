#include "DSP/PhaseEngine/FirDesigner.h"

namespace zygote::eq::dsp
{
void FirDesigner::prepare (int fftOrder, int oversample)
{
    const int order = std::clamp (fftOrder, 8, 17);
    int extra = 0;
    while ((1 << extra) < std::max (1, oversample))
        ++extra;
    n = 1 << order;
    m = n << extra;
    fft = std::make_unique<RealFft> (order);
    fftOver = std::make_unique<RealFft> (order + extra);
    buffer.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) (n / 2 + 1), {});
    bufferOver.assign ((std::size_t) m, 0.0);
    binsOver.assign ((std::size_t) (m / 2 + 1), {});
    corrected.assign ((std::size_t) (m / 2 + 1), 1.0);
    gridPosition.assign ((std::size_t) (m / 2 + 1), 0.0);
    bestIr.assign ((std::size_t) n, 0.0);
}

void FirDesigner::designLinear (const double* magnitude, double* ir) noexcept
{
    for (int k = 0; k <= n / 2; ++k)
        bins[(std::size_t) k] = { (k % 2 == 0 ? 1.0 : -1.0) * magnitude[k], 0.0 }; // delay N/2
    fft->inverse (bins.data(), ir);
}

void FirDesigner::designLinearWindowed (const double* grid, double taper, double* ir) noexcept
{
    for (int k = 0; k <= m / 2; ++k)
        binsOver[(std::size_t) k] = { grid[k], 0.0 }; // zero phase
    fftOver->inverse (binsOver.data(), bufferOver.data());                  // h0[t] = h0[M - t]
    const double r = clamp01 (taper);
    const double half = 0.5 * n, taperLength = r * half;
    for (int i = 0; i < n; ++i)
    {
        const int t = i - n / 2;
        const double d = half - std::abs ((double) t); // distance from the nearer end of the window
        double w = 1.0;
        if (taperLength > 0.0 && d < taperLength)
            w = 0.5 - 0.5 * std::cos (kPi * std::max (d, 0.0) / taperLength);
        ir[i] = w * bufferOver[(std::size_t) ((t + m) % m)];
    }
}

void FirDesigner::designFromComplexGrid (const std::complex<double>* grid, int delay, double taper, double* ir) noexcept
{
    const int d = std::clamp (delay, 0, n - 1);
    for (int k = 0; k <= m / 2; ++k)
        binsOver[(std::size_t) k] = grid[k] * std::polar (1.0, -kTwoPi * (double) k * d / (double) m);
    fftOver->inverse (binsOver.data(), bufferOver.data());
    const int fadeIn = std::max (1, d / 2);
    const double tail = clamp01 (taper) * n;
    for (int t = 0; t < n; ++t)
    {
        double w = 1.0;
        if (t < fadeIn)
            w = 0.5 - 0.5 * std::cos (kPi * (t + 0.5) / fadeIn);
        const double fromEnd = (double) (n - 1 - t);
        if (tail > 0.0 && fromEnd < tail)
            w *= 0.5 - 0.5 * std::cos (kPi * fromEnd / tail);
        ir[t] = w * bufferOver[(std::size_t) t];
    }
}

double FirDesigner::magnitudeAt (const double* ir, int n, double f, double fs) noexcept
{
    const double w = kTwoPi * f / fs;
    const std::complex<double> step = std::polar (1.0, -w);
    std::complex<double> phasor (1.0, 0.0), acc (0.0, 0.0);
    for (int i = 0; i < n; ++i)
    {
        acc += ir[i] * phasor;
        phasor *= step;
        if ((i & 1023) == 1023)
            phasor = std::polar (1.0, -w * (double) (i + 1));
    }
    return std::abs (acc);
}

double FirDesigner::symmetricAmplitude (const double* ir, int n, double f, double fs) noexcept
{
    // A(w) = sum h[i] cos(w (i - n/2)), by a unit phasor renormalised every 1024 taps.
    const double w = kTwoPi * f / fs;
    const std::complex<double> step = std::polar (1.0, w);
    std::complex<double> phasor = std::polar (1.0, -w * (double) (n / 2));
    double acc = 0.0;
    for (int i = 0; i < n; ++i)
    {
        acc += ir[i] * phasor.real();
        phasor *= step;
        if ((i & 1023) == 1023)
            phasor = std::polar (1.0, w * (double) (i + 1 - n / 2));
    }
    return acc;
}

/** Position of every bin on the check points: segment index and fraction. */
void FirDesigner::placeOnGrid (double fs, const CheckPoint* points, int count) noexcept
{
    double logF[kMaxCheckPoints] {};
    for (int k = 0; k < count; ++k)
        logF[k] = std::log2 (points[k].hz);
    for (int b = 0, j = 0; b <= m / 2; ++b)
    {
        double pos = 0.0;
        if (count > 1 && b > 0)
        {
            const double lf = std::log2 ((double) b * fs / (double) m);
            if (lf >= logF[count - 1])
                pos = (double) (count - 1);
            else if (lf > logF[0])
            {
                while (j + 1 < count && logF[j + 1] < lf)
                    ++j;
                pos = (double) j + (lf - logF[j]) / (logF[j + 1] - logF[j]);
            }
        }
        gridPosition[(std::size_t) b] = pos;
    }
}

template <typename Design, typename Measure>
double FirDesigner::correct (double fs, const CheckPoint* points, int numPoints, double* ir, Design&& design, Measure&& measure) noexcept
{
    const int count = std::clamp (numPoints, 0, kMaxCheckPoints);
    double correction[kMaxCheckPoints] {};
    placeOnGrid (fs, points, count);
    // Damped fixed-point iteration that never accepts a worse result: the first pass is the plain design
    // (no correction); a pass that does not beat the best so far is undone and the step halved.
    double bestWorst = 1.0e9, step = 0.7;
    double bestCorrection[kMaxCheckPoints] {}, bestErrors[kMaxCheckPoints] {};
    for (int it = 0; it <= kCorrectionIterations; ++it)
    {
        design ([&] (int b) {
            if (count == 0 || it == 0)
                return 1.0;
            const double pos = gridPosition[(std::size_t) b];
            const int j = std::min ((int) pos, count - 1);
            const double t = pos - (double) j;
            const double c = j + 1 < count ? correction[j] + t * (correction[j + 1] - correction[j]) : correction[j];
            return c == 0.0 ? 1.0 : std::pow (10.0, c / 20.0);
        });
        double worst = 0.0, errors[kMaxCheckPoints] {};
        for (int k = 0; k < count; ++k)
        {
            if (points[k].held)
                continue;
            errors[k] = points[k].targetDb - 20.0 * std::log10 (std::max (measure (points[k].hz), 1.0e-9));
            worst = std::max (worst, std::abs (errors[k]));
        }
        if (worst < bestWorst)
        {
            bestWorst = worst;
            std::copy (ir, ir + n, bestIr.begin());
            std::copy (correction, correction + count, bestCorrection);
            std::copy (errors, errors + count, bestErrors);
        }
        else
            step *= 0.5;
        if (bestWorst < 0.02 || step < 0.02)
            break;
        for (int k = 0; k < count; ++k)
            correction[k] = std::clamp (bestCorrection[k] + step * bestErrors[k], -kMaxCorrectionDb, kMaxCorrectionDb);
    }
    std::copy (bestIr.begin(), bestIr.begin() + n, ir);
    return bestWorst;
}

double FirDesigner::designLinearCorrected (const double* grid, double fs, double taper, const CheckPoint* points, int numPoints, double* ir) noexcept
{
    return correct (
        fs, points, numPoints, ir,
        [&] (auto&& factor) {
            for (int b = 0; b <= m / 2; ++b)
                corrected[(std::size_t) b] = grid[b] * factor (b);
            designLinearWindowed (corrected.data(), taper, ir);
        },
        [&] (double hz) { return std::abs (symmetricAmplitude (ir, n, hz, fs)); });
}

double FirDesigner::designNaturalCorrected (const std::complex<double>* grid, double fs, int delay, double taper, const CheckPoint* points,
                                            int numPoints, double* ir) noexcept
{
    if (correctedComplex.size() < (std::size_t) (m / 2 + 1))
        correctedComplex.resize ((std::size_t) (m / 2 + 1)); // first use (service thread or prepare time)
    return correct (
        fs, points, numPoints, ir,
        [&] (auto&& factor) {
            for (int b = 0; b <= m / 2; ++b)
                correctedComplex[(std::size_t) b] = grid[b] * factor (b);
            designFromComplexGrid (correctedComplex.data(), delay, taper, ir);
        },
        [&] (double hz) { return magnitudeAt (ir, n, hz, fs); });
}

std::complex<double> FirDesigner::responseAt (const double* ir, int n, double f, double fs, double delay) noexcept
{
    const double w = kTwoPi * f / fs;
    const std::complex<double> step = std::polar (1.0, -w);
    std::complex<double> phasor = std::polar (1.0, w * delay), acc (0.0, 0.0);
    for (int i = 0; i < n; ++i)
    {
        acc += ir[i] * phasor;
        phasor *= step;
        if ((i & 1023) == 1023)
            phasor = std::polar (1.0, w * (delay - (double) (i + 1)));
    }
    return acc;
}

double FirDesigner::designElement (const std::complex<double>* grid, double fs, bool complex, int delay, double taper, const CheckPoint* points,
                                   const std::complex<double>* targets, int numPoints, double* ir) noexcept
{
    using C = std::complex<double>;
    if (complex && correctedComplex.size() < (std::size_t) (m / 2 + 1))
        correctedComplex.resize ((std::size_t) (m / 2 + 1)); // first use (service thread or prepare time)
    const int count = std::clamp (numPoints, 0, kMaxCheckPoints);
    placeOnGrid (fs, points, count);
    C correction[kMaxCheckPoints] {}, best[kMaxCheckPoints] {}, errors[kMaxCheckPoints] {}, bestErrors[kMaxCheckPoints] {};
    double bestWorst = 1.0e9, step = 0.9;
    for (int it = 0; it <= kCorrectionIterations; ++it)
    {
        for (int b = 0; b <= m / 2; ++b)
        {
            C c (0.0, 0.0);
            if (count > 0 && it > 0)
            {
                const double pos = gridPosition[(std::size_t) b];
                const int j = std::min ((int) pos, count - 1);
                const double t = pos - (double) j;
                c = j + 1 < count ? correction[j] + t * (correction[j + 1] - correction[j]) : correction[j];
            }
            if (complex)
                correctedComplex[(std::size_t) b] = grid[b] + c;
            else
                corrected[(std::size_t) b] = grid[b].real() + c.real();
        }
        if (complex)
            designFromComplexGrid (correctedComplex.data(), delay, taper, ir);
        else
            designLinearWindowed (corrected.data(), taper, ir);
        double worst = 0.0;
        for (int k = 0; k < count; ++k)
        {
            errors[k] = C (0.0, 0.0);
            if (points[k].held)
                continue;
            errors[k] = targets[k] - (complex ? responseAt (ir, n, points[k].hz, fs, delay) : C (symmetricAmplitude (ir, n, points[k].hz, fs), 0.0));
            worst = std::max (worst, std::abs (errors[k]));
        }
        if (worst < bestWorst)
        {
            bestWorst = worst;
            std::copy (ir, ir + n, bestIr.begin());
            std::copy (correction, correction + count, best);
            std::copy (errors, errors + count, bestErrors);
        }
        else
            step *= 0.5;
        if (bestWorst < 0.002 || step < 0.02)
            break;
        for (int k = 0; k < count; ++k)
            correction[k] = best[k] + step * bestErrors[k];
    }
    std::copy (bestIr.begin(), bestIr.begin() + n, ir);
    return bestWorst;
}

void FirDesigner::designMixed (const double* magnitude, double alpha, int delay, double* ir) noexcept
{
    const double a = clamp01 (alpha);
    // Real cepstrum of the magnitude.
    for (int k = 0; k <= n / 2; ++k)
        bins[(std::size_t) k] = { std::log (std::max (magnitude[k], 1.0e-12)), 0.0 };
    fft->inverse (bins.data(), buffer.data());
    // c_mix = (1 - a) c + a c_min, c_min = c folded onto non-negative quefrencies.
    for (int i = 1; i < n / 2; ++i)
    {
        const double c = buffer[(std::size_t) i], cNeg = buffer[(std::size_t) (n - i)];
        buffer[(std::size_t) i] = (1.0 - a) * c + a * (c + cNeg);
        buffer[(std::size_t) (n - i)] = (1.0 - a) * cNeg;
    }
    fft->forward (buffer.data(), bins.data());
    const double d = (double) std::clamp (delay, 0, n - 1);
    for (int k = 0; k <= n / 2; ++k)
    {
        const auto c = bins[(std::size_t) k];
        const double phase = c.imag() - kTwoPi * (double) k * d / (double) n;
        bins[(std::size_t) k] = std::polar (std::exp (c.real()), phase);
    }
    fft->inverse (bins.data(), ir);
}

} // namespace zygote::eq::dsp
