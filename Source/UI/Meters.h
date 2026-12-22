#pragma once

#include "UI/Theme.h"

#include <array>

namespace zygote::eq::ui
{
/** Vertical level meter (one or two channels, dBFS): peak bar with 1.5 s hold, RMS tick, and a
    numeric read-out of the held peak. Ballistics: instantaneous rise, 24 dB/s fall (same as
    ZYGOTE COMP). */
class LevelMeter final : public juce::Component
{
public:
    explicit LevelMeter (const juce::String& title);

    /** Linear peaks per channel and the block RMS in dB. */
    void push (float left, float right, float rmsDb, int numChannels, float dtSeconds);
    void paint (juce::Graphics&) override;
    /** Screen readers: a level indicator whose description holds the current reading. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }
    /** Peak and RMS as text (for the accessibility description). */
    [[nodiscard]] juce::String readout() const;

private:
    float dbToY (float db, juce::Rectangle<float> r) const;

    juce::String title;
    int channels = 2;
    std::array<float, 2> display { -120.0f, -120.0f }, hold { -120.0f, -120.0f }, holdTimer { 0.0f, 0.0f };
    float rms = -120.0f;
};

} // namespace zygote::eq::ui
