#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/ZPBA/EqDesign.h"

#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** FIR realisations of the exact magnitude of an EqDesign (docs/PHASE_BEHAVIOUR.md section 3).

    Every phase mode shares one target: the magnitude of the minimum-phase design.

    designLinear (frequency sampling): H_k = |H(k fs / N)| exp(-j pi k), one N-point inverse FFT.
    Exact on the N-point grid, symmetric around N/2, but the zero-phase response of narrow low
    bands is longer than N and folds back (time aliasing): large errors between grid points.

    designLinearWindowed (window method, used by the plugin): |H| sampled on a grid `oversample`
    times finer (M = oversample N points), so the zero-phase response is computed with little
    aliasing; its central N samples are kept, multiplied by a Tukey window (flat middle, cosine tapers
    over the outer `taper` fraction) and delayed by N/2. The realised response is the true one
    smoothed by the window's spectrum: no aliasing artefacts, a resolution limit at low frequency.

    Mixed phase: real cepstrum c = IFFT(ln |H|); minimum-phase cepstrum c_min (c folded onto
    n >= 0); c_mix = (1 - alpha) c + alpha c_min, so FFT(c_mix) = ln|H| + j alpha phi_min: the
    magnitude is unchanged and the phase is the fraction alpha of the minimum phase (alpha = 0 linear,
    1 minimum). The response is shifted by `delay` samples to hold its anticipatory part.

    Allocation only in prepare(); the designs themselves allocate nothing (they are meant to run on a
    worker thread, but are real-time safe in themselves). */
class FirDesigner
{
public:
    void prepare (int fftOrder, int oversample = 4);
    [[nodiscard]] int size() const noexcept { return n; }
    [[nodiscard]] bool isPrepared() const noexcept { return fft != nullptr; }

    /** Writes size() taps. */
    void designLinear (const EqDesign& design, double fs, double* ir) noexcept;
    void designLinearWindowed (const EqDesign& design, double fs, double taper, double* ir) noexcept;
    void designMixed (const EqDesign& design, double fs, double alpha, int delay, double* ir) noexcept;

    /** Window method on any real zero-phase response (signs allowed): grid[k] = H(k fs / gridSize()),
        k = 0 .. gridSize() / 2 (per-fader stereo placement builds its 2 x 2 responses this way). */
    void designLinearWindowedFromGrid (const double* grid, double taper, double* ir) noexcept;

    /** Window method with the response at given frequencies (the fader centres) corrected to the design's:
        the window smooths narrow details (resolution about fs / N), so the response sent to the window is
        pre-compensated by a correction curve, piecewise linear in dB over log frequency through the
        centres, refined while the realised FIR gets closer to the design at the centres (damped fixed-point
        iteration that keeps the best pass, the plain design included, so the result is never worse than
        the window method alone; at most kCorrectionIterations passes, corrections within
        +-kMaxCorrectionDb). Returns the largest remaining deviation at the centres (dB). */
    double designLinearCorrected (const EqDesign& design, double fs, double taper, const double* centresHz, int numCentres,
                                  double* ir) noexcept;
    static constexpr int kCorrectionIterations = 16;
    static constexpr double kMaxCorrectionDb = 12.0;
    /** Amplitude of a symmetric (linear-phase) FIR of n taps at frequency f, delay n / 2 removed (sign kept). */
    static double symmetricAmplitude (const double* ir, int n, double f, double fs) noexcept;
    [[nodiscard]] int gridSize() const noexcept { return m; }

    /** Natural phase (0.6.0): any complex response given on the grid (k fs / gridSize(), k <= gridSize() / 2),
        delayed by `delay` samples; the first half of the delay fades in (raised cosine), the last `taper`
        fraction of the taps fades out. Latency: `delay` samples. */
    void designFromComplexGrid (const std::complex<double>* grid, int delay, double taper, double* ir) noexcept;
    /** |H| of any FIR of n taps at frequency f (complex sum, phasor renormalised every 1024 taps). */
    static double magnitudeAt (const double* ir, int n, double f, double fs) noexcept;
    /** designFromComplexGrid with the magnitude at the fader centres corrected to the design's, as
        designLinearCorrected does (the correction scales |H|; the phase stays the grid's). Returns the worst
        remaining centre error, dB. */
    double designNaturalCorrected (const std::complex<double>* grid, const EqDesign& design, double fs, int delay, double taper,
                                   const double* centresHz, int numCentres, double* ir) noexcept;
    /** |H| of a design at k fs / points, k = 0 .. points / 2 (DC and Nyquist just inside the band). */
    static void sampleMagnitude (const EqDesign& design, double fs, int points, double* out) noexcept;

private:

    int n = 4096, m = 16384;
    std::unique_ptr<RealFft> fft, fftOver;
    std::vector<double> magnitude, buffer, magnitudeOver, bufferOver;
    std::vector<std::complex<double>> bins, binsOver;
    std::vector<double> corrected, gridPosition, bestIr; // pre-compensated grid, bin positions, best FIR (designLinearCorrected)
    std::vector<std::complex<double>> correctedComplex;  // natural phase, allocated on first use
};

} // namespace zygote::eq::dsp
