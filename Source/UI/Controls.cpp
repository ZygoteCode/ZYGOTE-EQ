#include "UI/Controls.h"

namespace zygote::eq::ui
{
Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& name,
            const juce::Colour& accent, const juce::String& tooltip)
    : accentRole (&accent), parameterId (parameterId)
{
    slider.addMouseListener (this, false);
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setTooltip (tooltip);
    slider.setTitle (name);
    slider.setDescription (tooltip);
    slider.setWantsKeyboardFocus (true);
    slider.setMouseDragSensitivity (220);
    slider.setVelocityModeParameters (0.8, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);
    if (auto* p = state.getParameter (parameterId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (juce::jlimit (14, 20, r.getHeight() / 7)));
    slider.setBounds (r);
}

//==================================================================================================
Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& text,
                const juce::String& tooltip)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.setTitle (text);
    button.setDescription (tooltip);
    addAndMakeVisible (button);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, parameterId, button);
    button.onRightClick = [this, parameterId] {
        if (auto* host = findParentComponentOfClass<ParameterMenuHost>())
            host->showParameterMenu (parameterId, *this);
    };
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        if (auto* host = findParentComponentOfClass<ParameterMenuHost>())
            host->showParameterMenu (parameterId, *this);
}

//==================================================================================================
SegmentedChoice::SegmentedChoice (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId,
                                  const juce::StringArray& labels, const juce::String& title, const juce::StringArray& tooltips)
{
    parameter = state.getParameter (parameterId);
    jassert (parameter != nullptr);
    setTitle (title);
    for (int i = 0; i < labels.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (labels[i]));
        b->setClickingTogglesState (false);
        b->setTitle (title + ": " + labels[i]);
        if (i < tooltips.size())
            b->setTooltip (tooltips[i]);
        b->setWantsKeyboardFocus (true);
        b->onClick = [this, i] {
            if (i == current)
                return;
            if (onSelect)
                onSelect (current, i);
            attachment->setValueAsCompleteGesture ((float) i);
        };
        addAndMakeVisible (b);
    }
    attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float v) { refresh (juce::roundToInt (v)); });
    attachment->sendInitialUpdate();
}

void SegmentedChoice::refresh (int index)
{
    current = index;
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (i == index, juce::dontSendNotification);
}

void SegmentedChoice::resized()
{
    auto r = getLocalBounds();
    const int n = buttons.size();
    const int gap = 4;
    const int w = (r.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
        buttons[i]->setBounds (r.getX() + i * (w + gap), r.getY(), i == n - 1 ? r.getRight() - (r.getX() + i * (w + gap)) : w,
                               r.getHeight());
}

//==================================================================================================
ChoiceBox::ChoiceBox (juce::AudioProcessorValueTreeState& state, const juce::String& parameterId, const juce::String& caption,
                      const juce::String& tooltip, const std::vector<int>& order)
{
    label.setText (caption.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);
    auto* parameter = state.getParameter (parameterId);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter))
    {
        // Item id = choice index + 1, listed in the requested order.
        if (order.empty())
            box.addItemList (choice->choices, 1);
        else
            for (int index : order)
                if (index >= 0 && index < choice->choices.size())
                    box.addItem (choice->choices[index], index + 1);
    }
    box.setTooltip (tooltip);
    box.setTitle (caption);
    addAndMakeVisible (box);
    if (parameter != nullptr)
    {
        attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float v) {
            const juce::ScopedValueSetter<bool> guard (updating, true);
            box.setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification);
        });
        box.onChange = [this] {
            if (! updating && box.getSelectedId() > 0)
                attachment->setValueAsCompleteGesture ((float) (box.getSelectedId() - 1));
        };
        attachment->sendInitialUpdate();
    }
}

void ChoiceBox::resized()
{
    auto r = getLocalBounds();
    if (label.getText().isEmpty())
    {
        box.setBounds (r);
        return;
    }
    if (horizontal)
    {
        label.setJustificationType (juce::Justification::centredRight);
        label.setBounds (r.removeFromLeft (juce::jmin (70, r.getWidth() / 3)));
        r.removeFromLeft (6);
        box.setBounds (r);
        return;
    }
    label.setJustificationType (juce::Justification::centred);
    label.setBounds (r.removeFromTop (juce::jlimit (12, 18, r.getHeight() / 2)));
    box.setBounds (r.reduced (0, 1));
}

} // namespace zygote::eq::ui
