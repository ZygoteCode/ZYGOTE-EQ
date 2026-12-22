#include "DSP/Core/SimdDot.h"

#include <atomic>

#if defined(_M_X64) || defined(__x86_64__)
    #define ZYGOTE_EQ_X86 1
    #include <emmintrin.h>
    #if defined(_MSC_VER)
        #include <intrin.h>
    #else
        #include <cpuid.h>
    #endif
#else
    #define ZYGOTE_EQ_X86 0
#endif

namespace zygote::eq::dsp::simd
{
double dotScalar (const double* a, const double* x, int n) noexcept
{
    // The eight partial sums of dotSse2 / dotAvx2, in the same order.
    double p[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    int i = 0;
    for (; i + 8 <= n; i += 8)
        for (int k = 0; k < 8; ++k)
        {
            const double product = a[i + k] * x[i + k]; // separate statement: never contracted into an FMA
            p[k] = p[k] + product;
        }
    // (s0 + s1) + (s2 + s3) per lane, s_j = lanes (2j, 2j + 1).
    const double lane0 = (p[0] + p[2]) + (p[4] + p[6]);
    const double lane1 = (p[1] + p[3]) + (p[5] + p[7]);
    double s = lane0 + lane1;
    for (; i < n; ++i)
        s += a[i] * x[i];
    return s;
}

void cmacScalar (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept
{
    for (int k = 0; k < n; ++k)
    {
        const double xr = x[k].real(), xi = x[k].imag(), hr = h[k].real(), hi = h[k].imag();
        const double a = xr * hr, b = xi * hi, c = xr * hi, d = xi * hr; // separate statements: no FMA
        const double re = a - b, im = c + d;
        acc[k] = { acc[k].real() + re, acc[k].imag() + im };
    }
}

#if ZYGOTE_EQ_X86
void cmacSse2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept
{
    auto* a = reinterpret_cast<double*> (acc);
    const auto* xv = reinterpret_cast<const double*> (x);
    const auto* hv = reinterpret_cast<const double*> (h);
    const __m128d signLow = _mm_set_pd (0.0, -0.0); // flips lane 0
    for (int k = 0; k < n; ++k)
    {
        const __m128d xk = _mm_loadu_pd (xv + 2 * k);              // xr, xi
        const __m128d hk = _mm_loadu_pd (hv + 2 * k);              // hr, hi
        const __m128d hr = _mm_unpacklo_pd (hk, hk);               // hr, hr
        const __m128d hi = _mm_unpackhi_pd (hk, hk);               // hi, hi
        const __m128d xs = _mm_shuffle_pd (xk, xk, 1);             // xi, xr
        const __m128d t1 = _mm_mul_pd (xk, hr);                    // xr hr, xi hr
        const __m128d t2 = _mm_xor_pd (_mm_mul_pd (xs, hi), signLow); // -(xi hi), xr hi
        // xr hr + (-(xi hi)) == xr hr - xi hi exactly; xi hr + xr hi == xr hi + xi hr (commutative).
        _mm_storeu_pd (a + 2 * k, _mm_add_pd (_mm_loadu_pd (a + 2 * k), _mm_add_pd (t1, t2)));
    }
}

double dotSse2 (const double* a, const double* x, int n) noexcept
{
    __m128d s0 = _mm_setzero_pd(), s1 = _mm_setzero_pd(), s2 = _mm_setzero_pd(), s3 = _mm_setzero_pd();
    int i = 0;
    for (; i + 8 <= n; i += 8)
    {
        s0 = _mm_add_pd (s0, _mm_mul_pd (_mm_loadu_pd (a + i), _mm_loadu_pd (x + i)));
        s1 = _mm_add_pd (s1, _mm_mul_pd (_mm_loadu_pd (a + i + 2), _mm_loadu_pd (x + i + 2)));
        s2 = _mm_add_pd (s2, _mm_mul_pd (_mm_loadu_pd (a + i + 4), _mm_loadu_pd (x + i + 4)));
        s3 = _mm_add_pd (s3, _mm_mul_pd (_mm_loadu_pd (a + i + 6), _mm_loadu_pd (x + i + 6)));
    }
    double lanes[2];
    _mm_storeu_pd (lanes, _mm_add_pd (_mm_add_pd (s0, s1), _mm_add_pd (s2, s3)));
    double s = lanes[0] + lanes[1];
    for (; i < n; ++i)
        s += a[i] * x[i];
    return s;
}

namespace
{
    std::atomic<bool> avx2Allowed { true };
}

void setAvx2Allowed (bool allowed) noexcept
{
    avx2Allowed.store (allowed);
}

bool hasAvx2() noexcept
{
    static const bool available = [] {
        int r[4] = { 0, 0, 0, 0 };
    #if defined(_MSC_VER)
        __cpuid (r, 0);
        if (r[0] < 7)
            return false;
        __cpuid (r, 1);
        const bool osxsave = (r[2] & (1 << 27)) != 0, avx = (r[2] & (1 << 28)) != 0;
        if (! osxsave || ! avx)
            return false;
        const unsigned long long xcr0 = _xgetbv (0);
        if ((xcr0 & 0x6) != 0x6)
            return false; // the OS does not save the YMM registers
        __cpuidex (r, 7, 0);
        return (r[1] & (1 << 5)) != 0;
    #else
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (! __get_cpuid (1, &a, &b, &c, &d))
            return false;
        if ((c & (1u << 27)) == 0 || (c & (1u << 28)) == 0)
            return false;
        unsigned lo = 0, hi = 0;
        __asm__ volatile ("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
        if ((lo & 0x6u) != 0x6u)
            return false;
        if (! __get_cpuid_count (7, 0, &a, &b, &c, &d))
            return false;
        (void) r;
        return (b & (1u << 5)) != 0;
    #endif
    }();
    return available && avx2Allowed.load (std::memory_order_relaxed);
}

DotFunction bestDot() noexcept
{
    return hasAvx2() ? &dotAvx2 : &dotSse2;
}

CmacFunction bestCmac() noexcept
{
    return hasAvx2() ? &cmacAvx2 : &cmacSse2;
}
#else
double dotSse2 (const double* a, const double* x, int n) noexcept
{
    return dotScalar (a, x, n);
}

double dotAvx2 (const double* a, const double* x, int n) noexcept
{
    return dotScalar (a, x, n);
}

bool hasAvx2() noexcept
{
    return false;
}

void setAvx2Allowed (bool) noexcept {}

DotFunction bestDot() noexcept
{
    return &dotScalar;
}

void cmacSse2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept
{
    cmacScalar (acc, x, h, n);
}

void cmacAvx2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept
{
    cmacScalar (acc, x, h, n);
}

CmacFunction bestCmac() noexcept
{
    return &cmacScalar;
}
#endif

} // namespace zygote::eq::dsp::simd
