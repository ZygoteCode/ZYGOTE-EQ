#pragma once

#include "DSP/EqParameters.h"
#include "DSP/Filters/PassFilters.h"

namespace zygote::eq::dsp
{
inline constexpr int kMaxSections = kMaxBands + 2 * kMaxPassSections;

/** The complete minimum-phase design of one setting: graphic bands (after the ZPBA solve) plus
    the high- and low-pass cascades. This is the single source of truth for the audio path, the
    response display, the linear-phase FIR designer and the tests: the curve shown is computed
    from exactly these sections (docs/MATHEMATICAL_MODEL.md section 4). */
struct EqDesign
{
    BandFilterSet bands;
    std::array<BiquadCoefficients, kMaxBands> bandSections {}; // designed from `bands` at sampleRate
    bool hpOn = false, lpOn = false;
    PassFilterDesign hp, lp;
    double sampleRate = 48000.0;

    /** (Re)computes bandSections from `bands` (done by makeDesign). */
    void computeSections (double fs) noexcept;

    /** Squared magnitude of the whole cascade for s2 = sin^2(w/2) (no logarithms: fast). */
    [[nodiscard]] double magnitudeSquared (double s2) const noexcept;
    /** Exact magnitude of the cascade at frequency f (dB). */
    [[nodiscard]] double magnitudeDb (double f, double fs) const noexcept;
    /** Magnitude of the graphic bands only (no HP/LP), dB. */
    [[nodiscard]] double bandsMagnitudeDb (double f, double fs) const noexcept;
    /** Magnitude contributed by band b alone, dB. */
    [[nodiscard]] double bandMagnitudeDb (int b, double f, double fs) const noexcept;
};

/** Builds the design for a parameter set (deterministic; no allocation). */
EqDesign makeDesign (const EqParameters& p, double fs, GraphicSolver& solver) noexcept;

/** Target curve of the sliders: monotone piecewise-cubic (Fritsch–Carlson) interpolation of the
    scaled slider values on a log2-frequency axis, flat beyond the outer bands. Used for display
    ("target") and for the target-versus-result difference. */
double targetCurveDb (const EqParameters& p, double f) noexcept;

} // namespace zygote::eq::dsp
