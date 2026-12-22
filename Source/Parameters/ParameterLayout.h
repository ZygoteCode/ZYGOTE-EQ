#pragma once

#include "DSP/EqParameters.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace zygote::eq::params
{
/** Stable parameter identifiers (never rename: hosts store automation by ID). */
namespace id
{
    inline constexpr const char* layout     = "layout";
    inline constexpr const char* mode       = "mode";
    inline constexpr const char* width      = "width";
    inline constexpr const char* scale      = "scale";
    inline constexpr const char* hpOn       = "hpOn";
    inline constexpr const char* hpFreq     = "hpFreq";
    inline constexpr const char* hpSlope    = "hpSlope";
    inline constexpr const char* lpOn       = "lpOn";
    inline constexpr const char* lpFreq     = "lpFreq";
    inline constexpr const char* lpSlope    = "lpSlope";
    inline constexpr const char* inputGain  = "inputGain";
    inline constexpr const char* outputGain = "outputGain";
    inline constexpr const char* stereo     = "stereo";
    inline constexpr const char* bypass     = "bypass";
    // v2 (0.2.0)
    inline constexpr const char* phase      = "phase";
    inline constexpr const char* linQuality = "linQuality";
    inline constexpr const char* gainComp   = "gainComp";
    inline constexpr const char* gainCompWeight = "gainCompWeight";
    // v4 (0.5.0): dynamic faders (settings shared by every fader; ranges per fader: dynamicRangeId)
    inline constexpr const char* dynOn      = "dynOn";
    inline constexpr const char* dynDetect  = "dynDetect";
    inline constexpr const char* dynThresh  = "dynThresh";
    inline constexpr const char* dynAttack  = "dynAttack";
    inline constexpr const char* dynRelease = "dynRelease";
    inline constexpr const char* dynSens    = "dynSens";
    inline constexpr const char* dynSource  = "dynSource";
    // v5 (0.6.0): character (analog-style saturation after the curve)
    inline constexpr const char* character  = "character";
    inline constexpr const char* drive      = "drive";
} // namespace id

/** Adaptive band parameters: "a1_on", "a1_freq", ... "a4_sens". */
namespace adaptive
{
    inline constexpr const char* on      = "on";
    inline constexpr const char* freq    = "freq";
    inline constexpr const char* q       = "q";
    inline constexpr const char* thresh  = "thresh";
    inline constexpr const char* range   = "range";
    inline constexpr const char* dir     = "dir";
    inline constexpr const char* detect  = "detect";
    inline constexpr const char* attack  = "attack";
    inline constexpr const char* release = "release";
    inline constexpr const char* sens    = "sens";
    // v3 (0.4.0)
    inline constexpr const char* stereo  = "stereo";
    inline constexpr const char* source  = "source";
    // v4 (0.5.0)
    inline constexpr const char* focus   = "focus";
} // namespace adaptive
juce::String adaptiveId (int band, const char* field);

/** Settings that belong to the session, not to a curve: presets and A/B/C snapshots never store or
    change them (bypass, phase mode, linear quality, gain compensation). */
bool isGlobalParameter (const juce::String& parameterId);

/** Band gain parameter of one layout: "g10_01" .. "g10_10", "g15_01" .. "g15_15",
    "g31_01" .. "g31_31". Each layout has its own set, so automating a 31-band curve never
    moves the 10-band sliders. */
juce::String bandId (dsp::LayoutId layout, int band);
juce::String bandName (dsp::LayoutId layout, int band);
/** Dynamic range of one fader (0.5.0): "d10_01" .. "d31_31", dB, 0 = static fader. */
juce::String dynamicRangeId (dsp::LayoutId layout, int band);
/** Stereo placement of one fader (0.5.0): "r10_01" .. "r31_31", Global / Stereo / Mid / Side / Left / Right. */
juce::String routeId (dsp::LayoutId layout, int band);
const juce::StringArray& routeChoices();
const juce::StringArray& characterChoices();
/** The ids of every dynamic-fader parameter (settings and ranges). */
bool isDynamicParameter (const juce::String& parameterId);

inline constexpr int kStateVersion = 5;
inline constexpr std::array<double, dsp::kNumAdaptiveBands> kAdaptiveDefaultHz { 200.0, 800.0, 3000.0, 7000.0 };
inline constexpr std::array<int, 8> kSlopes { 6, 12, 18, 24, 30, 36, 42, 48 };

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** A choice parameter whose choices keep their normalised positions when choices are appended (0.6.0):
    host automation and MIDI recorded as normalised values keep their meaning. positions[i] is the normalised
    value of choice i; the older choices keep k / (L - 1), the appended ones take the free points of the
    uniform grid of all the choices (hosts step discrete parameters on that grid, so every point is a choice).
    The stored state is the choice index, as before. */
class StableChoiceParameter final : public juce::AudioParameterChoice
{
public:
    StableChoiceParameter (const juce::ParameterID& pid, const juce::String& name, const juce::StringArray& choices,
                           std::vector<float> positions, int defaultIndex);
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return stable; }
    [[nodiscard]] float positionOf (int index) const noexcept;

private:
    float getDefaultValue() const override { return positionOf (defaultIndex); }
    std::vector<float> positions;
    juce::NormalisableRange<float> stable;
    int defaultIndex = 0;
};

