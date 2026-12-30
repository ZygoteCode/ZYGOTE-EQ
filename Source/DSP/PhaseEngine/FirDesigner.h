#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"

#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** FIR realisations of a wanted response (docs/PHASE_BEHAVIOUR.md section 3).

    designLinear (frequency sampling): H_k exp(-j pi k), one N-point inverse FFT. Exact on the N-point grid,
    symmetric around N/2, but the zero-phase response of narrow low bands is longer than N and folds back
    (time aliasing): large errors between grid points.

    designLinearWindowed (window method, used by the plug-in): |H| sampled on a grid `oversample` times finer
    (M = oversample N points), so the zero-phase response is computed with little aliasing; its central N
    samples are kept, multiplied by a Tukey window (flat middle, cosine tapers over the outer `taper`
    fraction) and delayed by N/2. The realised response is the true one smoothed by the window's spectrum:
    no aliasing artefacts, a resolution limit at low frequency.

    Mixed phase: real cepstrum c = IFFT(ln |H|); minimum-phase cepstrum c_min (c folded onto n >= 0);
    c_mix = (1 - alpha) c + alpha c_min, so FFT(c_mix) = ln|H| + j alpha phi_min. Not offered by the plug-in.

    Allocation only in prepare(); the designs themselves allocate nothing (they are meant to run on a
    worker thread, but are real-time safe in themselves). */
class FirDesigner
{
public:
    void prepare (int fftOrder, int oversample = 4);
    [[nodiscard]] int size() const noexcept { return n; }
    [[nodiscard]] bool isPrepared() const noexcept { return fft != nullptr; }

    /** magnitude: |H(k fs / size())|, k = 0 .. size() / 2. Writes size() taps. */
    void designLinear (const double* magnitude, double* ir) noexcept;
    void designMixed (const double* magnitude, double alpha, int delay, double* ir) noexcept;

    /** Window method on any real zero-phase response (signs allowed): grid[k] = H(k fs / gridSize()),
        k = 0 .. gridSize() / 2. */
    void designLinearWindowed (const double* grid, double taper, double* ir) noexcept;

    /** A frequency where the realised response is checked; held: the correction stays 0 dB there. */
    struct CheckPoint
    {
        double hz = 0.0, targetDb = 0.0;
        bool held = false;
    };
    static constexpr int kMaxCheckPoints = 96;

    /** Window method with the response at the check points (ascending frequencies) corrected to the target: the
        window smooths narrow details (resolution about fs / N), so the response sent to the window is
        pre-compensated by a correction curve, piecewise linear in dB over log frequency through the points,
        refined while the realised FIR gets closer to the target (damped fixed-point iteration that keeps the
        best pass, the plain design included, so the result is never worse than the window method alone; at
        most kCorrectionIterations passes, corrections within +-kMaxCorrectionDb). Returns the largest
        remaining deviation at the points (dB). */
    double designLinearCorrected (const double* grid, double fs, double taper, const CheckPoint* points, int numPoints, double* ir) noexcept;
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
    /** designFromComplexGrid with the magnitude at the check points corrected to the target, as
        designLinearCorrected does (the correction scales |H|; the phase stays the grid's). */
    double designNaturalCorrected (const std::complex<double>* grid, double fs, int delay, double taper, const CheckPoint* points, int numPoints,
                                   double* ir) noexcept;

    /** Elements of a stereo matrix can be zero or change sign, so their correction is added instead of
        multiplied: grid + c, c piecewise linear over log frequency through the check points (0 at the held ones).
        `complex` false: real grid, symmetric FIR (delay n / 2); true: complex grid, delay as in
        designFromComplexGrid. targets[i]: the wanted response at points[i], the delay removed. Returns the
        largest remaining error (linear amplitude). */
    double designElement (const std::complex<double>* grid, double fs, bool complex, int delay, double taper, const CheckPoint* points,
                          const std::complex<double>* targets, int numPoints, double* ir) noexcept;
    /** Response of n taps at f with `delay` samples of delay removed. */
    static std::complex<double> responseAt (const double* ir, int n, double f, double fs, double delay) noexcept;

private:
    void placeOnGrid (double fs, const CheckPoint* points, int count) noexcept;
    template <typename Design, typename Measure>
    double correct (double fs, const CheckPoint* points, int numPoints, double* ir, Design&& design, Measure&& measure) noexcept;

    int n = 4096, m = 16384;
    std::unique_ptr<RealFft> fft, fftOver;
    std::vector<double> buffer, bufferOver;
    std::vector<std::complex<double>> bins, binsOver;
    std::vector<double> corrected, gridPosition, bestIr; // pre-compensated grid, bin positions, best FIR
    std::vector<std::complex<double>> correctedComplex;  // natural phase, allocated on first use
};

} // namespace zygote::eq::dsp
