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

    /** Squared magnitude of the analog peaking prototype
            H(s) = (s^2 + s A/Q + 1) / (s^2 + s/(A Q) + 1),   A = 10^(gainDb/40),  s = j f/f0
        at the frequency ratio x = f / f0. Gain A^2 at x = 1, unity at DC and at infinity. */
    double analogPeakingMagnitudeSquared (double x, double q, double gainDb) noexcept;

    /** "Matched" peaking filter (docs/FILTER_DESIGN.md section 2.3). A Nyquist-matched variant of
        the matched second-order designs of M. Vicanek (2016):
          - poles: impulse-invariant mapping z = exp(s T) of the analog poles, as in Vicanek (exact pole
            frequency and damping, no frequency warping);
          - numerator: closed form chosen so that |H| equals the analog magnitude exactly at DC, at f0
            and at Nyquist (Vicanek's peaking design instead places the extremum at f0 and leaves the
            Nyquist gain free); consequence, measured: near Nyquist the maximum can sit below f0 (up to
            214 cents for Q 1 at 20 kHz / 44.1 kHz, 28 cents at 96 kHz) and exceed the nominal gain by
            up to 0.33 dB, while the gain at f0 stays exact;
          - cuts are designed as the exact inverse of the boost of equal size (H_cut = 1 / H_boost, as
            in the analog prototype), which keeps the numerator realisable near Nyquist.
        Unlike the bilinear design it does not squeeze bells towards Nyquist (measured: 15.8 kHz,
        Q 4.3, +12 dB at 48 kHz deviates 0.47 dB from the analog bell instead of 4.7 dB). If the
        closed form is not realisable (never observed on the validated grid) the bilinear design is
        returned. f0 is limited to 0.49 fs. */
    BiquadCoefficients peakingMatched (double f0, double q, double gainDb, double fs) noexcept;

    /** Shelves with the Cookbook "Q" parameter (Q = 1/sqrt(2): no overshoot). */
    BiquadCoefficients lowShelfBilinear (double f0, double q, double gainDb, double fs) noexcept;
    BiquadCoefficients highShelfBilinear (double f0, double q, double gainDb, double fs) noexcept;

    BiquadCoefficients lowPass (double f0, double q, double fs) noexcept;
    BiquadCoefficients highPass (double f0, double q, double fs) noexcept;
    BiquadCoefficients bandPass (double f0, double q, double fs) noexcept;   // 0 dB peak gain
/** Band-pass with the magnitude of the analog prototype matched at DC (0), f0 (1) and Nyquist, poles
    by impulse invariance: unlike the bilinear band-pass it does not collapse to zero at Nyquist, so it keeps
    its width near the top of the spectrum. The phase at f0 is close to, not exactly, zero. */
BiquadCoefficients bandPassMatched (double f0, double q, double fs) noexcept;
/** Band-pass with impulse-invariant poles, a zero at DC and a response of exactly 1 (0 dB, zero phase)
    at f0: the numerator is solved from the complex condition N(f0) = D(f0). In the parallel form
    x + (K - 1) BP(x) this gives exactly K at f0 for every K, with the poles of the analog prototype. */
BiquadCoefficients bandPassMatchedZeroPhase (double f0, double q, double fs) noexcept;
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
