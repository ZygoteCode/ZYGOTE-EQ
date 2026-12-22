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
    [[nodiscard]] int gridSize() const noexcept { return m; }
    /** |H| of a design at k fs / points, k = 0 .. points / 2 (DC and Nyquist just inside the band). */
    static void sampleMagnitude (const EqDesign& design, double fs, int points, double* out) noexcept;

private:

    int n = 4096, m = 16384;
    std::unique_ptr<RealFft> fft, fftOver;
    std::vector<double> magnitude, buffer, magnitudeOver, bufferOver;
    std::vector<std::complex<double>> bins, binsOver;
};

} // namespace zygote::eq::dsp
