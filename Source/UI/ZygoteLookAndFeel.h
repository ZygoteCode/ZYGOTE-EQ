#pragma once

#include "UI/Theme.h"

namespace zygote::eq::ui
{
/** The look of the ordinary components around the graph: buttons of the preset browser, menus and tooltips. */
class ZygoteLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ZygoteLookAndFeel();
    /** Re-reads the colour roles (after applyPalette). */
    void applyColours();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
};

} // namespace zygote::eq::ui
