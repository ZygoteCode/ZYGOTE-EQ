#pragma once

#include "DSP/Core/Fft.h"

#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Real-time spectrum analyser (docs/ARCHITECTURE.md section 7). Runs on the GUI thread on samples
    received from the audio thread; never on the audio thread.

    - Hann-windowed FFT of size N = 2^order (1024 .. 32768), hop N / overlap (overlap 2, 4 or 8).
    - Amplitude normalised so that a full-scale sine centred on a bin reads 0 dB:
      A_k = 2 |X_k| / sum(w), power p_k = A_k^2.
    - Exponential averaging in the power domain with time constant tau (0 = none) and a peak-hold
      trace that falls at a fixed rate (dB/s).
    - smoothedDb(): fractional-octave smoothing (mean power of the bins inside
      [f 2^(-b/2), f 2^(b/2)], interpolated between bins where the band is narrower than a bin).
    The analyser shows the signal; it is drawn separately from the filter response and is never used
    to compute it. */
class SpectrumAnalyzer
{
public:
    void configure (double sampleRate, int fftOrder, int overlap, double averagingSeconds, double peakFallDbPerSecond);
    void reset();

    /** Feeds samples; returns the number of new frames produced. */
    int push (const float* samples, int count);

    [[nodiscard]] int numBins() const noexcept { return (int) average.size(); }
    [[nodiscard]] double binHz() const noexcept { return fs / (double) n; }
    [[nodiscard]] int fftSize() const noexcept { return n; }
    [[nodiscard]] double sampleRate() const noexcept { return fs; }
    [[nodiscard]] const std::vector<double>& averagePower() const noexcept { return average; }
    [[nodiscard]] const std::vector<double>& peakPower() const noexcept { return peak; }

    /** Smoothed level (dB, 0 dB = full-scale sine) at frequency f; octaveFraction = 1/6 for
        sixth-octave smoothing, 0 for the raw bin (interpolated). */
    [[nodiscard]] double smoothedDb (double f, double octaveFraction, bool usePeak) const noexcept;
    /** The averaged level around f as the graph shows levels (LiveSpectrum): the power inside f 2^(+-octaves/2), at least three
        bins wide, over the noise bandwidth of the window, carried to a twelfth of an octave. */
    [[nodiscard]] double bandDb (double f, double octaves) const noexcept;

private:
    void analyseFrame();

    double fs = 48000.0;
    int n = 4096, hop = 1024;
    double alpha = 0.0, peakFallPerFrame = 1.0;
    std::unique_ptr<RealFft> fft;
    std::vector<double> window, ring, frame, average, peak, prefixAverage, prefixPeak;
    std::vector<std::complex<double>> bins;
    double normalisation = 1.0;
    int writePos = 0, sinceFrame = 0;
    bool primed = false;
};

} // namespace zygote::eq::dsp
