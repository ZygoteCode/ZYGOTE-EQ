#pragma once

#include "DSP/Core/MathUtils.h"

#include <array>

namespace zygote::eq::dsp
{
/** Free bands of the equalizer (docs/GRAPH_EQ.md): each one is a point on the graph. */
inline constexpr int kNumBands = 32;

inline constexpr double kMinBandHz = 10.0, kMaxBandHz = 30000.0;
inline constexpr double kMaxBandGainDb = 30.0;
inline constexpr double kMinBandQ = 0.1, kMaxBandQ = 40.0;

/** What a band does to the spectrum around its frequency. The order is stored by hosts: append only. */
enum class BandShape : int
{
    Bell = 0,
    LowShelf,
    HighShelf,
    LowCut,
    HighCut,
    Notch,
    BandPass,
    Tilt,     // lows and highs move in opposite directions around the frequency (+-gain)
    FlatTilt, // a straight line over the whole spectrum: gain dB over five octaves
    AllPass,  // phase only
    Count
};
inline constexpr int kNumBandShapes = static_cast<int> (BandShape::Count);

/** The shape has a gain (and can therefore be dynamic). */
[[nodiscard]] constexpr bool shapeHasGain (BandShape s) noexcept
{
    return s == BandShape::Bell || s == BandShape::LowShelf || s == BandShape::HighShelf || s == BandShape::Tilt || s == BandShape::FlatTilt;
}
[[nodiscard]] constexpr bool shapeIsCut (BandShape s) noexcept { return s == BandShape::LowCut || s == BandShape::HighCut; }
/** Bell, notch and band-pass are made of second-order steps (12 dB/oct); the others of first-order ones. */
[[nodiscard]] constexpr int slopeStep (BandShape s) noexcept
{
    return s == BandShape::Bell || s == BandShape::Notch || s == BandShape::BandPass ? 12 : 6;
}
inline constexpr int kMaxSlope = 96;
/** The slope a shape really uses for a requested one: a multiple of its step, 6 (or 12) to 96 dB/oct. */
[[nodiscard]] constexpr int effectiveSlope (BandShape s, int slope) noexcept
{
    const int step = slopeStep (s);
    const int k = (slope + step / 2) / step;
    return (k < 1 ? 1 : (k > kMaxSlope / step ? kMaxSlope / step : k)) * step;
}
/** The slope is a choice for this shape (a flat tilt is a straight line). */
[[nodiscard]] constexpr bool shapeHasSlope (BandShape s) noexcept { return s != BandShape::FlatTilt; }

/** The sharpest setting that means something for a shape: a resonance of +12 dB on a shelf, +15 dB on a cut. */
[[nodiscard]] constexpr double maxQFor (BandShape s) noexcept
{
    return s == BandShape::LowShelf || s == BandShape::HighShelf || s == BandShape::Tilt ? 4.0 : (shapeIsCut (s) ? 6.0 : kMaxBandQ);
}
/** Q matters for this shape and slope (first-order filters have none, a flat tilt is a line). */
[[nodiscard]] constexpr bool shapeHasQ (BandShape s, int slope) noexcept
{
    return s != BandShape::FlatTilt && effectiveSlope (s, slope) > 6;
}

/** Which part of a stereo signal a band acts on. Mono inputs are always processed. */
enum class StereoMode : int
{
    Stereo = 0,
    Mid,
    Side,
    Left,
    Right,
    Count
};
inline constexpr int kNumStereoModes = static_cast<int> (StereoMode::Count);

/** When a dynamic band acts (docs/MATHEMATICAL_MODEL.md section 9). */
enum class BandDetection : int
{
    Auto = 0, // the band against its own level over the last seconds: no threshold to set
    Relative, // the band against its neighbourhood (dB): resonances, independent of the level
    Fixed,    // the band level against a threshold in dBFS
    Count
};
inline constexpr int kNumBandDetections = static_cast<int> (BandDetection::Count);

/** How a dynamic band works on the frequencies it covers. */
enum class BandSpectral : int
{
    Off = 0, // the whole band moves
    Wide,    // only what stands out moves: a third of an octave around it,
    Medium,  // a sixth,
    Narrow,  // a twelfth
    Count
};
inline constexpr int kNumBandSpectrals = static_cast<int> (BandSpectral::Count);

struct BandSettings
{
    bool used = false; // the point exists
    bool on = true;    // and is not bypassed
    double frequency = 1000.0;
    double gainDb = 0.0;
    double q = 1.0;
    BandShape shape = BandShape::Bell;
    int slope = 12; // dB/oct
    StereoMode placement = StereoMode::Stereo;

    double rangeDb = 0.0;       // dynamic range: how far the band moves when it acts (0: static)
    BandDetection detection = BandDetection::Auto;
    double thresholdDb = -30.0; // Fixed: dBFS; Relative: dB above the neighbourhood; Auto: unused
    double attackMs = 10.0;     // 0.5 .. 200
    double releaseMs = 120.0;   // 10 .. 2000
    bool sidechain = false;     // detect from the sidechain input

    // Since 0.8.0 (docs/DYNAMIC_EQ.md).
    bool classic = false;       // the dynamics of 0.7.0, for the sessions made with it; nothing below applies
    bool autoTime = true;       // attack and release follow the frequency and the sound; the two times above are unused
    double speed = 1.0;         // automatic times: 1/8 .. 8 times as fast
    double steepness = 0.75;    // dB of change per dB over the threshold: 1 - 1 / ratio (0.75: 4:1)
    double offsetDb = 0.0;      // Auto: dB added to the automatic threshold
    bool freeDetection = false; // the detector listens between the two frequencies below, not at the band
    double detectLowHz = 200.0, detectHighHz = 2000.0;
    BandSpectral spectral = BandSpectral::Off;

