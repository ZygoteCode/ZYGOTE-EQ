#include "PluginProcessor/MaskingRegistry.h"

namespace zygote::eq
{
MaskingRegistry& MaskingRegistry::instance()
{
    static MaskingRegistry registry;
    return registry;
}

std::uint64_t MaskingRegistry::join (const juce::String& name)
{
    std::lock_guard<std::mutex> l (lock);
    Entry e;
    e.id = next++;
    e.name = name.isNotEmpty() ? name : "ZYGOTE EQ " + juce::String ((juce::int64) e.id);
    entries.push_back (e);
    return e.id;
}

void MaskingRegistry::leave (std::uint64_t id)
{
    std::lock_guard<std::mutex> l (lock);
    entries.erase (std::remove_if (entries.begin(), entries.end(), [id] (const Entry& e) { return e.id == id; }), entries.end());
}

void MaskingRegistry::rename (std::uint64_t id, const juce::String& name)
{
    std::lock_guard<std::mutex> l (lock);
    for (auto& e : entries)
        if (e.id == id && name.isNotEmpty())
            e.name = name;
}

void MaskingRegistry::publish (std::uint64_t id, const std::array<float, kBands>& db)
{
    std::lock_guard<std::mutex> l (lock);
    for (auto& e : entries)
        if (e.id == id)
        {
            e.db = db;
            e.updated = juce::Time::getMillisecondCounterHiRes() * 1.0e-3;
            e.hasSpectrum = true;
        }
}

std::vector<MaskingRegistry::Entry> MaskingRegistry::others (std::uint64_t self, double maxAgeSeconds, bool requireSpectrum) const
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 1.0e-3;
    std::lock_guard<std::mutex> l (lock);
    std::vector<Entry> out;
    for (const auto& e : entries)
        if (e.id != self && (! requireSpectrum || (e.hasSpectrum && now - e.updated <= maxAgeSeconds)))
            out.push_back (e);
    return out;
}

bool MaskingRegistry::find (std::uint64_t id, Entry& out) const
{
    std::lock_guard<std::mutex> l (lock);
    for (const auto& e : entries)
        if (e.id == id)
        {
            out = e;
            return true;
        }
    return false;
}

} // namespace zygote::eq
