#include "DSP/Core/Fft.h"

#include "DSP/Core/MathUtils.h"

#include <cassert>
#include <utility>

namespace zygote::eq::dsp
{
Fft::Fft (int order) : log2n (std::max (0, order)), n (1 << std::max (0, order))
{
    twiddles.resize ((std::size_t) std::max (1, n / 2));
    for (int k = 0; k < n / 2; ++k)
    {
        const double phase = -kTwoPi * (double) k / (double) n;
        twiddles[(std::size_t) k] = { std::cos (phase), std::sin (phase) };
    }
    reversed.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < log2n; ++b)
            r |= ((i >> b) & 1) << (log2n - 1 - b);
        reversed[(std::size_t) i] = r;
    }
}

void Fft::forward (std::complex<double>* data) const noexcept
{
    transform (data, false);
}

void Fft::inverse (std::complex<double>* data) const noexcept
{
    transform (data, true);
    const double scale = 1.0 / (double) n;
    for (int i = 0; i < n; ++i)
        data[i] *= scale;
}

void Fft::transform (std::complex<double>* data, bool inverseDirection) const noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const int j = reversed[(std::size_t) i];
        if (j > i)
            std::swap (data[i], data[j]);
    }

    for (int length = 2; length <= n; length <<= 1)
    {
        const int halfLength = length >> 1;
        const int stride = n / length;
        for (int start = 0; start < n; start += length)
        {
            for (int k = 0; k < halfLength; ++k)
            {
                auto w = twiddles[(std::size_t) (k * stride)];
                if (inverseDirection)
                    w = std::conj (w);
                const auto a = data[start + k];
                const auto b = data[start + k + halfLength] * w;
                data[start + k] = a + b;
                data[start + k + halfLength] = a - b;
            }
        }
    }
}

//==================================================================================================
RealFft::RealFft (int order) : n (1 << std::max (1, order)), half (std::max (1, order) - 1)
{
    work.resize ((std::size_t) (n / 2));
    w.resize ((std::size_t) (n / 2 + 1));
    for (int k = 0; k <= n / 2; ++k)
    {
        const double phase = -kTwoPi * (double) k / (double) n;
        w[(std::size_t) k] = { std::cos (phase), std::sin (phase) };
    }
}

void RealFft::forward (const double* input, std::complex<double>* bins) noexcept
{
    const int m = n / 2;
    for (int i = 0; i < m; ++i)
        work[(std::size_t) i] = { input[2 * i], input[2 * i + 1] };
    half.forward (work.data());

    // E[k] = (Z[k] + conj Z[m-k]) / 2,  O[k] = (Z[k] - conj Z[m-k]) / 2i,  X[k] = E[k] + w^k O[k]
    for (int k = 0; k <= m; ++k)
    {
        const auto zk  = work[(std::size_t) (k % m)];
        const auto zmk = std::conj (work[(std::size_t) ((m - k) % m)]);
        const auto e = 0.5 * (zk + zmk);
        const auto o = std::complex<double> (0.0, -0.5) * (zk - zmk);
        bins[k] = e + w[(std::size_t) k] * o;
    }
}

void RealFft::inverse (const std::complex<double>* bins, double* output) noexcept
{
    const int m = n / 2;
    // E[k] = (X[k] + conj X[m-k]) / 2,  O[k] = (X[k] - conj X[m-k]) w^-k / 2,  Z[k] = E[k] + i O[k]
    for (int k = 0; k < m; ++k)
    {
        auto xk = bins[k];
        auto xmk = bins[m - k];
        if (k == 0)
        {
            xk = { xk.real(), 0.0 };
            xmk = { xmk.real(), 0.0 };
        }
        const auto c = std::conj (xmk);
        const auto e = 0.5 * (xk + c);
        const auto o = 0.5 * (xk - c) * std::conj (w[(std::size_t) k]);
        work[(std::size_t) k] = e + std::complex<double> (0.0, 1.0) * o;
    }
    half.inverse (work.data());
    for (int i = 0; i < m; ++i)
    {
        output[2 * i] = work[(std::size_t) i].real();
        output[2 * i + 1] = work[(std::size_t) i].imag();
    }
}

} // namespace zygote::eq::dsp
