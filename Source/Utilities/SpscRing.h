#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace zygote::eq
{
/** Single-producer / single-consumer ring of float samples (audio thread -> GUI thread).
    Wait-free on both sides; the producer drops samples that do not fit instead of overwriting
    data the consumer may be reading. Capacity is a power of two, allocated in prepare().
    Indices are unsigned 32-bit counters: their difference stays correct across wrap-around. */
class SpscRing
{
public:
    void prepare (int minimumCapacity)
    {
        std::uint32_t cap = 1;
        while (cap < (std::uint32_t) std::max (1, minimumCapacity))
            cap <<= 1;
        buffer.assign (cap, 0.0f);
        mask = cap - 1;
        writeIndex.store (0);
        readIndex.store (0);
    }

    /** Producer side (audio thread). Returns the number of samples stored. */
    int push (const float* data, int count) noexcept
    {
        if (buffer.empty() || count <= 0)
            return 0;
        const std::uint32_t w = writeIndex.load (std::memory_order_relaxed);
        const std::uint32_t r = readIndex.load (std::memory_order_acquire);
        const std::uint32_t free = (std::uint32_t) buffer.size() - (w - r);
        const std::uint32_t n = std::min ((std::uint32_t) count, free);
        for (std::uint32_t i = 0; i < n; ++i)
            buffer[(w + i) & mask] = data[i];
        writeIndex.store (w + n, std::memory_order_release);
        return (int) n;
    }

    /** Consumer side (GUI thread). Returns the number of samples read. */
    int pop (float* out, int maxCount) noexcept
    {
        if (buffer.empty() || maxCount <= 0)
            return 0;
        const std::uint32_t r = readIndex.load (std::memory_order_relaxed);
        const std::uint32_t w = writeIndex.load (std::memory_order_acquire);
        const std::uint32_t n = std::min ((std::uint32_t) maxCount, w - r);
        for (std::uint32_t i = 0; i < n; ++i)
            out[i] = buffer[(r + i) & mask];
        readIndex.store (r + n, std::memory_order_release);
        return (int) n;
    }

    [[nodiscard]] int available() const noexcept
    {
        return (int) (writeIndex.load (std::memory_order_acquire) - readIndex.load (std::memory_order_relaxed));
    }

private:
    std::vector<float> buffer;
    std::uint32_t mask = 0;
    std::atomic<std::uint32_t> writeIndex { 0 }, readIndex { 0 };
};

} // namespace zygote::eq
