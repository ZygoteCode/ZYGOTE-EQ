#pragma once

#include "DSP/Filters/Biquad.h"

namespace zygote::eq::dsp
{
/** Second-order section designs (docs/FILTER_DESIGN.md section 2).

    The "bilinear" designs are the bilinear-transform formulas of R. Bristow-Johnson's Audio EQ
    Cookbook (frequency pre-warped at f0). Every design validates its inputs: frequencies are
    clamped to (0, 0.4999 fs], Q to [0.05, 100], gains to [-48, +48] dB; the returned section is
    always finite and stable (checked by the test suite over the whole parameter space). */
namespace design
{
    /** Peaking (bell) filter, gain at f0 = gainDb, bandwidth between the half-gain (dB/2)
        frequencies defined by Q (Cookbook convention). Boost and cut are exact reciprocals. */
    BiquadCoefficients peakingBilinear (double f0, double q, double gainDb, double fs) noexcept;

    /** Shelves with the Cookbook "Q" parameter (Q = 1/sqrt(2): no overshoot). */
    BiquadCoefficients lowShelfBilinear (double f0, double q, double gainDb, double fs) noexcept;
    BiquadCoefficients highShelfBilinear (double f0, double q, double gainDb, double fs) noexcept;

    BiquadCoefficients lowPass (double f0, double q, double fs) noexcept;
    BiquadCoefficients highPass (double f0, double q, double fs) noexcept;
    BiquadCoefficients bandPass (double f0, double q, double fs) noexcept;   // 0 dB peak gain
    BiquadCoefficients notch (double f0, double q, double fs) noexcept;

    /** First-order sections (b2 = a2 = 0) for odd Butterworth orders. */
    BiquadCoefficients lowPassFirstOrder (double f0, double fs) noexcept;
    BiquadCoefficients highPassFirstOrder (double f0, double fs) noexcept;

    /** Q of the analog Butterworth section k (0-based) of an order-N filter: the poles sit at
        angles theta_k = pi (2k + 1) / (2N) and Q_k = 1 / (2 sin theta_k). For odd N the real pole
        is the extra first-order section and is not counted here (k < N/2). */
    double butterworthSectionQ (int order, int section) noexcept;

    /** Q of a constant-Q band whose bandwidth is "octaves" wide: Q = sqrt(2^N) / (2^N - 1). */
    double qFromOctaves (double octaves) noexcept;
    double octavesFromQ (double q) noexcept;

    double clampFrequency (double f, double fs) noexcept;
} // namespace design

} // namespace zygote::eq::dsp
