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
    fft = std::make_unique<RealFft> (order + 1); // size 2B
    loaderFft = std::make_unique<RealFft> (order + 1);
    for (int s = 0; s < kSlots; ++s)
    {
        irSpectra[(std::size_t) s].assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
        outFifo[(std::size_t) s].assign ((std::size_t) b, 0.0);
        active[(std::size_t) s] = 1;
    }
    delayLine.assign ((std::size_t) partitions, std::vector<std::complex<double>> ((std::size_t) b + 1));
    timeBuffer.assign ((std::size_t) (2 * b), 0.0);
    spectrum.assign ((std::size_t) b + 1, {});
    accumulator.assign ((std::size_t) b + 1, {});
    inFifo.assign ((std::size_t) b, 0.0);
    scratch.assign ((std::size_t) (2 * b), 0.0);
    loaderScratch.assign ((std::size_t) (2 * b), 0.0);
    slotEnabled = { true, false };
    reset();
}

void PartitionedConvolver::reset() noexcept
{
    for (auto& d : delayLine)
        std::fill (d.begin(), d.end(), std::complex<double> {});
    std::fill (timeBuffer.begin(), timeBuffer.end(), 0.0);
    std::fill (inFifo.begin(), inFifo.end(), 0.0);
    for (auto& o : outFifo)
        std::fill (o.begin(), o.end(), 0.0);
    delayHead = 0;
    fifoPos = 0;
    // With an all-zero history every enabled slot's output (zero) is exact.
    slotValid = slotEnabled;
}

void PartitionedConvolver::setImpulseResponse (int slot, const double* ir, int length) noexcept
{
    const int s = std::clamp (slot, 0, kSlots - 1);
    const int len = std::clamp (length, 0, partitions * b);
    auto& spectra = irSpectra[(std::size_t) s];
    for (int p = 0; p < partitions; ++p)
    {
        std::fill (loaderScratch.begin(), loaderScratch.end(), 0.0);
        for (int i = 0; i < b; ++i)
        {
            const int k = p * b + i;
            if (k < len)
                loaderScratch[(std::size_t) i] = ir[k];
        }
        // Partition zero-padded to 2B: the second half stays zero (overlap-save).
        loaderFft->forward (loaderScratch.data(), spectra[(std::size_t) p].data());
    }
    active[(std::size_t) s] = std::max (1, (len + b - 1) / b);
}

void PartitionedConvolver::process (const double* input, double* out0, double* out1, int count) noexcept
{
    const auto& f0 = outFifo[0];
    const auto& f1 = outFifo[1];
    for (int i = 0; i < count; ++i)
    {
        inFifo[(std::size_t) fifoPos] = input[i];
        if (out0 != nullptr)
            out0[i] = slotValid[0] ? f0[(std::size_t) fifoPos] : 0.0;
        if (out1 != nullptr)
            out1[i] = slotValid[1] ? f1[(std::size_t) fifoPos] : 0.0;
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
            const auto& x = delayLine[(std::size_t) ((delayHead + p) % partitions)];
            const auto& h = spectra[(std::size_t) p];
            for (int k = 0; k <= b; ++k)
                accumulator[(std::size_t) k] += x[(std::size_t) k] * h[(std::size_t) k];
        }
        fft->inverse (accumulator.data(), scratch.data());
        std::copy (scratch.begin() + b, scratch.end(), outFifo[(std::size_t) s].begin()); // keep the last B samples
        slotValid[(std::size_t) s] = true;
    }
}

} // namespace zygote::eq::dsp
