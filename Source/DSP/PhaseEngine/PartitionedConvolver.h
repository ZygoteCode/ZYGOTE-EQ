#pragma once

#include "DSP/Core/Fft.h"

#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Uniformly partitioned overlap-save FFT convolution (docs/PHASE_BEHAVIOUR.md section 2).

    The impulse response is cut into P partitions of B samples; each partition's spectrum (FFT size
    2B) is precomputed. Every B input samples: one forward FFT, P complex multiply-accumulates over a
    frequency-domain delay line, one inverse FFT; the last B samples of the result are the output
    (overlap-save). Arbitrary host block sizes are handled with an input and an output FIFO, so the
    added latency is exactly B samples.

    Real-time contract: prepare() and setImpulseResponse() allocate nothing after prepare() sized the
    buffers for the maximum IR length; process() allocates nothing. setImpulseResponse() costs P FFTs
    and is meant for a background thread on a *second* convolver; switching between two convolvers is
    done by the caller with a cross-fade. */
class PartitionedConvolver
{
public:
    void prepare (int blockSize, int maxImpulseLength);
    void reset() noexcept;

    /** Loads an impulse response of up to maxImpulseLength samples (rest of the partitions cleared). */
    void setImpulseResponse (const double* ir, int length) noexcept;

    /** Streams samples through the convolution (any count); output is delayed by blockSize(). */
    void process (const double* input, double* output, int count) noexcept;

    [[nodiscard]] int blockSize() const noexcept { return b; }
    [[nodiscard]] int latency() const noexcept { return b; }
    [[nodiscard]] int numPartitions() const noexcept { return partitions; }

private:
    void processBlock() noexcept;

    int b = 256, partitions = 1, active = 1;
    std::unique_ptr<RealFft> fft;
    std::vector<std::vector<std::complex<double>>> irSpectra;   // P x (B + 1)
    std::vector<std::vector<std::complex<double>>> delayLine;   // P x (B + 1), circular
    int delayHead = 0;
    std::vector<double> timeBuffer;                              // 2B: previous block | current block
    std::vector<std::complex<double>> spectrum, accumulator;
    std::vector<double> inFifo, outFifo, scratch;
    int fifoPos = 0;
};

} // namespace zygote::eq::dsp
