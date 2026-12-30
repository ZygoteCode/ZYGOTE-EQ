#include "Support/Baseline.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifndef ZYGOTE_EQ_SOURCE_DIR
    #error "ZYGOTE_EQ_SOURCE_DIR must point at the source tree"
#endif

namespace zygote::eq::test
{
namespace
{
/** The fields of a line are separated by spaces, so a name has none. */
std::string key (std::string name)
{
    std::replace (name.begin(), name.end(), ' ', '_');
    return name;
}
} // namespace

std::uint64_t hashSamples (const std::vector<float>& left, const std::vector<float>& right)
{
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&h] (float v) {
        std::uint32_t bits = 0;
        std::memcpy (&bits, &v, sizeof (bits));
        for (int b = 0; b < 4; ++b)
        {
            h ^= (bits >> (8 * b)) & 0xffu;
            h *= 1099511628211ull;
        }
    };
    const std::size_t n = std::max (left.size(), right.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        mix (i < left.size() ? left[i] : 0.0f);
        mix (i < right.size() ? right[i] : 0.0f);
    }
    return h;
}

BaselineEntry summarise (const std::vector<float>& left, const std::vector<float>& right)
{
    BaselineEntry e;
    e.hash = hashSamples (left, right);
    double sum = 0.0, peak = 0.0;
    std::size_t count = 0;
    for (const auto* ch : { &left, &right })
        for (float v : *ch)
        {
            sum += (double) v * v;
            peak = std::max (peak, (double) std::abs (v));
            ++count;
        }
    e.rmsDb = count > 0 && sum > 0.0 ? 10.0 * std::log10 (sum / (double) count) : -300.0;
    e.peak = peak;
    return e;
}

bool BaselineFile::comparable() noexcept
{
#if defined(_MSC_VER) && defined(_M_X64)
    return true;
#else
    return false;
#endif
}

BaselineFile::BaselineFile (const std::string& fileName)
    : path (std::string (ZYGOTE_EQ_SOURCE_DIR) + "/Tests/Baselines/" + fileName)
{
#if defined(_MSC_VER)
    char* env = nullptr;
    std::size_t length = 0;
    write = _dupenv_s (&env, &length, "ZYGOTE_EQ_WRITE_BASELINE") == 0 && env != nullptr && std::string (env) == "1";
    std::free (env);
#else
    const char* env = std::getenv ("ZYGOTE_EQ_WRITE_BASELINE");
    write = env != nullptr && std::string (env) == "1";
#endif
    if (write)
        return;
    std::ifstream in (path);
    std::string line;
    while (std::getline (in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream fields (line);
        std::string name, hash;
        BaselineEntry e;
        if (fields >> name >> hash >> e.rmsDb >> e.peak)
        {
            e.hash = std::strtoull (hash.c_str(), nullptr, 16);
            entries[name] = e;
        }
    }
}

BaselineFile::~BaselineFile()
{
    if (! write)
        return;
    std::ofstream out (path, std::ios::trunc);
    out << "# ZYGOTE EQ bit-exact baseline: scenario, FNV-1a 64 of the float output, RMS (dB), peak.\n"
        << "# Written with ZYGOTE_EQ_WRITE_BASELINE=1 (MSVC x64). Do not edit by hand.\n";
    for (const auto& [name, e] : entries)
    {
        char hash[32];
        std::snprintf (hash, sizeof (hash), "%016llx", (unsigned long long) e.hash);
        char rest[64];
        std::snprintf (rest, sizeof (rest), " %.6f %.9g", e.rmsDb, e.peak);
        out << name << ' ' << hash << rest << '\n';
    }
}

void BaselineFile::record (const std::string& name, const BaselineEntry& e)
{
    entries[key (name)] = e;
}

bool BaselineFile::expected (const std::string& name, BaselineEntry& out) const
{
    const auto it = entries.find (key (name));
    if (it == entries.end())
        return false;
    out = it->second;
    return true;
}

} // namespace zygote::eq::test
