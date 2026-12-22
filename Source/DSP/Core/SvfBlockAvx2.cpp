// Compiled with AVX2 enabled; called only where simd::hasAvx2() is true.
#include "DSP/Core/SvfBlock.h"

#if defined(_M_X64) || defined(__x86_64__)
    #include <immintrin.h>

namespace zygote::eq::dsp::simd
{
namespace
{
    /** Sections first .. first + count - 1 (count <= 4 W, first a multiple of four) on L lanes. Lane j of
        register w holds section 4 w + j and, at step t, works on sample t - (4 w + j). */
    template <int L, int W>
    void wavefront (const SvfCascade& c, int first, int count, const int* stateLane, const double* const* in, double* const* out,
                    int n) noexcept
    {
        const int groups = (count + 3) / 4;
        __m256d k1[W], k2[W], k3[W], m0[W], m1[W], m2[W], offset[W];
        __m256d s1[L][W], s2[L][W], y[L][W];
        for (int w = 0; w < W; ++w)
        {
            if (w < groups)
            {
                const double* g = c.coeffs + (first / 4 + w) * 24;
                k1[w] = _mm256_loadu_pd (g);
                k2[w] = _mm256_loadu_pd (g + 4);
                k3[w] = _mm256_loadu_pd (g + 8);
                m0[w] = _mm256_loadu_pd (g + 12);
                m1[w] = _mm256_loadu_pd (g + 16);
                m2[w] = _mm256_loadu_pd (g + 20);
            }
            else
                k1[w] = k2[w] = k3[w] = m0[w] = m1[w] = m2[w] = _mm256_setzero_pd();
            offset[w] = _mm256_setr_pd (4.0 * w, 4.0 * w + 1.0, 4.0 * w + 2.0, 4.0 * w + 3.0);
            for (int l = 0; l < L; ++l)
            {
                alignas (32) double a[4] = { 0.0, 0.0, 0.0, 0.0 }, b[4] = { 0.0, 0.0, 0.0, 0.0 };
                for (int j = 0; j < 4; ++j)
                    if (4 * w + j < count)
                    {
                        const int base = c.slot[first + 4 * w + j] * 4 + stateLane[l];
                        a[j] = c.states[base];
                        b[j] = c.states[base + 2];
                    }
                s1[l][w] = _mm256_load_pd (a);
                s2[l][w] = _mm256_load_pd (b);
                y[l][w] = _mm256_setzero_pd();
            }
        }

        const __m256d two = _mm256_set1_pd (2.0), zero = _mm256_setzero_pd(), length = _mm256_set1_pd ((double) n);
        const int last = count - 1, lastW = last / 4, lastJ = last % 4;
        const int steps = n + last;
        for (int t = 0; t < steps; ++t)
        {
            // Inputs: lane 0 of register 0 takes the next sample; every other lane takes what the lane
            // before it produced at the previous step.
            __m256d x[L][W];
            for (int l = 0; l < L; ++l)
            {
                const __m256d next = _mm256_set1_pd (t < n ? in[l][t] : 0.0);
                for (int w = 0; w < W; ++w)
                {
                    const __m256d shifted = _mm256_permute4x64_pd (y[l][w], _MM_SHUFFLE (2, 1, 0, 0));
                    const __m256d head = w == 0 ? next : _mm256_permute4x64_pd (y[l][w - 1], _MM_SHUFFLE (3, 3, 3, 3));
                    x[l][w] = _mm256_blend_pd (shifted, head, 0x1);
                }
            }
            // While the wavefront fills or drains, lanes outside the block keep their state.
            const bool full = t >= last && t < n;
            __m256d active[W];
            if (! full)
            {
                const __m256d tv = _mm256_set1_pd ((double) t);
                for (int w = 0; w < W; ++w)
                {
                    const __m256d sample = _mm256_sub_pd (tv, offset[w]);
                    active[w] = _mm256_and_pd (_mm256_cmp_pd (sample, zero, _CMP_GE_OQ), _mm256_cmp_pd (sample, length, _CMP_LT_OQ));
                }
            }
            for (int l = 0; l < L; ++l)
                for (int w = 0; w < W; ++w)
                {
                    if (w >= groups)
                        continue;
                    const __m256d v3 = _mm256_sub_pd (x[l][w], s2[l][w]);
                    const __m256d v1 = _mm256_add_pd (_mm256_mul_pd (k1[w], s1[l][w]), _mm256_mul_pd (k2[w], v3));
                    const __m256d v2 = _mm256_add_pd (_mm256_add_pd (s2[l][w], _mm256_mul_pd (k2[w], s1[l][w])), _mm256_mul_pd (k3[w], v3));
                    const __m256d n1 = _mm256_sub_pd (_mm256_mul_pd (two, v1), s1[l][w]);
                    const __m256d n2 = _mm256_sub_pd (_mm256_mul_pd (two, v2), s2[l][w]);
                    y[l][w] = _mm256_add_pd (_mm256_add_pd (_mm256_mul_pd (m0[w], x[l][w]), _mm256_mul_pd (m1[w], v1)),
                                             _mm256_mul_pd (m2[w], v2));
                    if (full)
                    {
                        s1[l][w] = n1;
                        s2[l][w] = n2;
                    }
                    else
                    {
                        s1[l][w] = _mm256_blendv_pd (s1[l][w], n1, active[w]);
                        s2[l][w] = _mm256_blendv_pd (s2[l][w], n2, active[w]);
                    }
                }
            if (t >= last)
                for (int l = 0; l < L; ++l)
                {
                    alignas (32) double o[4];
                    _mm256_store_pd (o, y[l][lastW]);
                    out[l][t - last] = o[lastJ];
                }
        }

        for (int w = 0; w < groups; ++w)
            for (int l = 0; l < L; ++l)
            {
                alignas (32) double a[4], b[4];
                _mm256_store_pd (a, s1[l][w]);
                _mm256_store_pd (b, s2[l][w]);
                for (int j = 0; j < 4; ++j)
                    if (4 * w + j < count)
                    {
                        const int base = c.slot[first + 4 * w + j] * 4 + stateLane[l];
                        c.states[base] = a[j];
                        c.states[base + 2] = b[j];
                    }
            }
    }

    template <int L, int W>
    void run (const SvfCascade& c, const int* stateLane, const double* const* in, double* const* out, int n) noexcept
    {
        for (int first = 0; first < c.count; first += 4 * W)
        {
            const int count = c.count - first < 4 * W ? c.count - first : 4 * W;
            wavefront<L, W> (c, first, count, stateLane, first == 0 ? in : out, out, n);
        }
    }
} // namespace

void svfBlockAvx2 (const SvfCascade& c, int lanes, int lane, const double* const* in, double* const* out, int n) noexcept
{
    if (n <= 0)
        return;
    if (c.count <= 0)
    {
        for (int l = 0; l < lanes; ++l)
            if (out[l] != in[l])
                for (int i = 0; i < n; ++i)
                    out[l][i] = in[l][i];
        return;
    }
    if (lanes == 2)
    {
        const int both[2] = { 0, 1 };
        run<2, 2> (c, both, in, out, n);
    }
    else
    {
        const int one[1] = { lane };
        run<1, 4> (c, one, in, out, n);
    }
}

} // namespace zygote::eq::dsp::simd
#endif
