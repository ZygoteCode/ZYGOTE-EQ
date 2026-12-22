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

/** Phase strategy (docs/PHASE_BEHAVIOUR.md). Minimum = IIR, zero latency; Linear = FIR from the
    same magnitude, latency N/2; Natural (0.6.0) = FIR of the analog prototype's magnitude and phase
    (no cramping near Nyquist), latency 64 samples at 44.1-48 kHz. Mixed exists in the DSP library
    (FirDesigner) but is not offered by the plugin (patent notes, docs/DEVELOPMENT_ROADMAP.md). */
enum class PhaseMode : int
{
    Minimum = 0,
    Linear,
    Mixed,
    Natural,
    Count
};

/** Character modes (0.6.0): analog-style saturation after the curve (DSP/Character/Saturator.h). Clean leaves
    the signal untouched (bit-exact: the stage does not run). */
enum class CharacterMode : int
{
    Clean = 0,
    Subtle, // tanh, symmetric: odd harmonics, very soft
    Warm,   // biased tanh, asymmetric: second harmonic first (tube-like)
    Tape,   // arctangent with high-frequency pre-emphasis: highs saturate first
    Count
};

inline constexpr int kNumCharacterModes = static_cast<int> (CharacterMode::Count);

/** The modes the FIR engine plays (linear and natural phase). */
[[nodiscard]] constexpr bool isFirPhase (PhaseMode m) noexcept { return m == PhaseMode::Linear || m == PhaseMode::Natural; }

/** FIR length of the linear-phase mode: 4096 / 8192 / 16384 / 32768 taps at 44.1-48 kHz (same time
    span at higher rates). */
enum class LinearQuality : int
{
    Standard = 0,
    High,
    Max,
    Ultra,
    Low,    // 0.6.0: shorter FIRs, lower latency (appended: stored indices keep their meaning)
    Lower,
    Lowest,
    Count
};

/** Intelligent gain compensation (docs/MATHEMATICAL_MODEL.md section 9.2). */
enum class GainCompMode : int
{
    Off = 0,
    Curve,   // predicted on a reference spectrum (f^-1.5, 60 Hz high-pass)
    Program, // predicted on the long-term spectrum of the input
    Count
};

inline constexpr int kNumStereoModes = static_cast<int> (StereoMode::Count);
inline constexpr int kNumPhaseModes = static_cast<int> (PhaseMode::Count);
inline constexpr int kNumLinearQualities = static_cast<int> (LinearQuality::Count);
inline constexpr int kNumGainCompModes = static_cast<int> (GainCompMode::Count);
inline constexpr int kNumAdaptiveBands = 4;
const char* stereoModeName (StereoMode mode) noexcept;
const char* phaseModeName (PhaseMode mode) noexcept;

/** One band of the Adaptive Spectral EQ (docs/MATHEMATICAL_MODEL.md section 9.1). */
struct AdaptiveSettings
{
    bool enabled = false;
    double frequency = 1000.0;
    double q = 4.0;
    double thresholdDb = 3.0;     // relative: dB above the neighbourhood; absolute: dBFS
    double rangeDb = 6.0;         // 0 .. 24
    bool boost = false;           // false: cut above the threshold; true: boost below it
    bool relative = true;
    double attackMs = 5.0;        // 0.5 .. 100
    double releaseMs = 120.0;     // 10 .. 2000
    double sensitivity = 1.0;     // knee width W = 6 dB / sensitivity (0.25 .. 4)
    StereoMode stereo = StereoMode::Stereo; // channels the band detects from and acts on
    bool sidechain = false;       // detect from the sidechain input (routed by stereo) instead of the band input
    bool focused = false;         // relative detection: detector at 2 Q, flanks at least an octave away (0.5.0); false = 0.4.0

    bool operator== (const AdaptiveSettings&) const = default;
};

/** Stereo placement of one fader (0.5.0): Global follows the equalizer's stereo mode. */
enum class FaderRoute : int
{
    Global = 0,
    Stereo,
    Mid,
    Side,
    Left,
    Right,
    Count
};
inline constexpr int kNumFaderRoutes = static_cast<int> (FaderRoute::Count);

/** Detection of the dynamic faders (DynamicFaders). */
enum class DynamicDetection : int
{
    Relative = 0, // the band against its neighbours an octave away
    Temporal,     // the band against its own level over the last seconds
    Absolute,     // the band level in dBFS
    Count
};
inline constexpr int kNumDynamicDetections = static_cast<int> (DynamicDetection::Count);

