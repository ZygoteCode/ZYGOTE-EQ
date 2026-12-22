#include "DSP/Core/SvfBlock.h"

namespace zygote::eq::dsp::simd
{
void svfBlockScalar (const SvfCascade& c, int lanes, int lane, const double* const* in, double* const* out, int n) noexcept
{
    for (int l = 0; l < lanes; ++l)
    {
        const int stateLane = lanes == 2 ? l : lane;
        for (int i = 0; i < n; ++i)
        {
            double x = in[l][i];
            for (int j = 0; j < c.count; ++j)
            {
                const double* k = c.coeffs + (j / 4) * 24 + (j % 4);
                double& s1 = c.states[c.slot[j] * 4 + stateLane];
                double& s2 = c.states[c.slot[j] * 4 + 2 + stateLane];
                // One operation per statement: never contracted into a fused multiply-add.
                const double v3 = x - s2;
                const double p1 = k[0] * s1, p2 = k[4] * v3;
                const double v1 = p1 + p2;
                const double p3 = k[4] * s1, p4 = k[8] * v3;
                const double a1 = s2 + p3;
                const double v2 = a1 + p4;
                const double d1 = 2.0 * v1, d2 = 2.0 * v2;
                s1 = d1 - s1;
                s2 = d2 - s2;
                const double q0 = k[12] * x, q1 = k[16] * v1, q2 = k[20] * v2;
                const double a2 = q0 + q1;
                x = a2 + q2;
            }
            out[l][i] = x;
        }
    }
}

} // namespace zygote::eq::dsp::simd

#if ! (defined(_M_X64) || defined(__x86_64__))
namespace zygote::eq::dsp::simd
{
void svfBlockAvx2 (const SvfCascade& c, int lanes, int lane, const double* const* in, double* const* out, int n) noexcept
{
    svfBlockScalar (c, lanes, lane, in, out, n);
}
} // namespace zygote::eq::dsp::simd
#endif
