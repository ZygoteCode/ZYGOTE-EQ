#pragma once

#include "DSP/Filters/Biquad.h"
#include "DSP/ZPBA/EqDesign.h"

#include <array>

namespace zygote::eq::dsp
{
/** Intelligent gain compensation (docs/MATHEMATICAL_MODEL.md, gain compensation section).

    Predicts the level change of the current equalizer curve on a spectrum and returns the opposite
    gain, so A/B comparisons and bypass are not biased by loudness:

        dL = 10 log10( sum_b w_b |H_b|^2 / sum_b w_b ),   compensation = -dL

    over the 31 one-third-octave bands from 20 Hz to 20 kHz, |H_b|^2 averaged at three points per band
    from the exact EqDesign response, and weights
      Curve mode:   w_b = W_b S_b, S_b = band power of a reference spectrum with density f^-1.5
                    (about -4.5 dB/octave) and a 60 Hz second-order high-pass (research proposal E);
      Program mode: w_b = W_b P_b, P_b = long-term power of the *input* in band b (one-third-octave
                    filter bank, 5 s averaging, frozen below -70 dBFS): it measures the actual
                    programme but only on the input side, so there is no feedback loop.
    W_b is the K-weighting power response at the band centre (loudness-oriented) or 1 (RMS).
    Deterministic: the result depends only on the design, the settings and the input history. */
class GainCompensator
{
public:
    enum class Mode : int
    {
        Off = 0,
        Curve,
        Program
    };

    static constexpr int kBands = 31;
    static constexpr int kPointsPerBand = 8;

    void prepare (double sampleRate);
    void reset() noexcept;
    /** Analysing the programme (Program mode): analyse() does work every sample. */
    [[nodiscard]] bool analysing() const noexcept { return mode == Mode::Program; }
    void setMode (Mode m, bool kWeighted) noexcept;

    /** Recomputes |H_b|^2 for a new design (cheap: 93 magnitude evaluations of the cascade). */
    void setDesign (const EqDesign& design) noexcept;

    /** Program mode: feeds the mono input (one sample). Cheap no-op in the other modes. */
    void analyse (double monoInput) noexcept;

    /** Gain to apply after the equalizer, dB (0 in Off mode). */
    [[nodiscard]] double compensationDb() const noexcept;
    [[nodiscard]] double predictedChangeDb() const noexcept;

private:
    double fs = 48000.0;
    Mode mode = Mode::Off;
    bool kWeighted = true;
    std::array<double, kBands> centre {}, reference {}, measured {}, calibration {};
    std::array<std::array<double, kPointsPerBand>, kBands> pointHz {}, pointK {}, pointH {};
    std::array<Biquad, kBands> bank {};
    double aMeasure = 0.0;
    int frozenCount = 0;
    double inputEnergy = 0.0, aInput = 0.0;
};

} // namespace zygote::eq::dsp
