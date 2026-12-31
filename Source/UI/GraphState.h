#pragma once

#include "DSP/EqProcessor.h"
#include "Render/DrawList.h"

#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace zygote::eq::ui
{
/** The plane of the graph: frequency across (logarithmic), gain up; the spectrum has its own level scale. */
struct GraphPlane
{
    float left = 0.0f, top = 0.0f, width = 100.0f, height = 100.0f;
    double lowHz = 10.0, highHz = 30000.0;
    float rangeDb = 12.0f;                          // +- at the edges
    float spectrumTopDb = 6.0f, spectrumSpanDb = 96.0f;

    [[nodiscard]] float right() const noexcept { return left + width; }
    [[nodiscard]] float bottom() const noexcept { return top + height; }
    [[nodiscard]] float middle() const noexcept { return top + 0.5f * height; }
    [[nodiscard]] float x (double hz) const noexcept { return left + width * (float) (std::log (hz / lowHz) / std::log (highHz / lowHz)); }
    [[nodiscard]] double hz (float px) const noexcept { return lowHz * std::pow (highHz / lowHz, (double) ((px - left) / width)); }
    [[nodiscard]] float y (double db) const noexcept { return middle() - (float) db / rangeDb * 0.5f * (height - 2.0f * kEdge); }
    [[nodiscard]] double db (float py) const noexcept { return (double) ((middle() - py) / (0.5f * (height - 2.0f * kEdge)) * rangeDb); }
    [[nodiscard]] float dbPerPixel() const noexcept { return rangeDb / (0.5f * (height - 2.0f * kEdge)); }
    [[nodiscard]] float ySpectrum (double dbfs) const noexcept { return top + height * (spectrumTopDb - (float) dbfs) / spectrumSpanDb; }
    [[nodiscard]] double dbSpectrum (float py) const noexcept { return spectrumTopDb - (py - top) / height * spectrumSpanDb; }
    [[nodiscard]] float pixelsPerOctave() const noexcept { return width / (float) std::log2 (highHz / lowHz); }
    [[nodiscard]] bool contains (float px, float py) const noexcept { return px >= left && px <= right() && py >= top && py <= bottom(); }
    bool operator== (const GraphPlane&) const = default;

    static constexpr float kEdge = 14.0f; // room above and below the outermost gain lines
};

/** Ratio between the edges of a band and its frequency: half the gain (or -3 dB) at hz * r and hz / r, 1 / Q apart. */
[[nodiscard]] inline double edgeRatio (double q) noexcept
{
    const double h = 0.5 / q;
    return std::sqrt (1.0 + h * h) + h;
}
[[nodiscard]] inline double qFromEdgeRatio (double r) noexcept { return r > 1.0001 ? 1.0 / (r - 1.0 / r) : 1.0e4; }

/** Where the handle of the dynamic range stands (x of the point): at the end of the range, never on the point itself. */
[[nodiscard]] inline float rangeHandleY (const GraphPlane& plane, const dsp::BandSettings& b, float nodeY, double scale) noexcept
{
    constexpr float kAway = 25.0f;
    if (b.rangeDb == 0.0)
        return nodeY - kAway < plane.top + 6.0f ? nodeY + kAway : nodeY - kAway;
    // Shelves show half their gain at their frequency; tilts none: there the handle keeps the scale of the graph.
    const float share = b.shape == dsp::BandShape::LowShelf || b.shape == dsp::BandShape::HighShelf ? 0.5f : 1.0f;
    const float y = nodeY - (float) (b.rangeDb * scale) * share / plane.dbPerPixel();
    const float away = b.rangeDb > 0.0 ? std::min (y, nodeY - kAway) : std::max (y, nodeY + kAway);
    return std::clamp (away, plane.top + 6.0f, plane.bottom() - 6.0f);
}

/** A dynamic band shows where it listens and when it acts: a zone on the spectrum, as wide as the region its detector hears,
    from the level where the band starts to move to the one where its whole range is in use (docs/DYNAMIC_EQ.md section 6). */
[[nodiscard]] inline bool thresholdShown (const dsp::BandSettings& b) noexcept { return b.dynamic(); }
/** A spectral band compares every frequency with its surroundings: its zone follows the spectrum. */
[[nodiscard]] inline bool zoneFollowsSpectrum (const dsp::BandSettings& b) noexcept { return ! b.classic && b.spectral != dsp::BandSpectral::Off; }
[[nodiscard]] inline bool detectsElsewhere (const dsp::BandSettings& b) noexcept { return b.freeDetection && ! b.classic && b.spectral == dsp::BandSpectral::Off; }
/** Where the detector listens, in Hz: a region of its own, or the place of the band. */
[[nodiscard]] inline juce::Range<double> detectionRegion (const dsp::BandSettings& b) noexcept
{
    using S = dsp::BandShape;
    if (detectsElsewhere (b))
        return { std::min (b.detectLowHz, b.detectHighHz), std::max (b.detectLowHz, b.detectHighHz) };
    if (b.shape == S::LowShelf)
        return { dsp::kMinBandHz, b.frequency };
    if (b.shape == S::HighShelf)
        return { b.frequency, dsp::kMaxBandHz };
    if (b.shape == S::Tilt || b.shape == S::FlatTilt)
        return { dsp::kMinBandHz, dsp::kMaxBandHz };
    const double r = edgeRatio (b.q);
    return { b.frequency / r, b.frequency * r };
}
/** The frequency whose place on the tilted spectrum stands for the whole region. */
[[nodiscard]] inline double detectionHz (const dsp::BandSettings& b) noexcept
{
    return detectsElsewhere (b) ? std::sqrt (b.detectLowHz * b.detectHighHz) : b.frequency;
}
/** The two sides of the zone on the screen, wide enough to be seen and taken. */
[[nodiscard]] inline juce::Range<float> thresholdSpan (const GraphPlane& plane, const dsp::BandSettings& b) noexcept
{
    const auto region = detectionRegion (b);
    const float l = std::max (plane.x (region.getStart()), plane.left), h = std::min (plane.x (region.getEnd()), plane.right());
    if (b.shape != dsp::BandShape::Bell && ! detectsElsewhere (b))
        return { std::max (l, plane.left + 12.0f), std::max (l, std::min (h, plane.right() - 12.0f)) }; // its open ends can be taken too
    const float c = plane.x (detectionHz (b));
    return { std::min (plane.x (region.getStart()), c - 28.0f), std::max (plane.x (region.getEnd()), c + 28.0f) };
}
/** How many dB above its start a band uses its whole range (0 for the dynamics of 0.7, which have no such line). */
[[nodiscard]] inline double fullAbove (const dsp::BandSettings& b, double scale) noexcept
{
    return b.classic ? 0.0 : dsp::dynamics::fullAt (std::min (std::abs (b.rangeDb * scale), dsp::kMaxBandGainDb), b.steepness);
}

/** The change a dynamic band makes now, as the processor last said it, within what this band can do: the place may have been
    another band's a moment ago, or the host may have stopped calling. */
[[nodiscard]] inline double playedGain (const dsp::BandSettings& b, double gainDb, double scale) noexcept
{
    const double range = std::clamp (b.rangeDb * scale, -dsp::kMaxBandGainDb, dsp::kMaxBandGainDb);
    return std::clamp (gainDb, std::min (0.0, range), std::max (0.0, range));
}

/** What the mouse is on. */
enum class Part : int
{
    None = 0,
    Node,         // the point of a band
    LowEdge,      // its width handles
    HighEdge,
    Range,        // the handle of the dynamic range
    Threshold,    // the threshold line of a dynamic band, on the spectrum
    Area,         // the thin line of a band
    Curve,        // the total curve: a new band can be pulled out of it
    Peak,         // a peak of the spectrum that can be pulled into a band
    Hud,          // the read-out of a band
    Wheel,        // the round menu
    FrequencyAxis,
    GainAxis,
    Meter,        // the output meters
    MeterIn,      // the input meters
    Full,         // the level where the whole range of a dynamic band is in use
    DetectLow,    // the sides of the region its detector listens to
    DetectHigh,
    MatchLow,     // the ends of the wanted curve of a match
    MatchHigh,
    Offer,        // a band that is proposed
    Card,         // the card with the choices
    Background
};

enum class HudKind : int
{
    Frequency = 0,
    Note,
    Gain,
    Q,
    Shape,
    Slope,
    Placement,
    Range,
    Solo,
    Power,
    Delete,
    Detection,
    Threshold,
    Attack,
    Release,
    Sidechain,
    Ratio,
    Times,     // automatic or set by hand
    Speed,     // of the automatic ones
    Spectral,
    Swap,      // what it does when quiet and what it does when loud change places
    Update,    // a band of 0.7 takes the dynamics of today
    Trace      // the last seconds of its level and of what it did
};

struct HudItem
{
    HudKind kind = HudKind::Frequency;
    juce::Rectangle<float> box; // relative to the read-out
    juce::String text;
    bool on = false;
    int value = 0;              // Shape: BandShape
};

enum class WheelAction : int
{
    Shape = 0, // value: BandShape
    Placement, // value: StereoMode
    Dynamic,
    Invert,
    Split,
    Copy,
    Paste,
    Solo,
    Bypass,
    Delete,
    SelectAll,
    Sketch,
    Undo,
    Redo,
    Clear,
    Spectral
};

struct WheelItem
{
    WheelAction action = WheelAction::Shape;
    int value = 0;
    int ring = 0;                    // 0: inner, 1: outer
    float from = 0.0f, to = 0.0f;    // angles, clockwise from the right
    juce::String label, detail;
    bool on = false, enabled = true;
};

struct GraphOptions
{
    bool showPre = true, showPost = true, showSidechain = false, showPeaks = false, frozen = false;
    int resolution = 13;           // order of the longest window at 48 kHz
    float smoothing = 1.0f / 12.0f;
    float fall = 30.0f;            // dB per second
    float tilt = 4.5f;             // dB per octave of a spectral density that reads as flat: 0 white, 3 pink, 4.5 music
    float span = 96.0f;            // dB of the spectrum scale
    bool piano = false, hints = true, motion = true;
    int phaseView = 0;             // 0 nothing, 1 the phase of the curve, 2 its group delay (latency included)
    bool assist = false;           // resonances and problems found by the detectors
    bool operator== (const GraphOptions&) const = default;

    /** What the tilt adds at a frequency to the shown levels, which are those of bands of constant width in octaves: pink
        noise is flat already. */
    [[nodiscard]] float lift (double hz) const noexcept { return (tilt - 3.0f) * (float) std::log2 (hz / 1000.0); }
};

/** The meters at the right edge: input on the left side of the strip, scale, output. */
struct MeterShape
{
    static constexpr float inputWidth = 21.0f;
};

/** A finding of the detectors, or a peak of the spectrum, on the graph. */
struct GraphMark
{
    enum class Kind
    {
        Peak,      // spectrum peak to grab
        Resonance,
        Problem
    };
    Kind kind = Kind::Peak;
    double hz = 1000.0, lowHz = 0.0, highHz = 0.0;
    double levelDb = -60.0;  // Peak: dBFS as shown
    double strength = 0.0;   // 0 .. 1
    juce::String title, detail;
    dsp::BandSettings suggestion;
};

/** Something the plug-in proposes: bands to hear, keep or drop (Advisor, a signature, the end of a duel), or a question
    between two sounds. While it is there the proposed bands are heard and drawn like any other, but the parameters know
    nothing of them until they are kept. */
struct GraphOffer
{
    struct Item
    {
        dsp::BandSettings band;   // as parameters, on top of what plays now
        dsp::BandSettings change; // as it should be heard (dsp::bandsFor)
        bool kept = true;
        juce::String title, detail;
    };
    enum class Action : int
    {
        Before = 0, // hear it as it was
        After,
        Keep,
        Drop,       // no, thanks (and: stop, for a job or a duel)
        Zero,       // the same curve without the delay of a linear phase filter
        A,
        B,
        Same
    };
    struct Button
    {
        Action action = Action::Keep;
        juce::String label;
        juce::Rectangle<float> box; // in the window
        bool on = false;
    };
    bool on = false;
    bool duel = false, blind = false; // blind: the curve is not shown while two sounds are compared
    bool after = true;                // the proposed bands are being heard
    juce::String title, detail;
    float progress = -1.0f;           // 0 .. 1 while the plug-in is still trying
    std::vector<Item> items;
    std::vector<Button> buttons;
    juce::Rectangle<float> box;
    int hotItem = -1, hotButton = -1;
};

/** Findings hang below the line of hints; resonances and problems on two levels. */
[[nodiscard]] inline float markY (const GraphPlane& plane, GraphMark::Kind kind) noexcept { return plane.top + (kind == GraphMark::Kind::Resonance ? 48.0f : 72.0f); }

/** Everything the picture needs from the message thread. Copied whole, under a short lock. */
struct GraphState
{
    float width = 100.0f, height = 100.0f;
    GraphPlane plane;                             // where the view is going (the picture glides there)
    juce::Rectangle<float> meter;                 // the level meters at the right edge
    std::array<bool, (std::size_t) dsp::kNumBands> selected {};
    std::array<bool, (std::size_t) dsp::kNumBands> held {}; // moved by the mouse now: follow it without gliding
    int hoverBand = -1;
    Part hoverPart = Part::None;
    int focus = -1;                               // the band whose read-out and handles are shown
    render::Pt mouse { -1000.0f, -1000.0f };
    bool mouseInside = false, mouseDown = false;
    bool removing = false;                        // a point is held outside: letting go removes it

    bool ghost = false;                           // a band that would appear here
    dsp::BandSettings ghostBand;
    bool preview = false;                         // a change under consideration in the wheel
    int previewBand = -1;
    dsp::BandSettings previewSettings;

    juce::Rectangle<float> rubber;
    bool rubberOn = false;

    bool hud = false;
    juce::Rectangle<float> hudBox;
    std::vector<HudItem> hudItems;
    int hudHot = -1;

    bool wheel = false;
    render::Pt wheelAt;
    int wheelBand = -1;
    std::vector<WheelItem> wheelItems;
    int wheelHot = -1;
    juce::String wheelTitle, wheelDetail;

    std::vector<GraphMark> marks;
    int markHot = -1;
    std::vector<render::Pt> sketch;
    bool sketchMode = false;

    std::vector<float> overlayHz, overlayDb;      // a wanted curve (match), dashed
    double matchLowHz = 0.0, matchHighHz = 0.0;   // and the region it may change; 0: no match
    std::vector<float> externalHz, externalDb;    // another instance's spectrum
    std::vector<float> externalOver;              // 0 .. 1: how much it covers this one there
    juce::String externalName;

    GraphOffer offer;
    std::vector<float> soundHz, soundLow, soundHigh; // a signature: where the average spectrum of its tracks lies (dB, 0: its middle)
    juce::String soundName;

    dsp::Listening listening;
    GraphOptions options;
    juce::String hint;                            // what the mouse can do here
    float hintY = 0.0f;
    int meterResets = 0;                          // the peak read-out starts again when it changes
    int spectrumKeeps = 0;                        // the spectrum of this moment is kept, to compare, when it changes
    bool showKept = false;
    juce::String notice;                          // a short message at the top
    double noticeUntil = 0.0;
    bool help = false;
    juce::String learning;                        // MIDI learn in progress
    bool colourBlind = false;
    std::uint32_t version = 0;
};

/** Radii of the round menu. */
struct WheelShape
{
    static constexpr float hole = 42.0f, inner = 46.0f, middle = 106.0f, outerFrom = 110.0f, outer = 164.0f;
};

/** Colour of a frequency: every band takes the colour of the place it stands on. */
[[nodiscard]] render::Rgba frequencyColour (double hz, bool colourBlind) noexcept;

} // namespace zygote::eq::ui
