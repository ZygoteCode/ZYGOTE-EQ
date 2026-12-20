#pragma once

#include "DSP/Filters/Biquad.h"

namespace zygote::eq::dsp
{
/** Trapezoidal (TPT) state-variable filter that realises ANY stable second-order section
    (docs/FILTER_DESIGN.md section 3.2).

    Structure (A. Simper / V. Zavalishin):
        v3 = x - s2,  v1 = c1 s1 + c2 v3,  v2 = s2 + c2 s1 + c3 v3,
        s1 = 2 v1 - s1,  s2 = 2 v2 - s2,  y = m0 x + m1 v1 + m2 v2
    with band output v1 = g (1 - z^-2) / D(z), low output v2 = g^2 (1 + z^-1)^2 / D(z),
    D(z) = (1 + g k + g^2) + 2 (g^2 - 1) z^-1 + (1 - g k + g^2) z^-2.

    Mapping from a normalised biquad (b0, b1, b2; 1, a1, a2), derived by matching D(z) and the
    numerator term by term:
        g^2 = (1 + a1 + a2) / (1 - a1 + a2),   g k = (1 + g^2)(1 - a2) / (1 + a2),
        d0 = 1 + g k + g^2,  m0 = (b0 - b1 + b2) d0 / 4,
        m2 = (b1 d0 - 2 (g^2 - 1) m0) / (2 g^2),  m1 = ((b0 - b2) d0 - 2 g k m0) / (2 g).
    Both sums are positive for every stable section, so g > 0 and k > 0.

    Why it replaces TDF-II in the audio path: the equalizer changes coefficients continuously
    (smoothing, adaptive bands). The transposed direct form can amplify its state when stable
    coefficient sets alternate (research note filter_design_and_phase.md: a pair growing 5.2x per
    step); the trapezoidal SVF state update is non-expansive for any g > 0, k >= 0, so parameter
    modulation cannot destabilise it. The magnitude/phase response is identical. */
struct SvfCoefficients
{
    double c1 = 0.5, c2 = 0.0, c3 = 0.0; // 1/(1 + g(g + k)), g c1, g c2
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double g = 1.0, k = 2.0;

    [[nodiscard]] static SvfCoefficients fromBiquad (const BiquadCoefficients& c) noexcept
    {
        SvfCoefficients s;
        const double sumA = 1.0 + c.a1 + c.a2, diffA = 1.0 - c.a1 + c.a2;
        if (! (sumA > 0.0) || ! (diffA > 0.0) || ! (1.0 + c.a2 > 0.0))
            return s; // not a stable section: identity (designs never produce this)
        const double g = std::sqrt (sumA / diffA);
        const double g2 = g * g;
        const double gk = (1.0 + g2) * (1.0 - c.a2) / (1.0 + c.a2);
        const double d0 = 1.0 + gk + g2;
        s.g = g;
        s.k = gk / g;
        s.m0 = (c.b0 - c.b1 + c.b2) * d0 * 0.25;
        s.m2 = (c.b1 * d0 - 2.0 * (g2 - 1.0) * s.m0) / (2.0 * g2);
        s.m1 = ((c.b0 - c.b2) * d0 - 2.0 * gk * s.m0) / (2.0 * g);
        s.c1 = 1.0 / d0;
        s.c2 = g * s.c1;
        s.c3 = g * s.c2;
        return s;
    }
};

class Svf
{
public:
    void setCoefficients (const SvfCoefficients& c) noexcept { k = c; }
    [[nodiscard]] const SvfCoefficients& coefficients() const noexcept { return k; }
    void reset() noexcept { s1 = s2 = 0.0; }

    double process (double x) noexcept
    {
        const double v3 = x - s2;
        const double v1 = k.c1 * s1 + k.c2 * v3;
        const double v2 = s2 + k.c2 * s1 + k.c3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return k.m0 * x + k.m1 * v1 + k.m2 * v2;
    }

    [[nodiscard]] double stateEnergy() const noexcept { return s1 * s1 + s2 * s2; }

private:
    SvfCoefficients k;
    double s1 = 0.0, s2 = 0.0;
};

} // namespace zygote::eq::dsp
