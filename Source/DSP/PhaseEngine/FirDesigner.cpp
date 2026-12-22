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
