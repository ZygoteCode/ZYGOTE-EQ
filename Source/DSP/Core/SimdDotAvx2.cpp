// Compiled with AVX2 enabled (see Source/DSP/CMakeLists.txt); called only where simd::hasAvx2().

#include "DSP/Core/SimdDot.h"

#if defined(_M_X64) || defined(__x86_64__)
    #include <immintrin.h>

namespace zygote::eq::dsp::simd
{
double dotAvx2 (const double* a, const double* x, int n) noexcept
{
    // acc0 lanes = partial sums 0, 1, 2, 3 (dotSse2's s0, s1); acc1 lanes = 4, 5, 6, 7 (s2, s3).
    // Separate multiply and add (no FMA), so every partial sum rounds exactly as in dotSse2.
    __m256d acc0 = _mm256_setzero_pd(), acc1 = _mm256_setzero_pd();
    int i = 0;
    for (; i + 8 <= n; i += 8)
    {
        const __m256d p0 = _mm256_mul_pd (_mm256_loadu_pd (a + i), _mm256_loadu_pd (x + i));
        const __m256d p1 = _mm256_mul_pd (_mm256_loadu_pd (a + i + 4), _mm256_loadu_pd (x + i + 4));
        acc0 = _mm256_add_pd (acc0, p0);
        acc1 = _mm256_add_pd (acc1, p1);
    }
    // (s0 + s1) and (s2 + s3) lane-wise, then their sum, then the two lanes: dotSse2's order.
    const __m128d s01 = _mm_add_pd (_mm256_castpd256_pd128 (acc0), _mm256_extractf128_pd (acc0, 1));
    const __m128d s23 = _mm_add_pd (_mm256_castpd256_pd128 (acc1), _mm256_extractf128_pd (acc1, 1));
    double lanes[2];
    _mm_storeu_pd (lanes, _mm_add_pd (s01, s23));
    double s = lanes[0] + lanes[1];
    for (; i < n; ++i)
        s += a[i] * x[i];
    return s;
}

void cmacAvx2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept
{
    auto* a = reinterpret_cast<double*> (acc);
    const auto* xv = reinterpret_cast<const double*> (x);
    const auto* hv = reinterpret_cast<const double*> (h);
    int k = 0;
    for (; k + 2 <= n; k += 2) // two complex values per register
    {
        const __m256d xk = _mm256_loadu_pd (xv + 2 * k);    // xr0 xi0 xr1 xi1
        const __m256d hk = _mm256_loadu_pd (hv + 2 * k);    // hr0 hi0 hr1 hi1
        const __m256d hr = _mm256_movedup_pd (hk);          // hr0 hr0 hr1 hr1
        const __m256d hi = _mm256_permute_pd (hk, 0xF);     // hi0 hi0 hi1 hi1
        const __m256d xs = _mm256_permute_pd (xk, 0x5);     // xi0 xr0 xi1 xr1
        const __m256d t1 = _mm256_mul_pd (xk, hr);          // xr hr, xi hr
        const __m256d t2 = _mm256_mul_pd (xs, hi);          // xi hi, xr hi
        // addsub: even lanes t1 - t2 (xr hr - xi hi), odd lanes t1 + t2 (xi hr + xr hi).
        _mm256_storeu_pd (a + 2 * k, _mm256_add_pd (_mm256_loadu_pd (a + 2 * k), _mm256_addsub_pd (t1, t2)));
    }
    if (k < n)
        cmacSse2 (acc + k, x + k, h + k, n - k);
}

} // namespace zygote::eq::dsp::simd
#endif
