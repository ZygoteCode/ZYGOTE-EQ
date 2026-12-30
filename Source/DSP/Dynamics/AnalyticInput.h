#pragma once

#include "DSP/Dynamics/PhaseSplitter.h"

#include <vector>

namespace zygote::eq::dsp
{
/** The input of the detectors as an analytic signal, with its recent past: frames of four numbers (left real, left
    imaginary, right real, right imaginary). A band that looks ahead less than the others reads a little behind. */
class AnalyticInput
{
public:
    static constexpr int kLanes = 4;

    void prepare (double sampleRate, int maxBehind)
    {
        for (auto& s : splitters)
            s.prepare (sampleRate);
        int size = 64;
        while (size < maxBehind + 64)
            size <<= 1;
        ring.assign ((std::size_t) (size * kLanes), 0.0);
        mask = size - 1;
        write = 0;
    }
    void reset() noexcept
    {
        for (auto& s : splitters)
            s.reset();
        std::fill (ring.begin(), ring.end(), 0.0);
        write = 0;
    }
    /** right may be null (mono): its two numbers repeat the left ones. n <= 32. */
    void push (const double* left, const double* right, int n) noexcept
    {
        double frames[32 * kLanes];
        splitters[0].process (left, frames, kLanes, n);
        if (right != nullptr)
            splitters[1].process (right, frames + 2, kLanes, n);
        else
            for (int i = 0; i < n; ++i)
            {
                frames[i * kLanes + 2] = frames[i * kLanes];
                frames[i * kLanes + 3] = frames[i * kLanes + 1];
            }
        for (int i = 0; i < n; ++i)
        {
            double* to = ring.data() + (std::size_t) (write * kLanes);
            for (int k = 0; k < kLanes; ++k)
                to[k] = frames[i * kLanes + k];
            write = (write + 1) & mask;
        }
    }
    /** The last n frames pushed, as they were `behind` samples earlier. */
    void read (double* frames, int behind, int n) const noexcept
    {
        int at = (write - n - behind) & mask;
        for (int i = 0; i < n; ++i)
        {
            const double* from = ring.data() + (std::size_t) (at * kLanes);
            for (int k = 0; k < kLanes; ++k)
                frames[i * kLanes + k] = from[k];
            at = (at + 1) & mask;
        }
    }

private:
    std::array<PhaseSplitter, 2> splitters;
    std::vector<double> ring;
    int mask = 0, write = 0;
};

} // namespace zygote::eq::dsp
