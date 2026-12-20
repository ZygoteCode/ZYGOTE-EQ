#pragma once

#include "DSP/ZPBA/BandLayout.h"
#include "DSP/ZPBA/GraphicSolver.h"

#include <array>

namespace zygote::eq::dsp
{
/** Which part of a stereo signal the equalizer processes; the rest passes unchanged (delayed by
    the same latency). Mono inputs are always processed. */
enum class StereoMode : int
{
    Stereo = 0,
    Mid,
    Side,
    Left,
    Right,
    Count
};

/** Phase strategy (docs/PHASE_BEHAVIOUR.md). Minimum = IIR, zero latency. */
enum class PhaseMode : int
{
    Minimum = 0,
    Linear,
    Mixed,
    Count
};

inline constexpr int kNumStereoModes = static_cast<int> (StereoMode::Count);
inline constexpr int kNumPhaseModes = static_cast<int> (PhaseMode::Count);
const char* stereoModeName (StereoMode mode) noexcept;
const char* phaseModeName (PhaseMode mode) noexcept;

/** User-facing equalizer settings in natural units. Every layout keeps its own slider set, so
    automation of one layout never changes another. */
struct EqParameters
{
    LayoutId layout = LayoutId::Third31;
    BandMode mode = BandMode::Precision;
    std::array<std::array<double, kMaxBands>, kNumLayouts> gains {}; // dB, per layout
    double width = 1.0;       // Musical bandwidth factor, 0.5 .. 2
    double scale = 1.0;       // curve scale (global depth), 0 .. 2

    bool   hpOn = false;
    double hpFreq = 30.0;     // Hz
    int    hpSlope = 12;      // dB/octave, 6 .. 48
    bool   lpOn = false;
    double lpFreq = 18000.0;  // Hz
    int    lpSlope = 12;

    double inputGainDb = 0.0;
    double outputGainDb = 0.0;
    StereoMode stereo = StereoMode::Stereo;
    PhaseMode phase = PhaseMode::Minimum;
    bool bypass = false;

    [[nodiscard]] const std::array<double, kMaxBands>& activeGains() const noexcept
    {
        return gains[(std::size_t) static_cast<int> (layout)];
    }
};

inline constexpr double kMaxSliderDb = 18.0;

} // namespace zygote::eq::dsp
