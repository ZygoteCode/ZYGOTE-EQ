#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace zygote::eq
{
/** Instances of ZYGOTE EQ in one host process publish their output spectrum here (1/6-octave bands on the scale of the
    graph, SpectrumAnalyzer::bandDb, about 4 times a second, from their service thread), so each instance can show where another one covers it
    (masking). Process-wide and thread-safe; hosts that run every plug-in in its own process (sandboxing)
    simply show no other instance. */
class MaskingRegistry
{
public:
    static constexpr int kBands = 61; // 20 Hz * 2^(k/6), k = 0 .. 60: 20 Hz .. 20.5 kHz

    struct Entry
    {
        std::uint64_t id = 0;
        juce::String name;
        std::array<float, kBands> db {};
        double updated = 0.0; // seconds (juce::Time::getMillisecondCounterHiRes / 1000)
        bool hasSpectrum = false;
    };

    static MaskingRegistry& instance();
    [[nodiscard]] static double bandHz (int k) noexcept { return 20.0 * std::pow (2.0, k / 6.0); }

    std::uint64_t join (const juce::String& name);
    void leave (std::uint64_t id);
    void rename (std::uint64_t id, const juce::String& name);
    void publish (std::uint64_t id, const std::array<float, kBands>& db);
    /** Every other instance that published within maxAgeSeconds (requireSpectrum false: every other
        instance, published or not, e.g. to offer them in a menu). */
    [[nodiscard]] std::vector<Entry> others (std::uint64_t self, double maxAgeSeconds = 3.0, bool requireSpectrum = true) const;
    [[nodiscard]] bool find (std::uint64_t id, Entry& out) const;

    /** Editors showing masking: instances analyse and publish their spectrum only while some editor looks. */
    void addViewer() noexcept { viewers.fetch_add (1); }
    void removeViewer() noexcept { viewers.fetch_sub (1); }
    [[nodiscard]] bool watched() const noexcept { return viewers.load (std::memory_order_relaxed) > 0; }

private:
    mutable std::mutex lock;
    std::vector<Entry> entries;
    std::uint64_t next = 1;
    std::atomic<int> viewers { 0 };
};

} // namespace zygote::eq
