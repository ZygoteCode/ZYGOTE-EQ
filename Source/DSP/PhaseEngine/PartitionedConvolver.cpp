#include "DSP/PhaseEngine/PartitionedConvolver.h"

#include <algorithm>
#include <emmintrin.h>

namespace zygote::eq::dsp
{
namespace
{
    /** Dot product with SSE2: two lanes, four independent accumulators (the adds do not wait on each
        other); n is a multiple of 8 here (B >= 16). */
    double dot (const double* a, const double* x, int n) noexcept
    {
        __m128d s0 = _mm_setzero_pd(), s1 = _mm_setzero_pd(), s2 = _mm_setzero_pd(), s3 = _mm_setzero_pd();
        int i = 0;
        for (; i + 8 <= n; i += 8)
        {
            s0 = _mm_add_pd (s0, _mm_mul_pd (_mm_load_pd (a + i), _mm_loadu_pd (x + i)));
            s1 = _mm_add_pd (s1, _mm_mul_pd (_mm_load_pd (a + i + 2), _mm_loadu_pd (x + i + 2)));
            s2 = _mm_add_pd (s2, _mm_mul_pd (_mm_load_pd (a + i + 4), _mm_loadu_pd (x + i + 4)));
            s3 = _mm_add_pd (s3, _mm_mul_pd (_mm_load_pd (a + i + 6), _mm_loadu_pd (x + i + 6)));
        }
        double lanes[2];
        _mm_storeu_pd (lanes, _mm_add_pd (_mm_add_pd (s0, s1), _mm_add_pd (s2, s3)));
        double s = lanes[0] + lanes[1];
        for (; i < n; ++i)
            s += a[i] * x[i];
        return s;
    }
} // namespace

void PartitionedConvolver::prepare (int blockSize, int maxImpulseLength, bool directHead)
{
    int order = 4;
    while ((1 << order) < std::max (16, blockSize))
        ++order;
    b = 1 << order;
    direct = directHead;
    const int tailLength = direct ? std::max (0, maxImpulseLength - b) : maxImpulseLength;
    partitions = std::max (1, (tailLength + b - 1) / b);
    fft = std::make_unique<RealFft> (order + 1); // size 2B
    loaderFft = std::make_unique<RealFft> (order + 1);
    for (int s = 0; s < kSlots; ++s)
    {
        irSpectra[(std::size_t) s].assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
        outFifo[(std::size_t) s].assign ((std::size_t) b, 0.0);
        headReversed[(std::size_t) s].assign ((std::size_t) b, 0.0);
        active[(std::size_t) s] = 1;
    }
    delayLine.assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
    timeBuffer.assign ((std::size_t) (2 * b), 0.0);
    spectrum.assign ((std::size_t) b + 1, {});
    accumulator.assign ((std::size_t) b + 1, {});
    inFifo.assign ((std::size_t) b, 0.0);
    scratch.assign ((std::size_t) (2 * b), 0.0);
    loaderScratch.assign ((std::size_t) (2 * b), 0.0);
    history.assign ((std::size_t) (2 * b), 0.0);
    slotEnabled = { true, false };
    reset();
}

void PartitionedConvolver::reset() noexcept
{
    for (auto& d : delayLine)
        std::fill (d.begin(), d.end(), std::complex<double> {});
    std::fill (timeBuffer.begin(), timeBuffer.end(), 0.0);
    std::fill (inFifo.begin(), inFifo.end(), 0.0);
    std::fill (history.begin(), history.end(), 0.0);
    for (auto& o : outFifo)
        std::fill (o.begin(), o.end(), 0.0);
    delayHead = 0;
    fifoPos = 0;
    historyPos = 0;
    // With an all-zero history every enabled slot's output (zero) is exact.
    slotValid = slotEnabled;
}

void PartitionedConvolver::setImpulseResponse (int slot, const double* ir, int length) noexcept
{
    const int s = std::clamp (slot, 0, kSlots - 1);
    const int maxLength = partitions * b + (direct ? b : 0);
    const int len = std::clamp (length, 0, maxLength);
    int offset = 0;
    if (direct)
    {
        auto& head = headReversed[(std::size_t) s];
        for (int j = 0; j < b; ++j)
        {
            const int k = b - 1 - j;
            head[(std::size_t) j] = k < len ? ir[k] : 0.0;
        }
        offset = b;
    }
    const int tail = std::max (0, len - offset);
    auto& spectra = irSpectra[(std::size_t) s];
    for (int p = 0; p < partitions; ++p)
    {
        std::fill (loaderScratch.begin(), loaderScratch.end(), 0.0);
        for (int i = 0; i < b; ++i)
        {
            const int k = p * b + i;
            if (k < tail)
                loaderScratch[(std::size_t) i] = ir[offset + k];
        }
        // Partition zero-padded to 2B: the second half stays zero (overlap-save).
        loaderFft->forward (loaderScratch.data(), spectra[(std::size_t) p].data());
    }
    active[(std::size_t) s] = std::max (1, (tail + b - 1) / b);
}

void PartitionedConvolver::process (const double* input, double* out0, double* out1, int count) noexcept
{
    const auto& f0 = outFifo[0];
    const auto& f1 = outFifo[1];
    for (int i = 0; i < count; ++i)
    {
        const double x = input[i];
        double y0 = slotValid[0] ? f0[(std::size_t) fifoPos] : 0.0;
        double y1 = slotValid[1] ? f1[(std::size_t) fifoPos] : 0.0;
        if (direct)
        {
            // Doubled history: the last B inputs are contiguous at history[historyPos + 1 ...].
            history[(std::size_t) historyPos] = x;
            history[(std::size_t) (historyPos + b)] = x;
            const double* window = history.data() + historyPos + 1;
            if (slotEnabled[0])
                y0 += dot (headReversed[0].data(), window, b);
            if (slotEnabled[1])
                y1 += dot (headReversed[1].data(), window, b);
            historyPos = (historyPos + 1) % b;
        }
        if (out0 != nullptr)
            out0[i] = y0;
        if (out1 != nullptr)
            out1[i] = y1;
        inFifo[(std::size_t) fifoPos] = x;
        if (++fifoPos == b)
        {
            fifoPos = 0;
            processBlock();
        }
    }
}

void PartitionedConvolver::processBlock() noexcept
{
    // Slide: previous block | new block.
    std::copy (timeBuffer.begin() + b, timeBuffer.end(), timeBuffer.begin());
    std::copy (inFifo.begin(), inFifo.end(), timeBuffer.begin() + b);
    fft->forward (timeBuffer.data(), spectrum.data());

    delayHead = (delayHead + partitions - 1) % partitions;
    std::copy (spectrum.begin(), spectrum.end(), delayLine[(std::size_t) delayHead].begin());

    for (int s = 0; s < kSlots; ++s)
    {
        if (! slotEnabled[(std::size_t) s])
        {
            slotValid[(std::size_t) s] = false;
            continue;
        }
        std::fill (accumulator.begin(), accumulator.end(), std::complex<double> {});
        const auto& spectra = irSpectra[(std::size_t) s];
        for (int p = 0; p < active[(std::size_t) s]; ++p)
        {
            const auto& xs = delayLine[(std::size_t) ((delayHead + p) % partitions)];
            const auto& h = spectra[(std::size_t) p];
            for (int k = 0; k <= b; ++k)
                accumulator[(std::size_t) k] += xs[(std::size_t) k] * h[(std::size_t) k];
        }
        fft->inverse (accumulator.data(), scratch.data());
        std::copy (scratch.begin() + b, scratch.end(), outFifo[(std::size_t) s].begin()); // keep the last B samples
        slotValid[(std::size_t) s] = true;
    }
}

} // namespace zygote::eq::dsp
