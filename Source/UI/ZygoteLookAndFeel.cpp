#include "UI/ZygoteLookAndFeel.h"

namespace zygote::eq::ui
{
ZygoteLookAndFeel::ZygoteLookAndFeel()
{
    applyColours();
}

void ZygoteLookAndFeel::applyColours()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::TextButton::buttonColourId, colours::panelRaised);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::textSecondary);
    setColour (juce::TextButton::textColourOnId, colours::background);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelRaised);
    setColour (juce::PopupMenu::textColourId, colours::textPrimary);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.25f));
    setColour (juce::PopupMenu::highlightedTextColourId, colours::textPrimary);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panelRaised);
    setColour (juce::TooltipWindow::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::backgroundColourId, colours::panel);
    setColour (juce::TextEditor::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::outlineColourId, colours::panelEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour (juce::ListBox::backgroundColourId, colours::panel);
    setColour (juce::ListBox::textColourId, colours::textPrimary);
    setColour (juce::ScrollBar::thumbColourId, colours::metalDark);
}

void ZygoteLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
    auto fill = on ? accent : colours::panelRaised;
    if (over && ! on)
        fill = fill.brighter (0.08f);
    if (down)
        fill = fill.darker (0.15f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? accent.brighter (0.3f) : colours::panelEdge);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    if (b.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (r.expanded (1.0f), 6.0f, 1.0f);
    }
}

void ZygoteLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1);
}

juce::Font ZygoteLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return font (juce::jlimit (10.0f, 15.0f, (float) h * 0.48f), true);
}

juce::Font ZygoteLookAndFeel::getPopupMenuFont()
{
    return font (15.0f);
}

void ZygoteLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto r = juce::Rectangle<float> ((float) w, (float) h);
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colours::textPrimary);
    g.setFont (font (14.0f));
    g.drawFittedText (text, r.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 6);
}

void ZygoteLookAndFeel::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int width, int height, const juce::PopupMenu::Options&)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff20252f), 0.0f, 0.0f, juce::Colour (0xff151922), 0.0f, (float) height, false));
    g.fillAll();
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRect (0, 0, width, height, 1);
}

} // namespace zygote::eq::ui
