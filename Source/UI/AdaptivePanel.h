#pragma once

#include "DSP/EqParameters.h"
#include "UI/Controls.h"

#include <array>
#include <memory>

namespace zygote::eq::ui
{
/** Adaptive Spectral EQ controls: one column per band (enable, frequency, Q, threshold, range,
    attack, release, sensitivity, cut/boost, relative/absolute detection) with the band's live
    gain and detector level, as measured by the processor. */
class AdaptivePanel final : public juce::Component
{
public:
    explicit AdaptivePanel (juce::AudioProcessorValueTreeState& state);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Live values from the processor meters (dB). */
    void setLive (const std::array<float, dsp::kNumAdaptiveBands>& gainDb, const std::array<float, dsp::kNumAdaptiveBands>& levelDb,
                  const std::array<bool, dsp::kNumAdaptiveBands>& enabled, const std::array<bool, dsp::kNumAdaptiveBands>& relative);

private:
    struct Band
    {
        std::unique_ptr<Toggle> on;
        std::unique_ptr<Knob> freq, q, thresh, range, attack, release, sens;
        std::unique_ptr<ChoiceBox> dir, detect;
        juce::Rectangle<int> area, meter;
    };

    std::array<Band, dsp::kNumAdaptiveBands> bands;
    std::array<float, dsp::kNumAdaptiveBands> gain {}, level {};
    std::array<bool, dsp::kNumAdaptiveBands> enabled {}, relativeMode {};
};

} // namespace zygote::eq::ui