/** Settings shared by every dynamic fader (0.5.0); each fader has its own range (EqParameters::dynamicRange). */
struct DynamicSettings
{
    bool enabled = false;
    DynamicDetection detection = DynamicDetection::Temporal;
    double thresholdDb = 3.0;  // in the detection's units (dB relative, or dBFS)
    double attackMs = 10.0;    // 0.5 .. 100
    double releaseMs = 150.0;  // 10 .. 2000
    double sensitivity = 1.0;  // knee W = 6 dB / sensitivity (0.25 .. 4)
    bool sidechain = false;    // detect from the sidechain (routed by the stereo mode) instead of the input

    bool operator== (const DynamicSettings&) const = default;
};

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
    LinearQuality linearQuality = LinearQuality::High;
    GainCompMode gainComp = GainCompMode::Off;
    bool gainCompLoudness = true; // K-weighted (loudness) rather than plain power (RMS)
    std::array<AdaptiveSettings, kNumAdaptiveBands> adaptive {};
    DynamicSettings dynamics {};
    std::array<std::array<double, kMaxBands>, kNumLayouts> dynamicRange {}; // dB per fader and layout (0 = static)
    std::array<std::array<FaderRoute, kMaxBands>, kNumLayouts> routes {};   // stereo placement per fader and layout

    /** Where a fader of the active layout acts: its own placement, or the stereo mode for Global. */
    [[nodiscard]] StereoMode routeOf (int band) const noexcept
    {
        const auto r = routes[(std::size_t) static_cast<int> (layout)][(std::size_t) band];
        return r == FaderRoute::Global ? stereo : static_cast<StereoMode> (static_cast<int> (r) - 1);
    }
    /** Some fader of the active layout acts somewhere else than the stereo mode (per-fader placement in use). */
    [[nodiscard]] bool hasRoutedFaders() const noexcept;
    bool bypass = false;
    CharacterMode character = CharacterMode::Clean; // 0.6.0
    double driveDb = 0.0;                           // 0 to 24 dB

    [[nodiscard]] const std::array<double, kMaxBands>& activeGains() const noexcept
    {
        return gains[(std::size_t) static_cast<int> (layout)];
    }
};

inline constexpr double kMaxSliderDb = 18.0;

/** The curve of one stereo placement: the faders placed there (others at 0 dB); the pass filters stay
    with the stereo mode's own group. */
inline EqParameters placementGroup (const EqParameters& p, StereoMode route) noexcept
{
    EqParameters q = p;
    auto& g = q.gains[(std::size_t) static_cast<int> (p.layout)];
    for (int b = 0; b < bandLayout (p.layout).numBands; ++b)
        if (p.routeOf (b) != route)
            g[(std::size_t) b] = 0.0;
    if (route != p.stereo)
        q.hpOn = q.lpOn = false;
    q.stereo = route;
    return q;
}

/** Surround (0.6.0): the settings of a channel without a partner (centre, LFE, a height or ambisonic channel).
    The stereo modes act on channel pairs, and a lone channel belongs to their mid signal only: faders, pass
    filters and adaptive bands placed on the side, left or right signal leave it alone; the rest acts on it. */
inline EqParameters loneChannelParameters (const EqParameters& p) noexcept
{
    EqParameters q = p;
    const auto li = (std::size_t) static_cast<int> (p.layout);
    auto acts = [] (StereoMode m) { return m == StereoMode::Stereo || m == StereoMode::Mid; };
    for (int b = 0; b < bandLayout (p.layout).numBands; ++b)
        if (! acts (p.routeOf (b)))
        {
            q.gains[li][(std::size_t) b] = 0.0;
            q.dynamicRange[li][(std::size_t) b] = 0.0;
        }
    if (! acts (p.stereo))
        q.hpOn = q.lpOn = false;
    for (auto& a : q.adaptive)
        if (! acts (a.stereo))
            a.enabled = false;
        else
            a.stereo = StereoMode::Stereo;
    q.stereo = StereoMode::Stereo;
    for (auto& r : q.routes[li])
        r = FaderRoute::Global;
    return q;
}

inline bool EqParameters::hasRoutedFaders() const noexcept
{
    const int n = bandLayout (layout).numBands;
    for (int b = 0; b < n; ++b)
        if (routeOf (b) != stereo)
            return true;
    return false;
}

} // namespace zygote::eq::dsp
