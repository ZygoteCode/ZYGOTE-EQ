#pragma once

namespace zygote::eq::dsp
{
/** Per-sample work of the dynamic faders over every band at once (structure of arrays, 32 slots so four
    bands share one AVX2 register; unused slots hold zeros and stay at zero):
      detector bank  y = b0 v + s1;  s1 = (b1 v - a1 y) + s2;  s2 = b2 v - a2 y;
                     env = y^2 + aEnv (env - y^2);  slow = y^2 + aSlow (slow - y^2)
      audio, per lane: the SVF band-pass of DynamicFaders, delta = sum_k (kNow_k + kStep_k) bp_k summed in
                     four partial sums (band k into sum k mod 4, increasing k) reduced as (p0 + p1) + (p2 + p3),
                     then kNow += kStep.
    The scalar and AVX2 kernels perform the same operations in the same order: identical results. */
struct alignas (32) DynamicBank
{
    static constexpr int kSlots = 32;
    double b0[kSlots] {}, b1[kSlots] {}, b2[kSlots] {}, a1[kSlots] {}, a2[kSlots] {};
    double s1[kSlots] {}, s2[kSlots] {}, aEnv[kSlots] {}, env[kSlots] {}, slow[kSlots] {};
    double c1[kSlots] {}, c2[kSlots] {}, c3[kSlots] {}, m0[kSlots] {}, m1[kSlots] {}, m2[kSlots] {};
    double kNow[kSlots] {}, kStep[kSlots] {};
    double t1[2][kSlots] {}, t2[2][kSlots] {};
};

using DynamicKernel = void (*) (DynamicBank& bank, int groups, double aSlow, double det, double* lanes, int numLanes) noexcept;

void dynamicKernelScalar (DynamicBank& bank, int groups, double aSlow, double det, double* lanes, int numLanes) noexcept;
/** Only valid where simd::hasAvx2() is true. */
void dynamicKernelAvx2 (DynamicBank& bank, int groups, double aSlow, double det, double* lanes, int numLanes) noexcept;

} // namespace zygote::eq::dsp
