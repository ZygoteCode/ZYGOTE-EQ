#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/SimdDot.h"

#include <array>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Uniformly partitioned overlap-save FFT convolution with two impulse-response slots sharing one
    input history (docs/PHASE_BEHAVIOUR.md section 2.2).

    The impulse response is cut into P partitions of B samples; each partition's spectrum (FFT size
    2B) is precomputed. Every B input samples: one forward FFT into a frequency-domain delay line,
    then, for each enabled slot, P complex multiply-accumulates and one inverse FFT; the last B
    samples are that slot's output (overlap-save). Arbitrary host block sizes are handled with FIFOs.

    Latency: B samples, or 0 with a direct head (prepare (..., true)): the first B taps are then
    convolved in the time domain sample by sample (SSE2 dot product over a doubled history buffer)
    and the partitions start at tap B, so their output, which arrives B samples late, is exactly on
    time for the taps it covers.

    Two slots, one history: a new response is loaded into the slot that is not playing while the
    other keeps running; because both see the same input history, the new slot produces correct
    output from its first block and the caller can cross-fade without a gap or a warm-up.

    Real-time contract: memory is allocated in prepare() only. process() allocates nothing.
    setImpulseResponse() allocates nothing either and uses its own FFT instance, so it may run on
    another thread, but only on a slot the audio thread is not computing (disabled and not used
    since): the caller provides that hand-over (atomics), see LinearPhaseEngine. setSlotEnabled()
    takes effect at the next block boundary; isSlotValid() tells when a slot's output is complete. */
class PartitionedConvolver
{
public:
    static constexpr int kSlots = 2;

    void prepare (int blockSize, int maxImpulseLength, bool directHead = false);

    /** Clears the input history and the outputs (keeps the loaded responses). */
    void reset() noexcept;

    /** Loads an impulse response of up to maxImpulseLength samples into a slot. */
    void setImpulseResponse (int slot, const double* ir, int length) noexcept;
    void setImpulseResponse (const double* ir, int length) noexcept { setImpulseResponse (0, ir, length); }

    /** Audio thread. A disabled slot is not computed (its output reads as zero). */
    void setSlotEnabled (int slot, bool enabled) noexcept { slotEnabled[(std::size_t) slot] = enabled; }
    [[nodiscard]] bool isSlotEnabled (int slot) const noexcept { return slotEnabled[(std::size_t) slot]; }
    [[nodiscard]] bool isSlotValid (int slot) const noexcept { return slotValid[(std::size_t) slot]; }

    /** Streams samples through the convolution (any count). Either output pointer may be null. */
    void process (const double* input, double* out0, double* out1, int count) noexcept;
    void process (const double* input, double* output, int count) noexcept { process (input, output, nullptr, count); }

    [[nodiscard]] int blockSize() const noexcept { return b; }
    [[nodiscard]] int latency() const noexcept { return direct ? 0 : b; }
    [[nodiscard]] bool hasDirectHead() const noexcept { return direct; }
    [[nodiscard]] int numPartitions() const noexcept { return partitions; }
    [[nodiscard]] int activePartitions (int slot) const noexcept { return active[(std::size_t) slot]; }

private:
    void processBlock() noexcept;

    int b = 256, partitions = 1;
    bool direct = false;
    std::array<int, kSlots> active { 1, 1 };
    std::array<bool, kSlots> slotEnabled { true, false }, slotValid { true, false };
    std::unique_ptr<RealFft> fft, loaderFft;                                   // audio thread / loader
    std::array<std::vector<std::vector<std::complex<double>>>, kSlots> irSpectra; // slot x P x (B + 1)
    std::array<std::vector<double>, kSlots> headReversed;                         // direct head, B taps reversed
    std::vector<std::vector<std::complex<double>>> delayLine;                   // P x (B + 1), circular
    int delayHead = 0;
    std::vector<double> timeBuffer;                                              // 2B: previous | current
    std::vector<std::complex<double>> spectrum, accumulator;
    std::vector<double> inFifo, scratch, loaderScratch, history;                 // history: 2B, doubled
    std::array<std::vector<double>, kSlots> outFifo;
    int fifoPos = 0, historyPos = 0;
    simd::DotFunction dot = &simd::dotSse2;
    simd::CmacFunction cmac = &simd::cmacSse2;
};

} // namespace zygote::eq::dsp
