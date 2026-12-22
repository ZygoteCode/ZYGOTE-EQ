#pragma once

#include <complex>

namespace zygote::eq::dsp::simd
{
/** Dot product of two double arrays, n a multiple of 8, with eight partial sums: partial sum k
    accumulates the products of the indices i = k (mod 8) in increasing order (one multiply, then one
    add, never fused), and the result is ((p0 + p2 + p4 + p6 lanes ...) reduced in the fixed order of
    dotSse2. Every implementation below returns the same bits for the same input, so the choice of
    instruction set never changes the output of the plug-in. */
using DotFunction = double (*) (const double* a, const double* x, int n) noexcept;

double dotSse2 (const double* a, const double* x, int n) noexcept;
/** Only valid where hasAvx2() is true. */
double dotAvx2 (const double* a, const double* x, int n) noexcept;
/** Portable reference with the same summation order (also the fallback outside x86). */
double dotScalar (const double* a, const double* x, int n) noexcept;

/** Complex multiply-accumulate acc[k] += x[k] h[k], k < n, with the operations of std::complex<double>:
    re = xr hr - xi hi, im = xr hi + xi hr (separate multiplies and adds, never fused): every
    implementation returns the same bits. */
using CmacFunction = void (*) (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept;

void cmacScalar (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept;
void cmacSse2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept;
/** Only valid where hasAvx2() is true. */
void cmacAvx2 (std::complex<double>* acc, const std::complex<double>* x, const std::complex<double>* h, int n) noexcept;
CmacFunction bestCmac() noexcept;

/** AVX2 usable on this CPU and operating system (CPUID and XGETBV), and allowed. */
bool hasAvx2() noexcept;
/** Tests only: false makes every dispatcher choose the baseline implementation (identical bits). */
void setAvx2Allowed (bool allowed) noexcept;
/** The fastest identical implementation for this machine. */
DotFunction bestDot() noexcept;

} // namespace zygote::eq::dsp::simd
