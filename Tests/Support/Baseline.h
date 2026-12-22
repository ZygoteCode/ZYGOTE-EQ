#pragma once

// Bit-exact regression baselines (docs/VALIDATION.md): a scenario renders a deterministic signal
// through the processor and is reduced to a 64-bit FNV-1a hash of the float output bits, plus RMS and
// peak for diagnostics. The expected values live in Tests/Baselines/*.txt, written once from a
// released version with ZYGOTE_EQ_WRITE_BASELINE=1 and compared on every run afterwards: any change
// of the audio output of an existing setting shows up as a failing scenario. The hashes depend on
// the compiler and the CPU instruction set the code is built for, so the comparison runs only on the
// platform the files were written on (MSVC x64); elsewhere the scenarios still run, unchecked.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace zygote::eq::test
{
struct BaselineEntry
{
    std::uint64_t hash = 0;
    double rmsDb = -300.0, peak = 0.0;
};

/** FNV-1a 64 over the bit patterns of the samples, channel-interleaved. */
std::uint64_t hashSamples (const std::vector<float>& left, const std::vector<float>& right);
BaselineEntry summarise (const std::vector<float>& left, const std::vector<float>& right);

/** A baseline file: "name hash rmsDb peak" per line, sorted by name. */
class BaselineFile
{
public:
    /** fileName relative to Tests/Baselines in the source tree. */
    explicit BaselineFile (const std::string& fileName);
    ~BaselineFile();

    /** Writing mode (ZYGOTE_EQ_WRITE_BASELINE=1): records instead of comparing. */
    [[nodiscard]] bool writing() const noexcept { return write; }
    /** True where hashes are comparable (MSVC x64). */
    [[nodiscard]] static bool comparable() noexcept;

    /** Records (writing) or returns the expected entry; found = false if the scenario is new. */
    void record (const std::string& name, const BaselineEntry& e);
    [[nodiscard]] bool expected (const std::string& name, BaselineEntry& out) const;
    [[nodiscard]] std::size_t size() const noexcept { return entries.size(); }

private:
    std::string path;
    bool write = false;
    std::map<std::string, BaselineEntry> entries;
};

} // namespace zygote::eq::test
