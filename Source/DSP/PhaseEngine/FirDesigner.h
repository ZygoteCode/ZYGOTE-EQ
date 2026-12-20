#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/ZPBA/EqDesign.h"

#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** FIR realisations of the exact magnitude of an EqDesign (docs/PHASE_BEHAVIOUR.md section 2).

    The magnitude is sampled on an N-point FFT grid (N = 2^order) directly from the minimum-phase
    design, so every phase mode shares one target magnitude.

    Linear phase: H_k = |H_k| exp(-j 2 pi k (N/2) / N); the impulse response is symmetric around N/2
    (latency N/2 samples, before the convolution block).

    Mixed phase: real cepstrum c = IFFT(ln |H|); minimum-phase cepstrum c_min (c folded onto
    n >= 0); c_mix = (1 - alpha) c + alpha c_min, so FFT(c_mix) = ln|H| + j alpha phi_min: the
    magnitude is unchanged and the phase is the fraction alpha of the minimum phase (alpha = 0 linear,
    1 minimum). The response is shifted by `delay` samples to hold its anticipatory part.

    Allocation only in prepare(); the designs themselves allocate nothing (they are meant to run on a
    worker thread, but are real-time safe in themselves). */
class FirDesigner
{
public:
    void prepare (int fftOrder);
    [[nodiscard]] int size() const noexcept { return n; }

    /** Writes size() taps. */
    void designLinear (const EqDesign& design, double fs, double* ir) noexcept;
    void designMixed (const EqDesign& design, double fs, double alpha, int delay, double* ir) noexcept;

private:
    void sampleMagnitude (const EqDesign& design, double fs) noexcept;

    int n = 4096;
    std::unique_ptr<RealFft> fft;
    std::vector<double> magnitude, buffer;
    std::vector<std::complex<double>> bins;
};

} // namespace zygote::eq::dsp
