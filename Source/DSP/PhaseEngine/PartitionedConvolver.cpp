#include "DSP/PhaseEngine/PartitionedConvolver.h"

#include <algorithm>

namespace zygote::eq::dsp
{
void PartitionedConvolver::prepare (int blockSize, int maxImpulseLength)
{
    int order = 4;
    while ((1 << order) < std::max (16, blockSize))
        ++order;
    b = 1 << order;
    partitions = std::max (1, (maxImpulseLength + b - 1) / b);
    active = 1;
    fft = std::make_unique<RealFft> (order + 1); // size 2B
    irSpectra.assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
    delayLine.assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
    timeBuffer.assign ((std::size_t) (2 * b), 0.0);
    spectrum.assign ((std::size_t) b + 1, {});
    accumulator.assign ((std::size_t) b + 1, {});
    inFifo.assign ((std::size_t) b, 0.0);
    outFifo.assign ((std::size_t) b, 0.0);
    scratch.assign ((std::size_t) (2 * b), 0.0);
    reset();
}

void PartitionedConvolver::reset() noexcept
{
    for (auto& d : delayLine)
        std::fill (d.begin(), d.end(), std::complex<double> {});
    std::fill (timeBuffer.begin(), timeBuffer.end(), 0.0);
    std::fill (inFifo.begin(), inFifo.end(), 0.0);
    std::fill (outFifo.begin(), outFifo.end(), 0.0);
    delayHead = 0;
    fifoPos = 0;
}

void PartitionedConvolver::setImpulseResponse (const double* ir, int length) noexcept
{
    const int len = std::clamp (length, 0, partitions * b);
    active = std::max (1, (len + b - 1) / b);
    for (int p = 0; p < partitions; ++p)
    {
        std::fill (scratch.begin(), scratch.end(), 0.0);
        for (int i = 0; i < b; ++i)
        {
            const int k = p * b + i;
            if (k < len)
                scratch[(std::size_t) i] = ir[k];
        }
        // Partition zero-padded to 2B: the second half stays zero (overlap-save).
        fft->forward (scratch.data(), irSpectra[(std::size_t) p].data());
    }
}

void PartitionedConvolver::process (const double* input, double* output, int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        inFifo[(std::size_t) fifoPos] = input[i];
        output[i] = outFifo[(std::size_t) fifoPos];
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

    std::fill (accumulator.begin(), accumulator.end(), std::complex<double> {});
    for (int p = 0; p < active; ++p)
    {
        const auto& x = delayLine[(std::size_t) ((delayHead + p) % partitions)];
        const auto& h = irSpectra[(std::size_t) p];
        for (int k = 0; k <= b; ++k)
            accumulator[(std::size_t) k] += x[(std::size_t) k] * h[(std::size_t) k];
    }
    fft->inverse (accumulator.data(), scratch.data());
    std::copy (scratch.begin() + b, scratch.end(), outFifo.begin()); // overlap-save: keep the last B samples
}

} // namespace zygote::eq::dsp
