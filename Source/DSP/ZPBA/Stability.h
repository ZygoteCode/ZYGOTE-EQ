#pragma once

#include "DSP/ZPBA/EqDesign.h"

#include <array>

namespace zygote::eq::dsp
{
/** Curve stability report (docs/MATHEMATICAL_MODEL.md section 10): where the realised graphic curve
    rises above the target curve (peaks between bands, band interaction), the extremes of the whole
    design, and the level change of a design on a spectrum, from which the editor estimates the
    output peak (headroom before clipping). */
struct StabilityReport
{
    struct Peak
    {
        double frequencyHz = 0.0;
        double excessDb = 0.0; // realised graphic response minus the target curve
        double levelDb = 0.0;  // realised graphic response
    };
    static constexpr int kMaxPeaks = 6;

    double curveMaxDb = 0.0, curveMaxHz = 1000.0; // whole design (bands and pass filters)
    double curveMinDb = 0.0, curveMinHz = 1000.0;
    double sliderMaxDb = 0.0;                     // highest scaled slider
    double maxExcessDb = 0.0;                     // largest (result - target) on the grid
    int numPeaks = 0;
    std::array<Peak, kMaxPeaks> peaks {};         // strongest first
};

/** Analyses a design on a 1/48-octave grid from 20 Hz to min(20 kHz, 0.45 fs). A peak is a local
    maximum of (graphic result - targetCurveDb) above thresholdDb; maxima closer than 1/6 octave
    merge into the larger one. No allocation. */
StabilityReport analyseStability (const EqDesign& design, const EqParameters& p, double thresholdDb = 1.0) noexcept;

/** Level change (dB) of a design on a spectrum given as band levels (dB) at band centres spaced
    one third of an octave: 10 log10(sum P_b |H_b|^2 / sum P_b), |H_b|^2 averaged at three points
    per band. Bands above 0.45 fs or below -150 dB are ignored. */
double levelChangeDb (const EqDesign& design, const double* bandLevelsDb, const double* centresHz, int numBands) noexcept;

/** Level change on the reference spectrum of the gain compensation (density f^-1.5, 60 Hz high-pass). */
double referenceLevelChangeDb (const EqDesign& design) noexcept;

/** Headroom estimate in dB below 0 dBFS (negative: clipping predicted) = -(input peak + input gain
    + level change of the curve on the programme + output gain + compensation). It assumes the
    programme's crest factor is not changed by the curve: an estimate, not a bound. */
inline double estimatedHeadroomDb (double inputPeakDb, double inputGainDb, double changeDb, double outputGainDb,
                                   double compensationDb) noexcept
{
    return -(inputPeakDb + inputGainDb + changeDb + outputGainDb + compensationDb);
}

} // namespace zygote::eq::dsp