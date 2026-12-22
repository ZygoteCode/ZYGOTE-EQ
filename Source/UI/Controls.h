#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

namespace zygote::eq::ui
{
/** Rotary control bound to a parameter: name label, value read-out, tooltip, keyboard focus,
    double-click to reset to the parameter's default (same control as ZYGOTE COMP). */
class Knob final : public juce::Component
{
public:
    /** accent: one of the colours:: roles (its address is kept, so a palette change can be shown). */
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
          const juce::Colour& accent, const juce::String& tooltip);
    void resized() override;
    /** Re-reads the colour role (after applyPalette). */
    void refreshColours() { slider.setColour (juce::Slider::rotarySliderFillColourId, *accentRole); repaint(); }

    juce::Slider slider;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    const juce::Colour* accentRole = nullptr;
};

/** Text button whose right-click runs onRightClick instead of a click (e.g. the undo history). */
class MenuButton final : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    std::function<void()> onRightClick;

protected:
    void clicked (const juce::ModifierKeys& modifiers) override
    {
        if (modifiers.isPopupMenu())
        {
            if (onRightClick)
                onRightClick();
            return;
        }
        juce::TextButton::clicked (modifiers);
    }
};

/** Toggle bound to a boolean parameter. */
class Toggle final : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text,
            const juce::String& tooltip);
    void resized() override { button.setBounds (getLocalBounds()); }

    juce::ToggleButton button;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** Segmented buttons bound to a choice parameter. onSelect (optional) runs on the message thread
    before the new value is set (e.g. to convert the curve when the band layout changes). */
class SegmentedChoice final : public juce::Component
{
public:
    SegmentedChoice (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId,
                     const juce::StringArray& labels, const juce::String& title,
                     const juce::StringArray& tooltips = {});
    void resized() override;

    std::function<void (int previous, int next)> onSelect;

private:
    void refresh (int index);

    juce::RangedAudioParameter* parameter = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::OwnedArray<juce::TextButton> buttons;
    int current = 0;
};

/** Combo box bound to a choice parameter, with a small caption above it. */
class ChoiceBox final : public juce::Component
{
public:
    ChoiceBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& caption,
               const juce::String& tooltip);
    void resized() override;
    /** Caption on the left of the box instead of above it (for toolbar rows). */
    void setHorizontal (bool h) { horizontal = h; resized(); }

    juce::ComboBox box;

private:
    juce::Label label;
    bool horizontal = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

} // namespace zygote::eq::ui