    [[nodiscard]] bool active() const noexcept { return used && on; }
    [[nodiscard]] bool dynamic() const noexcept { return active() && rangeDb != 0.0 && shapeHasGain (shape); }
    bool operator== (const BandSettings&) const = default;
};

/** The static part of two bands gives the same filter. */
[[nodiscard]] inline bool sameStatic (const BandSettings& a, const BandSettings& b) noexcept
{
    if (! a.active() && ! b.active())
        return true;
    return a.active() == b.active() && a.frequency == b.frequency && a.gainDb == b.gainDb && a.q == b.q && a.shape == b.shape
           && a.slope == b.slope && a.placement == b.placement;
}

/** How the gains of the points become filters. */
enum class GainModel : int
{
    Sum = 0,      // every point is one filter with its own gain; neighbouring bands add up (the usual parametric EQ)
    Proportional, // bells widen for small gains and narrow for large ones (classic console behaviour)
    Exact,        // ZPBA: the filters are solved so that the curve passes through every point
    Count
};
inline constexpr int kNumGainModels = static_cast<int> (GainModel::Count);

/** Phase strategy (docs/PHASE_BEHAVIOUR.md). Minimum = IIR, zero latency; Linear = FIR from the
    same magnitude, latency N/2; Natural = FIR of the analog prototype's magnitude and phase (no
    cramping near Nyquist), latency 64 samples at 44.1-48 kHz. Mixed exists in the DSP library
    (FirDesigner) but is not offered by the plug-in. */
enum class PhaseMode : int
{
    Minimum = 0,
    Linear,
    Mixed,
    Natural,
    Count
};
inline constexpr int kNumPhaseModes = static_cast<int> (PhaseMode::Count);

/** The modes the FIR engine plays (linear and natural phase). */
[[nodiscard]] constexpr bool isFirPhase (PhaseMode m) noexcept { return m == PhaseMode::Linear || m == PhaseMode::Natural; }

/** Character modes: analog-style saturation after the curve (DSP/Character/Saturator.h). Clean leaves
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

/** FIR length of the linear-phase mode: 4096 / 8192 / 16384 / 32768 taps at 44.1-48 kHz (same time
    span at higher rates); the shorter ones were appended later (stored indices keep their meaning). */
enum class LinearQuality : int
{
    Standard = 0,
    High,
    Max,
    Ultra,
    Low,
    Lower,
    Lowest,
    Count
};
inline constexpr int kNumLinearQualities = static_cast<int> (LinearQuality::Count);

/** Intelligent gain compensation (docs/MATHEMATICAL_MODEL.md section 9.2). */
enum class GainCompMode : int
{
    Off = 0,
    Curve,   // predicted on a reference spectrum (f^-1.5, 60 Hz high-pass)
    Program, // predicted on the long-term spectrum of the input
    Count
};
inline constexpr int kNumGainCompModes = static_cast<int> (GainCompMode::Count);

const char* bandShapeName (BandShape shape) noexcept;
const char* stereoModeName (StereoMode mode) noexcept;
const char* phaseModeName (PhaseMode mode) noexcept;
const char* gainModelName (GainModel model) noexcept;

/** User-facing equalizer settings in natural units. */
struct EqParameters
{
    std::array<BandSettings, kNumBands> bands {};
    GainModel model = GainModel::Sum;
    double scale = 1.0; // multiplies the gain and the dynamic range of every band, 0 .. 2

    double inputGainDb = 0.0;
    double outputGainDb = 0.0;
    PhaseMode phase = PhaseMode::Minimum;
    LinearQuality linearQuality = LinearQuality::High;
    GainCompMode gainComp = GainCompMode::Off;
    bool gainCompLoudness = true; // K-weighted (loudness) rather than plain power (RMS)
    bool bypass = false;
    CharacterMode character = CharacterMode::Clean;
    double driveDb = 0.0; // 0 to 24 dB

    [[nodiscard]] bool anyActive() const noexcept
    {
        for (const auto& b : bands)
            if (b.active())
                return true;
        return false;
    }
    /** Some active band acts on less than the whole stereo signal. */
    [[nodiscard]] bool hasPlacedBands() const noexcept
    {
        for (const auto& b : bands)
            if (b.active() && b.placement != StereoMode::Stereo)
                return true;
        return false;
    }
};

/** The static curve of two settings is the same (the FIR designs depend on nothing else). */
[[nodiscard]] inline bool sameCurve (const EqParameters& a, const EqParameters& b) noexcept
{
    if (a.model != b.model || a.scale != b.scale)
        return false;
    for (int k = 0; k < kNumBands; ++k)
        if (! sameStatic (a.bands[(std::size_t) k], b.bands[(std::size_t) k]))
            return false;
    return true;
}

/** Surround: the settings of a channel without a partner (centre, LFE, a height or ambisonic channel). The
    placements act on channel pairs, and a lone channel belongs to their mid signal only: bands placed on
    the side, left or right signal leave it alone; the rest acts on it. */
[[nodiscard]] inline EqParameters loneChannelParameters (const EqParameters& p) noexcept
{
    EqParameters q = p;
    for (auto& b : q.bands)
    {
        if (b.placement != StereoMode::Stereo && b.placement != StereoMode::Mid)
            b.on = false;
        b.placement = StereoMode::Stereo;
    }
    return q;
}

} // namespace zygote::eq::dsp