/** The order the editor lists the quality choices in (shortest FIR first). */
const std::vector<int>& qualityDisplayOrder();
const juce::StringArray& layoutChoices();
const juce::StringArray& modeChoices();
const juce::StringArray& stereoChoices();
const juce::StringArray& slopeChoices();
const juce::StringArray& phaseChoices();
const juce::StringArray& qualityChoices();
const juce::StringArray& gainCompChoices();
const juce::StringArray& sourceChoices();

/** Reads every parameter through cached atomic pointers (lock-free, audio thread). */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);
    [[nodiscard]] dsp::EqParameters read() const noexcept;

private:
    std::atomic<float>* raw (juce::AudioProcessorValueTreeState& s, const juce::String& pid);

    std::atomic<float>* layout = nullptr;
    std::atomic<float>* mode = nullptr;
    std::atomic<float>* width = nullptr;
    std::atomic<float>* scale = nullptr;
    std::atomic<float>* hpOn = nullptr;
    std::atomic<float>* hpFreq = nullptr;
    std::atomic<float>* hpSlope = nullptr;
    std::atomic<float>* lpOn = nullptr;
    std::atomic<float>* lpFreq = nullptr;
    std::atomic<float>* lpSlope = nullptr;
    std::atomic<float>* inputGain = nullptr;
    std::atomic<float>* outputGain = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* bypass = nullptr;
    std::atomic<float>* phase = nullptr;
    std::atomic<float>* linQuality = nullptr;
    std::atomic<float>* gainComp = nullptr;
    std::atomic<float>* gainCompWeight = nullptr;
    struct AdaptiveRaw
    {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* thresh = nullptr;
        std::atomic<float>* range = nullptr;
        std::atomic<float>* dir = nullptr;
        std::atomic<float>* detect = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* sens = nullptr;
        std::atomic<float>* stereo = nullptr;
        std::atomic<float>* source = nullptr;
        std::atomic<float>* focus = nullptr;
    };
    std::array<AdaptiveRaw, dsp::kNumAdaptiveBands> adaptive {};
    std::array<std::array<std::atomic<float>*, dsp::kMaxBands>, dsp::kNumLayouts> gains {};
    std::atomic<float>* dynOn = nullptr;
    std::atomic<float>* dynDetect = nullptr;
    std::atomic<float>* dynThresh = nullptr;
    std::atomic<float>* dynAttack = nullptr;
    std::atomic<float>* dynRelease = nullptr;
    std::atomic<float>* dynSens = nullptr;
    std::atomic<float>* dynSource = nullptr;
    std::atomic<float>* character = nullptr;
    std::atomic<float>* drive = nullptr;
    std::array<std::array<std::atomic<float>*, dsp::kMaxBands>, dsp::kNumLayouts> dynRanges {};
    std::array<std::array<std::atomic<float>*, dsp::kMaxBands>, dsp::kNumLayouts> routes {};
};

/** Message thread: copies the current curve of one layout into another layout's sliders by
    sampling the monotone target curve at the new band centres (undoable host-visible changes). */
void convertCurve (juce::AudioProcessorValueTreeState& state, dsp::LayoutId from, dsp::LayoutId to);

/** Message thread: sets every slider of the active layout to 0 dB. */
void resetActiveLayout (juce::AudioProcessorValueTreeState& state);

} // namespace zygote::eq::params
