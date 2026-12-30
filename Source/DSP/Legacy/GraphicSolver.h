#pragma once

#include "DSP/Filters/Biquad.h"
#include "DSP/Legacy/BandLayout.h"

#include <array>

namespace zygote::eq::dsp::legacy
{
/** Band behaviours of the graphic section (docs/MATHEMATICAL_MODEL.md appendix A).

    Classic    constant-Q bells at the nominal bandwidth of the layout, filter gain = slider:
               the traditional graphic EQ, where overlapping bands add up.
    Precision  ZPBA band-interaction compensation: the sliders are target gains at the band
               centres; the filter gains are solved so that the summed response of all bands
               (exact digital responses) equals every slider at its centre.
    Musical    proportional-Q bells: wide and gentle for small settings, narrowing as the gain
               grows, filter gain = slider (no compensation); the Width control scales the band.
    Perceptual the Precision bands, solved by weighted least squares over the band centres and the
               points between them (target: the monotone interpolation of the sliders, targetCurveDb):
               an in-between point weighs min(1, band width / ERB) (Glasberg and Moore 1990), so
               ripple between centres counts as much as a centre error where the ear resolves it and
               less where one auditory filter spans several bands (docs/MATHEMATICAL_MODEL.md appendix A.4). */
enum class BandMode : int
{
    Classic = 0,
    Precision,
    Musical,
    Perceptual,
    Count
};

inline constexpr int kNumBandModes = static_cast<int> (BandMode::Count);
const char* bandModeName (BandMode mode) noexcept;

/** Parameters of the bell filters that realise one graphic setting (designed with
    design::peakingMatched). */
struct BandFilterSet
{
    int numBands = 0;
    std::array<double, kMaxBands> centreHz {}, q {}, gainDb {};

    // Precision diagnostics
    double maxCentreErrorDb = 0.0; // max |summed response at a centre - slider| after the solve
    int iterations = 0;
    bool clamped = false;          // a filter gain reached kMaxFilterGainDb
};

class GraphicSolver
{
public:
    static constexpr double kPrecisionBandwidthFactor = 1.4;  // measured choice, DEVELOPMENT_LOG 2026-12-20
    static constexpr double kMaxFilterGainDb = 36.0;
    static constexpr int kMaxIterations = 10;
    static constexpr double kToleranceDb = 0.005;

    /** Solves one setting. sliderDb holds numBands values (already multiplied by the curve
        scale). No allocation; deterministic (the result depends only on the arguments). */
    BandFilterSet solve (LayoutId layout, BandMode mode, const double* sliderDb, double width, double fs) noexcept;

    static double nominalQ (LayoutId layout) noexcept;
    static double precisionQ (LayoutId layout) noexcept;
    static double musicalQ (LayoutId layout, double gainDb, double width) noexcept;

    /** Summed dB response of a band set at frequency f (exact digital response). */
    static double responseDb (const BandFilterSet& set, double f, double fs) noexcept;

private:
    void solvePrecision (const BandLayout& layout, const double* target, double fs, BandFilterSet& out) noexcept;
    void solvePerceptual (const BandLayout& layout, const double* target, double fs, BandFilterSet& out) noexcept;

    static constexpr int kMaxPoints = 2 * kMaxBands - 1;
    std::array<double, kMaxPoints> pointS2 {}, pointTarget {}, pointWeight {}, pointResidual {};
    std::array<std::array<double, kMaxBands>, kMaxPoints> pointMagnitude {}, pointJacobian {};

    std::array<BiquadCoefficients, kMaxBands> sections {}, probe {};
    std::array<double, kMaxBands> sinHalf2 {}, residual {}, delta {}, trial {};
    std::array<std::array<double, kMaxBands>, kMaxBands> magnitude {}, jacobian {};
};

/** Solves A x = b in place for an n x n system (Gaussian elimination with partial pivoting).
    Returns false if the matrix is numerically singular. a and b are overwritten. */
bool solveLinearSystem (std::array<std::array<double, kMaxBands>, kMaxBands>& a, std::array<double, kMaxBands>& b, int n) noexcept;

} // namespace zygote::eq::dsp::legacy
