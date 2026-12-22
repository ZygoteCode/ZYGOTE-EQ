#pragma once

#include "DSP/EqParameters.h"
#include "UI/Controls.h"

#include <array>
#include <memory>

namespace zygote::eq::ui
{
/** Adaptive Spectral EQ controls: one column per band (enable, frequency, Q, threshold, range,
    attack, release, sensitivity, cut/boost, relative/absolute detection, stereo route, detector
    source) with the band's live gain and detector level, as measured by the processor, and two
    listening buttons: LISTEN (what the detector hears) and delta (what the band changes). */
class AdaptivePanel final : public juce::Component
{
public:
    explicit AdaptivePanel (juce::AudioProcessorValueTreeState& state);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Live values from the processor meters (dB). */
    void setLive (const std::array<float, dsp::kNumAdaptiveBands>& gainDb, const std::array<float, dsp::kNumAdaptiveBands>& levelDb,
                  const std::array<bool, dsp::kNumAdaptiveBands>& enabled, const std::array<bool, dsp::kNumAdaptiveBands>& relative,
                  const std::array<bool, dsp::kNumAdaptiveBands>& usesSidechain = {}, bool sidechainPresent = false);
    /** Shows which band is being listened to (-1: none). */
    void setListening (int band, bool delta);

    /** A listening button was clicked: band, delta (or detector), on. */
    std::function<void (int band, bool delta, bool on)> onListen;

    /** LEARN clicked: band, on (start) or off (cancel). */
    std::function<void (int band, bool on)> onLearn;
    /** Shows the band being learned (-1: none) and its progress (0 .. 1). */
    void setLearning (int band, float progress);
    /** The threshold learned for a band (shown in the button tooltip). */
    void showLearned (int band, double thresholdDb, bool relative);

private:
    struct Band
    {
        std::unique_ptr<Toggle> on;
        std::unique_ptr<Knob> freq, q, thresh, range, attack, release, sens;
        std::unique_ptr<ChoiceBox> dir, detect, focus, stereo, source;
        juce::TextButton listen { "LISTEN" }, delta, learn { "LEARN" };
        juce::Rectangle<int> area, meter;
    };

    std::array<Band, dsp::kNumAdaptiveBands> bands;
    std::array<float, dsp::kNumAdaptiveBands> gain {}, level {};
    std::array<bool, dsp::kNumAdaptiveBands> enabled {}, relativeMode {}, sidechainUse {};
    bool sidechainConnected = false;
};

} // namespace zygote::eq::ui
