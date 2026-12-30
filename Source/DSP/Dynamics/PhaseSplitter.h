#pragma once

#include "DSP/Character/Saturator.h"

#include <array>

namespace zygote::eq::dsp
{
/** Two copies of a signal, 90 degrees apart at every frequency from about 15 Hz to 15 Hz below half the rate: the real
    and the imaginary part of its analytic signal (docs/MATHEMATICAL_MODEL.md section 9.1).

    The level detectors of the dynamic bands work on this pair. For a tone, re^2 + im^2 is its squared amplitude at every
    instant, through any filter applied to both, so the detected level has no ripple at twice the frequency that would have
    to be smoothed away: a detector can follow the sound within a cycle or two without distorting it.

    Structure: the elliptic half-band filter 1/2 [A0(z^2) + z^-1 A1(z^2)] shifted by a quarter of the rate (z^2 -> -z^2). Its
    two all-pass chains, each of cells (c - z^-2) / (1 - c z^-2), are the two outputs; the stop band of the half-band is the
    suppression of the mirrored frequencies (50 dB: the level of a tone ripples by less than 0.03 dB). */
class PhaseSplitter
{
public:
    void prepare (double sampleRate) noexcept
    {
        const double transition = std::clamp (30.0 / sampleRate, 1.0e-4, 0.4);
        int count = 6;
        while (count < HalfBandDesign::kMaxCoefficients && HalfBandDesign::attenuationDb (count, transition) < 50.0)
            count += 2;
        design = HalfBandDesign::make (count, transition);
        reset();
    }
    void reset() noexcept
    {
        cells.fill ({});
        delayed = 0.0;
    }
    /** Writes the pair into frame[0] and frame[1], the next one `stride` further. */
    void process (const double* in, double* frames, int stride, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            double a = in[i], b = delayed; // the second chain runs one sample behind
            delayed = in[i];
            for (int k = 0; k < design.count; k += 2)
                a = step (cells[(std::size_t) k], design.coef[(std::size_t) k], a);
            for (int k = 1; k < design.count; k += 2)
                b = step (cells[(std::size_t) k], design.coef[(std::size_t) k], b);
            frames[i * stride] = a;
            frames[i * stride + 1] = b;
        }
    }

private:
    struct Cell
    {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    };
    static double step (Cell& s, double c, double x) noexcept
    {
        const double y = c * (x + s.y2) - s.x2;
        s.x2 = s.x1;
        s.x1 = x;
        s.y2 = s.y1;
        s.y1 = y;
        return y;
    }

    HalfBandDesign design;
    std::array<Cell, HalfBandDesign::kMaxCoefficients> cells {};
    double delayed = 0.0;
};

} // namespace zygote::eq::dsp
