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
    magnitude.assign ((std::size_t) (n / 2 + 1), 1.0);
    buffer.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) (n / 2 + 1), {});
    magnitudeOver.assign ((std::size_t) (m / 2 + 1), 1.0);
    bufferOver.assign ((std::size_t) m, 0.0);
    binsOver.assign ((std::size_t) (m / 2 + 1), {});
    corrected.assign ((std::size_t) (m / 2 + 1), 1.0);
    gridPosition.assign ((std::size_t) (m / 2 + 1), 0.0);
    bestIr.assign ((std::size_t) n, 0.0);
}

void FirDesigner::sampleMagnitude (const EqDesign& design, double fs, int points, double* out) noexcept
{
    for (int k = 0; k <= points / 2; ++k)
    {
        // DC and Nyquist are evaluated just inside the band (high-pass zeros make DC exactly 0).
        const double f = std::clamp ((double) k * fs / (double) points, 1.0e-3, 0.5 * fs * (1.0 - 1.0e-9));
        out[k] = std::sqrt (design.magnitudeSquared (BiquadCoefficients::sinHalfSquared (kTwoPi * f / fs)));
    }
}

void FirDesigner::designLinear (const EqDesign& design, double fs, double* ir) noexcept
{
    sampleMagnitude (design, fs, n, magnitude.data());
    for (int k = 0; k <= n / 2; ++k)
        bins[(std::size_t) k] = { (k % 2 == 0 ? 1.0 : -1.0) * magnitude[(std::size_t) k], 0.0 }; // delay N/2
    fft->inverse (bins.data(), ir);
}

void FirDesigner::designLinearWindowed (const EqDesign& design, double fs, double taper, double* ir) noexcept
{
    sampleMagnitude (design, fs, m, magnitudeOver.data());
    designLinearWindowedFromGrid (magnitudeOver.data(), taper, ir);
}

void FirDesigner::designLinearWindowedFromGrid (const double* grid, double taper, double* ir) noexcept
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

double FirDesigner::designLinearCorrected (const EqDesign& design, double fs, double taper, const double* centresHz, int numCentres,
                                          double* ir) noexcept
{
    constexpr int kMaxCentres = 64;
    sampleMagnitude (design, fs, m, magnitudeOver.data());
    const int count = std::clamp (numCentres, 0, kMaxCentres);
    double target[kMaxCentres] {}, correction[kMaxCentres] {}, logF[kMaxCentres] {};
    int used = 0;
    for (int k = 0; k < count; ++k)
    {
        const double f = centresHz[k];
        if (! (f > 0.0) || f >= 0.45 * fs)
            continue; // near Nyquist the window is not the limit
        const double mag = std::sqrt (design.magnitudeSquared (BiquadCoefficients::sinHalfSquared (kTwoPi * f / fs)));
        target[used] = 20.0 * std::log10 (std::max (mag, 1.0e-6));
        logF[used] = std::log2 (f);
        ++used;
    }
    // Grid position of every bin on the centres (segment index and fraction), computed once.
    for (int b = 0; b <= m / 2; ++b)
    {
        double pos = 0.0;
        if (used > 1 && b > 0)
        {
            const double lf = std::log2 ((double) b * fs / (double) m);
            if (lf >= logF[used - 1])
                pos = (double) (used - 1);
            else if (lf > logF[0])
            {
                int j = 0;
                while (j + 1 < used && logF[j + 1] < lf)
                    ++j;
                pos = (double) j + (lf - logF[j]) / (logF[j + 1] - logF[j]);
            }
        }
        gridPosition[(std::size_t) b] = pos;
    }
    // Damped fixed-point iteration that never accepts a worse result: the first pass is the plain design
    // (no correction); a pass that does not beat the best so far is undone and the step halved.
    double bestWorst = 1.0e9, step = 0.7;
    double bestCorrection[kMaxCentres] {}, bestErrors[kMaxCentres] {};
    for (int it = 0; it <= kCorrectionIterations; ++it)
    {
        // Correction curve: piecewise linear in dB over log2 f through the centres, constant beyond the ends.
        for (int b = 0; b <= m / 2; ++b)
        {
            double c = 0.0;
            if (used == 1)
                c = correction[0];
            else if (used > 1)
            {
                const double pos = gridPosition[(std::size_t) b];
                const int j = std::min ((int) pos, used - 1);
                const double t = pos - (double) j;
                c = j + 1 < used ? correction[j] + t * (correction[j + 1] - correction[j]) : correction[j];
            }
            corrected[(std::size_t) b] = magnitudeOver[(std::size_t) b] * std::pow (10.0, c / 20.0);
        }
        designLinearWindowedFromGrid (corrected.data(), taper, ir);
        double worst = 0.0, errors[kMaxCentres] {};
        for (int k = 0; k < used; ++k)
        {
            const double a = std::abs (symmetricAmplitude (ir, n, std::exp2 (logF[k]), fs));
            errors[k] = target[k] - 20.0 * std::log10 (std::max (a, 1.0e-9));
            worst = std::max (worst, std::abs (errors[k]));
        }
        if (worst < bestWorst)
        {
            bestWorst = worst;
            std::copy (ir, ir + n, bestIr.begin());
            std::copy (correction, correction + used, bestCorrection);
            std::copy (errors, errors + used, bestErrors);
        }
        else
            step *= 0.5;
        if (bestWorst < 0.01 || step < 0.02)
            break;
        for (int k = 0; k < used; ++k)
            correction[k] = std::clamp (bestCorrection[k] + step * bestErrors[k], -kMaxCorrectionDb, kMaxCorrectionDb);
    }
    std::copy (bestIr.begin(), bestIr.begin() + n, ir);
    return bestWorst;
}

