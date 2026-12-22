#pragma once

#include "DSP/ZPBA/BandLayout.h"
#include "UI/BandSliders.h"
#include "UI/Controls.h"

#include <array>
#include <memory>

namespace zygote::eq::ui
{
/** Dynamic faders (0.5.0): the settings every fader shares (on, detection, threshold, attack, release,
    sensitivity, detector source) and one range fader per band of the active layout. A range of 0 dB
    keeps the fader static; a negative range lets the band cut by up to that much while its level is
    above the threshold, a positive range lets it boost. The live change of every fader is drawn next
    to its range. */
class DynamicsPanel final : public juce::Component
{
public:
    explicit DynamicsPanel (juce::AudioProcessorValueTreeState& state);

    void setLayout (dsp::LayoutId layout) { ranges.setLayout (layout); }
    void setLive (const std::array<float, dsp::kMaxBands>& gainDb, bool active);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    std::unique_ptr<Toggle> on;
    std::unique_ptr<ChoiceBox> detect, source;
    std::unique_ptr<Knob> thresh, attack, release, sens;
    BandSliders ranges;
    juce::Rectangle<int> settingsArea, hintArea;
    bool running = false;
};

} // namespace zygote::eq::ui
