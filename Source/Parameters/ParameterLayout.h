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
} // namespace id

/** Band gain parameter of one layout: "g10_01" .. "g10_10", "g15_01" .. "g15_15",
    "g31_01" .. "g31_31". Each layout has its own set, so automating a 31-band curve never
    moves the 10-band sliders. */
juce::String bandId (dsp::LayoutId layout, int band);
juce::String bandName (dsp::LayoutId layout, int band);

inline constexpr int kStateVersion = 1;
inline constexpr std::array<int, 8> kSlopes { 6, 12, 18, 24, 30, 36, 42, 48 };

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
const juce::StringArray& layoutChoices();
const juce::StringArray& modeChoices();
const juce::StringArray& stereoChoices();
const juce::StringArray& slopeChoices();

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
    std::array<std::array<std::atomic<float>*, dsp::kMaxBands>, dsp::kNumLayouts> gains {};
};

/** Message thread: copies the current curve of one layout into another layout's sliders by
    sampling the monotone target curve at the new band centres (undoable host-visible changes). */
void convertCurve (juce::AudioProcessorValueTreeState& state, dsp::LayoutId from, dsp::LayoutId to);

/** Message thread: sets every slider of the active layout to 0 dB. */
void resetActiveLayout (juce::AudioProcessorValueTreeState& state);

} // namespace zygote::eq::params
