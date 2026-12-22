#include "DSP/Dynamics/DynamicKernel.h"

namespace zygote::eq::dsp
{
void dynamicKernelScalar (DynamicBank& k, int groups, double aSlow, double v, double* lanes, int numLanes) noexcept
{
    const int n = 4 * groups;
    for (int i = 0; i < n; ++i)
    {
        // One operation per statement: never contracted into a fused multiply-add.
        const double q0 = k.b0[i] * v;
        const double y = q0 + k.s1[i];
        const double q1 = k.b1[i] * v, q2 = k.a1[i] * y;
        const double d1 = q1 - q2;
        const double q3 = k.b2[i] * v, q4 = k.a2[i] * y;
        k.s1[i] = d1 + k.s2[i];
        k.s2[i] = q3 - q4;
        const double p = y * y;
        const double e = k.env[i] - p, s = k.slow[i] - p;
        const double ea = k.aEnv[i] * e, sa = aSlow * s;
        k.env[i] = p + ea;
        k.slow[i] = p + sa;
    }
    for (int lane = 0; lane < numLanes && lane < 2; ++lane)
    {
        const double x = lanes[lane];
        double part[4] = { 0.0, 0.0, 0.0, 0.0 };
        for (int i = 0; i < n; ++i)
        {
            double& t1 = k.t1[lane][i];
            double& t2 = k.t2[lane][i];
            const double v3 = x - t2;
            const double r1 = k.c1[i] * t1, r2 = k.c2[i] * v3;
            const double v1 = r1 + r2;
            const double r3 = k.c2[i] * t1, r4 = k.c3[i] * v3;
            const double w = t2 + r3;
            const double v2 = w + r4;
            const double u1 = 2.0 * v1, u2 = 2.0 * v2;
            t1 = u1 - t1;
            t2 = u2 - t2;
            const double o0 = k.m0[i] * x, o1 = k.m1[i] * v1, o2 = k.m2[i] * v2;
            const double o01 = o0 + o1;
            const double bp = o01 + o2;
            const double g = k.kNow[i] + k.kStep[i];
            const double contribution = g * bp;
            part[i & 3] = part[i & 3] + contribution;
        }
        const double delta = (part[0] + part[1]) + (part[2] + part[3]);
        lanes[lane] = x + delta;
    }
    for (int i = 0; i < n; ++i)
        k.kNow[i] = k.kNow[i] + k.kStep[i];
}

} // namespace zygote::eq::dsp

#if ! (defined(_M_X64) || defined(__x86_64__))
namespace zygote::eq::dsp
{
void dynamicKernelAvx2 (DynamicBank& bank, int groups, double aSlow, double det, double* lanes, int numLanes) noexcept
{
    dynamicKernelScalar (bank, groups, aSlow, det, lanes, numLanes);
}
} // namespace zygote::eq::dsp
#endif
