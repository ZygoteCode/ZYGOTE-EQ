#pragma once

#include "DSP/Bands/BandDesign.h"

#include <complex>

namespace zygote::eq::dsp
{
/** What the static filters of a setting are: the gain and Q of every band after the curve scale and the
    gain model. */
struct ResolvedBands
{
    std::array<double, kNumBands> gainDb {}, q {};
    double worstPointDb = 0.0; // Exact model: largest distance between the curve and a point
};

/** The gains the filters really get (docs/MATHEMATICAL_MODEL.md section 3).

    Sum: the scaled gains. Proportional: the same, with proportionalQ on the bells. Exact (ZPBA): the
    gains of the bells and shelves of each placement are solved so that their summed response passes
    through every point (its scaled pointLevelDb at its frequency):

        minimise  sum_i (T_i - R_i(u))^2 + mu sum_i (u_i - g_i)^2,   R_i(u) = sum_k 20 log10 |H_k(f_i; u_k)|,

    by a damped Gauss-Newton iteration on the analog responses, mu = 1e-3: with separate points the curve
    meets them within 0.01 dB, with points on top of each other the gains stay close to what was drawn
    instead of fighting. Gains are limited to +-36 dB. Deterministic, no allocation. */
[[nodiscard]] ResolvedBands resolveBands (const EqParameters& p) noexcept;

/** The complete static design of one setting. This is the single source of truth for the audio path, the
    graph, the FIR designers and the tests: the curve shown is computed from exactly these sections. */
struct EqDesign
{
    std::array<BandDesign, kNumBands> bands {};
    ResolvedBands resolved;
    double sampleRate = 48000.0;

    /** Response of one band alone (dB): the digital sections (zero latency) or the analog prototype (FIR phases). */
    [[nodiscard]] double bandMagnitudeDb (int band, double f, bool analog = false) const noexcept;
    /** Everything heard on a placement: the Stereo bands and those of the placement itself (dB). Stereo: only the former. */
    [[nodiscard]] double magnitudeDb (double f, StereoMode placement = StereoMode::Stereo, bool analog = false) const noexcept;
    /** Bands of exactly one placement (linear amplitude or complex), for the stages of the stereo matrix. */
    [[nodiscard]] double stageMagnitude (double f, StereoMode placement, bool analog) const noexcept;
    [[nodiscard]] std::complex<double> stageAnalogResponse (double f, StereoMode placement) const noexcept;
    [[nodiscard]] std::complex<double> digitalResponse (double f, StereoMode placement = StereoMode::Stereo) const noexcept;
    [[nodiscard]] std::complex<double> analogResponse (double f, StereoMode placement = StereoMode::Stereo) const noexcept;
    [[nodiscard]] bool uses (StereoMode placement) const noexcept;

    /** Mean power gain of the left and right outputs for a signal that is mostly mid (gain compensation and
        level estimates): Stereo and Mid bands on both, Left and Right bands on their channel, Side ignored. */
    [[nodiscard]] double programmePower (double f) const noexcept;
};

[[nodiscard]] EqDesign makeDesign (const EqParameters& p, double fs) noexcept;

/** The design of a setting that moves (the graph): the same result as makeDesign, but only the bands that changed
    since the last call are designed again. */
class DesignFollower
{
public:
    const EqDesign& update (const EqParameters& p, double fs) noexcept;
    /** The band was designed again in the last update. */
    [[nodiscard]] bool changed (int band) const noexcept { return renewed[(std::size_t) band]; }
    [[nodiscard]] const EqDesign& get() const noexcept { return design; }

private:
    EqDesign design;
    std::array<BandSettings, kNumBands> made {};
    std::array<double, kNumBands> madeGain {}, madeQ {};
    std::array<bool, kNumBands> renewed {};
    double madeRate = 0.0;
};

/** Order of the stages of a stereo setting, in every phase mode. */
inline constexpr std::array<StereoMode, kNumStereoModes> kStageOrder { StereoMode::Stereo, StereoMode::Left, StereoMode::Right, StereoMode::Mid,
                                                                       StereoMode::Side };

/** Level change (dB) of a design on a spectrum given as band levels (dB) at band centres spaced
    one third of an octave: 10 log10(sum P_b |H_b|^2 / sum P_b), |H_b|^2 averaged at three points
    per band. Bands above 0.45 fs or below -150 dB are ignored. */
[[nodiscard]] double levelChangeDb (const EqDesign& design, const double* bandLevelsDb, const double* centresHz, int numBands) noexcept;

} // namespace zygote::eq::dsp
