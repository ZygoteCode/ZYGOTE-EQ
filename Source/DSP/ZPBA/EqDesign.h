#pragma once

#include "DSP/EqParameters.h"
#include "DSP/Filters/PassFilters.h"

#include <complex>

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
    double hpHz = 30.0, lpHz = 18000.0; // cutoffs and orders, for the analog prototype
    int hpOrder = 2, lpOrder = 2;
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

    /** The analog prototype of the whole design at frequency f (natural phase, 0.6.0): every band as the
        analog bell (s^2 + s A w0 / Q + w0^2) / (s^2 + s w0 / (A Q) + w0^2), A = 10^(G/40), and the pass filters
        as analog Butterworth filters of the same order and cutoff (s = j 2 pi f). Magnitude and phase, with no
        cramping near Nyquist: the response the digital sections approximate. */
    [[nodiscard]] std::complex<double> analogResponse (double f) const noexcept;
    /** The digital (minimum-phase) cascade at f: magnitude and phase of what the IIR path plays. */
    [[nodiscard]] std::complex<double> digitalResponse (double f, double fs) const noexcept;
    /** The analog high- and low-pass filters alone (1 when off). */
    [[nodiscard]] std::complex<double> analogPassResponse (double f) const noexcept;
    /** The magnitude natural phase aims for: the graphic bands as designed (the slider curve at the centres)
        times the analog pass filters, dB. */
    [[nodiscard]] double naturalMagnitudeDb (double f, double fs) const noexcept;
};

/** Builds the design for a parameter set (deterministic; no allocation). */
EqDesign makeDesign (const EqParameters& p, double fs, GraphicSolver& solver) noexcept;

/** Target curve of the sliders: monotone piecewise-cubic (Fritsch–Carlson) interpolation of the
    scaled slider values on a log2-frequency axis, flat beyond the outer bands. Used for display
    ("target") and for the target-versus-result difference. */
double targetCurveDb (const EqParameters& p, double f) noexcept;

} // namespace zygote::eq::dsp
