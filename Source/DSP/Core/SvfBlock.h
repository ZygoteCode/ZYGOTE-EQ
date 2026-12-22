#pragma once

namespace zygote::eq::dsp::simd
{
/** A cascade of SVF sections run over a block with the arithmetic of the equalizer's sections, bit for
    bit (separate multiplies and adds, never fused, in this order):

        v3 = x - s2;  v1 = c1 s1 + c2 v3;  v2 = (s2 + c2 s1) + c3 v3;
        s1 = 2 v1 - s1;  s2 = 2 v2 - s2;  x = (m0 x + m1 v1) + m2 v2.

    The AVX2 kernel schedules the cascade as a wavefront: four sections side by side in one register,
    each working one sample behind the previous one, so the serial dependency from section to section no
    longer sets the speed. Every section still receives the same inputs in the same order as in the
    per-sample loop, so the output and the final states are identical. */
struct SvfCascade
{
    /** Section j: coefficient c (0..5 = c1, c2, c3, m0, m1, m2) at coeffs[(j / 4) * 24 + c * 4 + j % 4]
        (groups of four, the last group padded with zeros). */
    const double* coeffs = nullptr;
    /** Section j, state lane l: s1 at states[slot[j] * 4 + l], s2 at states[slot[j] * 4 + 2 + l]. */
    double* states = nullptr;
    const int* slot = nullptr;
    int count = 0;
};

/** lanes == 2: state lanes 0 and 1 process in[0] and in[1]; lanes == 1: state lane `lane` processes in[0].
    Results go to out[] (in place allowed). */
using SvfBlockFunction = void (*) (const SvfCascade& cascade, int lanes, int lane, const double* const* in, double* const* out,
                                   int n) noexcept;

/** Reference: the per-sample loop. */
void svfBlockScalar (const SvfCascade& cascade, int lanes, int lane, const double* const* in, double* const* out, int n) noexcept;
/** Wavefront kernel; only valid where hasAvx2() is true. */
void svfBlockAvx2 (const SvfCascade& cascade, int lanes, int lane, const double* const* in, double* const* out, int n) noexcept;

} // namespace zygote::eq::dsp::simd
