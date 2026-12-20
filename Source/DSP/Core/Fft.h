#pragma once

#include <complex>
#include <vector>

namespace zygote::eq::dsp
{
/** In-place iterative radix-2 complex FFT of size N = 2^order (double precision).

    forward:  X[k] = sum_n x[n] exp(-2 pi i k n / N)          (unnormalised)
    inverse:  x[n] = (1/N) sum_k X[k] exp(+2 pi i k n / N)

    Twiddle factors and the bit-reversal permutation are computed once in the constructor (the
    only allocation); forward() and inverse() allocate nothing and may run on the audio thread.
    Written in-house so the DSP library has no third-party dependency; verified against a direct
    DFT by the test suite. */
class Fft
{
public:
    explicit Fft (int order);

    void forward (std::complex<double>* data) const noexcept;
    void inverse (std::complex<double>* data) const noexcept;

    [[nodiscard]] int size() const noexcept { return n; }
    [[nodiscard]] int order() const noexcept { return log2n; }

private:
    void transform (std::complex<double>* data, bool inverseDirection) const noexcept;

    int log2n = 0, n = 1;
    std::vector<std::complex<double>> twiddles; // exp(-2 pi i k / N), k < N/2
    std::vector<int> reversed;
};

/** Real-input FFT of size N = 2^order through one complex FFT of size N/2.

    forward: N real samples -> bins X[0..N/2] (N/2 + 1 complex values; the others follow from
             Hermitian symmetry). inverse: bins X[0..N/2] -> N real samples, scaled by 1/N, so
             inverse(forward(x)) = x. The imaginary parts of X[0] and X[N/2] are ignored by
             inverse(). */
class RealFft
{
public:
    explicit RealFft (int order);

    void forward (const double* input, std::complex<double>* bins) noexcept;
    void inverse (const std::complex<double>* bins, double* output) noexcept;

    [[nodiscard]] int size() const noexcept { return n; }
    [[nodiscard]] int numBins() const noexcept { return n / 2 + 1; }

private:
    int n = 2;
    Fft half;
    std::vector<std::complex<double>> work, w; // w[k] = exp(-2 pi i k / N), k <= N/2
};

} // namespace zygote::eq::dsp
