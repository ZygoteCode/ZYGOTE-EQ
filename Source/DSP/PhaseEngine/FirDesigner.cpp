#include "DSP/PhaseEngine/FirDesigner.h"

namespace zygote::eq::dsp
{
void FirDesigner::prepare (int fftOrder)
{
    const int order = std::clamp (fftOrder, 8, 17);
    n = 1 << order;
    fft = std::make_unique<RealFft> (order);
    magnitude.assign ((std::size_t) (n / 2 + 1), 1.0);
    buffer.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) (n / 2 + 1), {});
}

void FirDesigner::sampleMagnitude (const EqDesign& design, double fs) noexcept
{
    for (int k = 0; k <= n / 2; ++k)
    {
        // DC and Nyquist are evaluated just inside the band (high-pass zeros make DC exactly 0).
        const double f = std::clamp ((double) k * fs / (double) n, 1.0e-3, 0.5 * fs * (1.0 - 1.0e-9));
        magnitude[(std::size_t) k] = std::pow (10.0, design.magnitudeDb (f, fs) / 20.0);
    }
}

void FirDesigner::designLinear (const EqDesign& design, double fs, double* ir) noexcept
{
    sampleMagnitude (design, fs);
    for (int k = 0; k <= n / 2; ++k)
        bins[(std::size_t) k] = { (k % 2 == 0 ? 1.0 : -1.0) * magnitude[(std::size_t) k], 0.0 }; // delay N/2
    fft->inverse (bins.data(), ir);
}

void FirDesigner::designMixed (const EqDesign& design, double fs, double alpha, int delay, double* ir) noexcept
{
    sampleMagnitude (design, fs);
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