double FirDesigner::designNaturalCorrected (const std::complex<double>* grid, const EqDesign& design, double fs, int delay, double taper,
                                            const double* centresHz, int numCentres, double* ir) noexcept
{
    constexpr int kMaxCentres = 64;
    if (correctedComplex.size() < (std::size_t) (m / 2 + 1))
        correctedComplex.resize ((std::size_t) (m / 2 + 1));
    const int count = std::clamp (numCentres, 0, kMaxCentres);
    double target[kMaxCentres] {}, correction[kMaxCentres] {}, logF[kMaxCentres] {};
    int used = 0;
    for (int k = 0; k < count; ++k)
    {
        const double f = centresHz[k];
        if (! (f > 0.0) || f >= 0.45 * fs)
            continue;
        target[used] = std::max (design.naturalMagnitudeDb (f, fs), -120.0); // the bands as designed, analog pass filters
        logF[used] = std::log2 (f);
        ++used;
    }
    for (int b = 0; b <= m / 2; ++b)
    {
        double pos = 0.0;
        if (used > 1 && b > 0)
        {
            const double lf = std::log2 ((double) b * fs / (double) m);
            if (lf >= logF[used - 1])
                pos = (double) (used - 1);
            else if (lf > logF[0])
            {
                int j = 0;
                while (j + 1 < used && logF[j + 1] < lf)
                    ++j;
                pos = (double) j + (lf - logF[j]) / (logF[j + 1] - logF[j]);
            }
        }
        gridPosition[(std::size_t) b] = pos;
    }
    double bestWorst = 1.0e9, step = 0.7;
    double bestCorrection[kMaxCentres] {}, bestErrors[kMaxCentres] {};
    for (int it = 0; it <= kCorrectionIterations; ++it)
    {
        for (int b = 0; b <= m / 2; ++b)
        {
            double c = 0.0;
            if (used == 1)
                c = correction[0];
            else if (used > 1)
            {
                const double pos = gridPosition[(std::size_t) b];
                const int j = std::min ((int) pos, used - 1);
                const double t = pos - (double) j;
                c = j + 1 < used ? correction[j] + t * (correction[j + 1] - correction[j]) : correction[j];
            }
            correctedComplex[(std::size_t) b] = grid[b] * std::pow (10.0, c / 20.0);
        }
        designFromComplexGrid (correctedComplex.data(), delay, taper, ir);
        double worst = 0.0, errors[kMaxCentres] {};
        for (int k = 0; k < used; ++k)
        {
            const double a = magnitudeAt (ir, n, std::exp2 (logF[k]), fs);
            errors[k] = target[k] - 20.0 * std::log10 (std::max (a, 1.0e-9));
            worst = std::max (worst, std::abs (errors[k]));
        }
        if (worst < bestWorst)
        {
            bestWorst = worst;
            std::copy (ir, ir + n, bestIr.begin());
            std::copy (correction, correction + used, bestCorrection);
            std::copy (errors, errors + used, bestErrors);
        }
        else
            step *= 0.5;
        if (bestWorst < 0.01 || step < 0.02)
            break;
        for (int k = 0; k < used; ++k)
            correction[k] = std::clamp (bestCorrection[k] + step * bestErrors[k], -kMaxCorrectionDb, kMaxCorrectionDb);
    }
    std::copy (bestIr.begin(), bestIr.begin() + n, ir);
    return bestWorst;
}

void FirDesigner::designMixed (const EqDesign& design, double fs, double alpha, int delay, double* ir) noexcept
{
    sampleMagnitude (design, fs, n, magnitude.data());
    const double a = clamp01 (alpha);
    // Real cepstrum of the magnitude.
    for (int k = 0; k <= n / 2; ++k)
        bins[(std::size_t) k] = { std::log (std::max (magnitude[(std::size_t) k], 1.0e-12)), 0.0 };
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
