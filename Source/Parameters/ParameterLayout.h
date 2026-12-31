#pragma once

#include "DSP/EqParameters.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace zygote::eq::params
{
/** Stable parameter identifiers (never rename: hosts store automation by ID). */
namespace id
{
    inline constexpr const char* bypass     = "bypass";
    inline constexpr const char* model      = "model";
    inline constexpr const char* scale      = "scale";
    inline constexpr const char* inputGain  = "inputGain";
    inline constexpr const char* outputGain = "outputGain";
    inline constexpr const char* phase      = "phase";
    inline constexpr const char* linQuality = "linQuality";
    inline constexpr const char* gainComp   = "gainComp";
    inline constexpr const char* gainCompWeight = "gainCompWeight";
    inline constexpr const char* character  = "character";
    inline constexpr const char* drive      = "drive";
} // namespace id

/** The parameters of one band: "b01_freq" .. "b32_spectral". */
enum class Field : int
{
    Used = 0,
    On,
    Frequency,
    Gain,
    Q,
    Shape,
    Slope,
    Placement,
    Range,
    Detection,
    Threshold,
    Attack,
    Release,
    Sidechain,
    // Since 0.8.0, listed after every older parameter.
    Classic,
    AutoTime,
    Speed,
    Steepness,
    Offset,
    FreeDetection,
    DetectLow,
    DetectHigh,
    Spectral,
    Count
};
inline constexpr int kNumFields = static_cast<int> (Field::Count);
inline constexpr int kNumFields070 = static_cast<int> (Field::Classic);
juce::String bandId (int band, Field field);
/** Band and field of a parameter id; false when it is not a band parameter. */
bool parseBandId (const juce::String& parameterId, int& band, Field& field);

/** Settings that belong to the session, not to a curve: presets and A/B/C snapshots never store or
    change them (bypass, phase mode, linear quality, gain compensation). */
bool isGlobalParameter (const juce::String& parameterId);

/** 1 - 5: the graphic equalizer up to 0.6.0 (LegacyState.h); 6: 0.7.0, whose dynamic bands keep its engine. */
inline constexpr int kStateVersion = 7;

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** A choice parameter whose choices keep their normalised positions when choices are appended:
    host automation and MIDI recorded as normalised values keep their meaning. positions[i] is the normalised
    value of choice i; the older choices keep k / (L - 1), the appended ones take the free points of the
    uniform grid of all the choices (hosts step discrete parameters on that grid, so every point is a choice).
    The stored state is the choice index. */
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

/** The order the editor lists the FIR lengths in (shortest first). */
const std::vector<int>& qualityDisplayOrder();
const juce::StringArray& shapeChoices();
const juce::StringArray& slopeChoices(); // 6 .. 96 dB/oct
const juce::StringArray& placementChoices();
const juce::StringArray& detectionChoices();
const juce::StringArray& spectralChoices();
const juce::StringArray& modelChoices();
const juce::StringArray& phaseChoices();
const juce::StringArray& qualityChoices();
const juce::StringArray& gainCompChoices();
const juce::StringArray& characterChoices();

/** Value of a field in the units of its parameter (choices as index, switches as 0 / 1, slope as index). */
[[nodiscard]] double fieldValue (const dsp::BandSettings& b, Field field) noexcept;
void setFieldValue (dsp::BandSettings& b, Field field, double value) noexcept;

/** Reads every parameter through cached atomic pointers (lock-free, any thread). */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);
    [[nodiscard]] dsp::EqParameters read() const noexcept;
    [[nodiscard]] dsp::BandSettings readBand (int band) const noexcept;

private:
    using Raw = std::atomic<float>*;
    Raw bypass, model, scale, inputGain, outputGain, phase, linQuality, gainComp, gainCompWeight, character, drive;
    std::array<std::array<Raw, (std::size_t) kNumFields>, (std::size_t) dsp::kNumBands> bands {};
};

/** Message thread: edits of the bands as host-visible parameter changes. Every method that is not a plain
    set() makes complete gestures; an edit of the mouse calls begin(), any number of set() and end(). */
class BandModel
{
public:
    BandModel (juce::AudioProcessorValueTreeState& state, juce::UndoManager& undo);

    [[nodiscard]] dsp::BandSettings get (int band) const noexcept { return reader.readBand (band); }
    [[nodiscard]] dsp::EqParameters read() const noexcept { return reader.read(); }
    [[nodiscard]] int numUsed() const noexcept;
    /** First unused band, or -1 when all are taken. */
    [[nodiscard]] int firstFree() const noexcept;

    /** Creates a band with these settings; returns its index, -1 when all are taken. */
    int add (const dsp::BandSettings& s);
    void remove (int band);
    /** Writes every field that differs (one gesture each). */
    void write (int band, const dsp::BandSettings& s);
    /** Replaces the whole curve. */
    void replaceAll (const std::vector<dsp::BandSettings>& bands);

    /** A gesture is open once, whoever else changes the parameter meanwhile (a preset chosen while the wheel still turns). */
    void begin (int band, Field field);
    void set (int band, Field field, double value);
    void end (int band, Field field);
    /** One complete gesture. */
    void change (int band, Field field, double value);

    /** A parameter that belongs to no band, as one gesture. */
    void changeGlobal (const char* parameterId, double value);
    [[nodiscard]] juce::RangedAudioParameter* parameter (int band, Field field) const noexcept
    {
        return parameters[(std::size_t) band][(std::size_t) static_cast<int> (field)];
    }

    /** Closes the undo step of everything changed since the last one. */
    void closeUndoStep (const juce::String& name);
    /** Takes back everything changed since the last step, and leaves no step of it. */
    void dropUndoStep();

private:
    juce::AudioProcessorValueTreeState& state;
    juce::UndoManager& undoManager;
    ParameterReader reader;
    std::array<std::array<juce::RangedAudioParameter*, (std::size_t) kNumFields>, (std::size_t) dsp::kNumBands> parameters {};
    std::array<std::uint32_t, (std::size_t) dsp::kNumBands> gestures {}; // open ones, a bit for each field
};

} // namespace zygote::eq::params
