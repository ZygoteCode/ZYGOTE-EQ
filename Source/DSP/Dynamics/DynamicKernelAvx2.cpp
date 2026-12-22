// Compiled with AVX2 enabled; called only where simd::hasAvx2() is true.
#include "DSP/Dynamics/DynamicKernel.h"

#if defined(_M_X64) || defined(__x86_64__)
    #include <immintrin.h>

namespace zygote::eq::dsp
{
void dynamicKernelAvx2 (DynamicBank& k, int groups, double aSlow, double det, double* lanes, int numLanes) noexcept
{
    const __m256d v = _mm256_set1_pd (det), slowA = _mm256_set1_pd (aSlow);
    for (int g = 0; g < groups; ++g)
    {
        const int i = 4 * g;
        const __m256d y = _mm256_add_pd (_mm256_mul_pd (_mm256_load_pd (k.b0 + i), v), _mm256_load_pd (k.s1 + i));
        const __m256d d1 = _mm256_sub_pd (_mm256_mul_pd (_mm256_load_pd (k.b1 + i), v), _mm256_mul_pd (_mm256_load_pd (k.a1 + i), y));
        _mm256_store_pd (k.s1 + i, _mm256_add_pd (d1, _mm256_load_pd (k.s2 + i)));
        _mm256_store_pd (k.s2 + i, _mm256_sub_pd (_mm256_mul_pd (_mm256_load_pd (k.b2 + i), v), _mm256_mul_pd (_mm256_load_pd (k.a2 + i), y)));
        const __m256d p = _mm256_mul_pd (y, y);
        const __m256d e = _mm256_sub_pd (_mm256_load_pd (k.env + i), p), s = _mm256_sub_pd (_mm256_load_pd (k.slow + i), p);
        _mm256_store_pd (k.env + i, _mm256_add_pd (p, _mm256_mul_pd (_mm256_load_pd (k.aEnv + i), e)));
        _mm256_store_pd (k.slow + i, _mm256_add_pd (p, _mm256_mul_pd (slowA, s)));
    }
    const __m256d two = _mm256_set1_pd (2.0);
    for (int lane = 0; lane < numLanes && lane < 2; ++lane)
    {
        const double xs = lanes[lane];
        const __m256d x = _mm256_set1_pd (xs);
        __m256d acc = _mm256_setzero_pd();
        double* t1p = k.t1[lane];
        double* t2p = k.t2[lane];
        for (int g = 0; g < groups; ++g)
        {
            const int i = 4 * g;
            const __m256d t1 = _mm256_load_pd (t1p + i), t2 = _mm256_load_pd (t2p + i);
            const __m256d c2 = _mm256_load_pd (k.c2 + i);
            const __m256d v3 = _mm256_sub_pd (x, t2);
            const __m256d v1 = _mm256_add_pd (_mm256_mul_pd (_mm256_load_pd (k.c1 + i), t1), _mm256_mul_pd (c2, v3));
            const __m256d v2 = _mm256_add_pd (_mm256_add_pd (t2, _mm256_mul_pd (c2, t1)), _mm256_mul_pd (_mm256_load_pd (k.c3 + i), v3));
            _mm256_store_pd (t1p + i, _mm256_sub_pd (_mm256_mul_pd (two, v1), t1));
            _mm256_store_pd (t2p + i, _mm256_sub_pd (_mm256_mul_pd (two, v2), t2));
            const __m256d bp = _mm256_add_pd (_mm256_add_pd (_mm256_mul_pd (_mm256_load_pd (k.m0 + i), x), _mm256_mul_pd (_mm256_load_pd (k.m1 + i), v1)),
                                              _mm256_mul_pd (_mm256_load_pd (k.m2 + i), v2));
            const __m256d gain = _mm256_add_pd (_mm256_load_pd (k.kNow + i), _mm256_load_pd (k.kStep + i));
            acc = _mm256_add_pd (acc, _mm256_mul_pd (gain, bp));
        }
        alignas (32) double part[4];
        _mm256_store_pd (part, acc);
        const double delta = (part[0] + part[1]) + (part[2] + part[3]);
        lanes[lane] = xs + delta;
    }
    for (int g = 0; g < groups; ++g)
    {
        const int i = 4 * g;
        _mm256_store_pd (k.kNow + i, _mm256_add_pd (_mm256_load_pd (k.kNow + i), _mm256_load_pd (k.kStep + i)));
    }
}

} // namespace zygote::eq::dsp
#endif
