#include "UI/DynamicsPanel.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::eq::ui
{
DynamicsPanel::DynamicsPanel (juce::AudioProcessorValueTreeState& state) : ranges (state, true)
{
    namespace id = params::id;
    on = std::make_unique<Toggle> (state, id::dynOn, "DYNAMICS",
                                   "Dynamic faders on or off. Each fader with a range other than 0 dB moves with the level of its band.");
    detect = std::make_unique<ChoiceBox> (state, id::dynDetect, "Detection",
                                          "Relative: the band against its neighbours an octave away (pink noise reads 0 dB). "
                                          "Temporal: the band against its own level over the last 3 s (acts on surges). "
                                          "Absolute: the band level in dBFS.");
    source = std::make_unique<ChoiceBox> (state, id::dynSource, "Detector",
                                          "Detect from the input, or from the sidechain input (with no sidechain connected the "
                                          "faders do not move).");
    thresh = std::make_unique<Knob> (state, id::dynThresh, "Thresh", colours::dynamic,
                                     "Level at which the faders start to move: dB above the neighbours or above the band's recent "
                                     "level (Relative, Temporal), or dBFS (Absolute).");
    attack = std::make_unique<Knob> (state, id::dynAttack, "Attack", colours::dynamic,
                                     "How fast a fader moves away from its static value (never faster than its band filter).");
    release = std::make_unique<Knob> (state, id::dynRelease, "Release", colours::dynamic, "How fast a fader returns.");
    sens = std::make_unique<Knob> (state, id::dynSens, "Sens", colours::dynamic,
                                   "Sensitivity: the knee is 6 dB divided by this value (higher = more abrupt).");
    for (juce::Component* c : std::initializer_list<juce::Component*> { on.get(), detect.get(), source.get(), thresh.get(), attack.get(),
                                                                         release.get(), sens.get(), &ranges })
        addAndMakeVisible (c);
}

void DynamicsPanel::setLive (const std::array<float, dsp::kMaxBands>& gainDb, bool active)
{
    running = active;
    ranges.setLiveGains (gainDb);
}

void DynamicsPanel::paint (juce::Graphics& g)
{
    drawPanel (g, settingsArea.toFloat(), 8.0f);
    g.setFont (font (11.0f));
    g.setColour (colours::textSecondary);
    g.drawFittedText (running ? juce::String ("Range per fader below; the bright bar is what the band does now.")
                              : juce::String ("Set a range on any fader (negative: cut while loud, positive: boost)."),
                      hintArea, juce::Justification::centred, 2);
}

void DynamicsPanel::resized()
{
    auto r = getLocalBounds();
    settingsArea = r.removeFromLeft (juce::jlimit (230, 300, r.getWidth() / 4));
    r.removeFromLeft (8);
    ranges.setBounds (r);

    auto s = settingsArea.reduced (8, 6);
    on->setBounds (s.removeFromTop (22));
    s.removeFromTop (4);
    auto boxes = s.removeFromTop (40);
    detect->setBounds (boxes.removeFromLeft (boxes.getWidth() / 2).reduced (2, 0));
    source->setBounds (boxes.reduced (2, 0));
    hintArea = s.removeFromBottom (30);
    s.removeFromTop (4);
    const int knobW = s.getWidth() / 4;
    thresh->setBounds (s.removeFromLeft (knobW));
    attack->setBounds (s.removeFromLeft (knobW));
    release->setBounds (s.removeFromLeft (knobW));
    sens->setBounds (s);
}

} // namespace zygote::eq::ui
