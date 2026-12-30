#pragma once

#include "DSP/Bands/BandDesign.h"

#include <vector>

namespace zygote::eq::dsp
{
/** From a drawn or measured curve to free bands (docs/MATHEMATICAL_MODEL.md section 11.2).

    The curve is given in dB at ascending frequencies, with weights. Cuts first: where the curve falls away
    towards an end below -9 dB, a low or high cut takes the edge (cutoff where the curve passes -3 dB, slope
    from the fall between -3 and -15 dB). Then shelves for the levels the ends keep, then one bell at a time on
    the largest remaining deviation, its width from the half height of the bump; after each step frequency,
    gain and Q of every band are refined together (Levenberg-Marquardt on the analog responses, frequency and
    Q in octaves). It stops when the largest deviation is below the tolerance or the bands are used up;
    bands that ended below 0.05 dB are dropped. Message thread or a worker: allocates. */
struct CurveFitSettings
{
    int maxBands = 10;
    double toleranceDb = 0.25;
    bool allowCuts = true, allowShelves = true;
    double minQ = 0.2, maxQ = 12.0;
};

struct CurveFit
{
    std::vector<BandSettings> bands; // Stereo, static
    double worstDb = 0.0;            // largest weighted deviation left
    double rmsDb = 0.0;
};

[[nodiscard]] CurveFit fitCurve (const std::vector<double>& hz, const std::vector<double>& targetDb, const std::vector<double>& weight,
                                 const CurveFitSettings& settings);

} // namespace zygote::eq::dsp
