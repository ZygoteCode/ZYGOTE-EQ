#pragma once

#include "DSP/Analysis/SpectrumMatcher.h"
#include "UI/Theme.h"

#include <functional>

namespace zygote::eq::ui
{
/** Match EQ page: capture or load a reference, capture the programme, see both long-term spectra and
    the match curve (with the slider values it gives for the current layout), and apply it to the
    faders. Everything shown is computed with dsp::SpectrumMatcher, the code that apply uses. */
class MatchPanel final : public juce::Component
{
public:
    struct Model
    {
        dsp::SpectrumMatcher::Spectrum reference {}, source {};
        double referenceSeconds = 0.0, sourceSeconds = 0.0;
        juce::String referenceName;
        bool capturingRef = false, refFromSidechain = false, capturingSrc = false, sidechainPresent = false;
        float loadProgress = -1.0f; // -1 idle, 0..1 loading, -2 failed
        dsp::LayoutId layout = dsp::LayoutId::Third31;
    };

    MatchPanel();

    void setModel (const Model& m);
    void setSettings (const dsp::SpectrumMatcher::Settings& s);
    [[nodiscard]] dsp::SpectrumMatcher::Settings getSettings() const;

    std::function<void (bool reference, bool fromSidechain, bool source)> onCapture;
    std::function<void()> onLoadFile, onClearReference, onClearSource, onApply;
    std::function<void (const dsp::SpectrumMatcher::Settings&)> onSettingsChanged;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void setupKnob (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& tip);
    void settingsChanged();
    void recompute();
    float xFor (float hz, juce::Rectangle<float> r) const;

    juce::TextButton captureInput { "CAPTURE INPUT" }, captureSidechain { "SIDECHAIN" }, loadFile { "LOAD FILE..." },
        clearRef { "CLEAR" }, captureSource { "CAPTURE PROGRAMME" }, clearSrc { "CLEAR" }, apply { "APPLY TO FADERS" };
    juce::Slider amount, smoothing, range, low, high;
    juce::Label amountLabel, smoothingLabel, rangeLabel, lowLabel, highLabel;
    Model model;
    dsp::SpectrumMatcher::Spectrum refDb {}, srcDb {}, curve {};
    std::vector<double> sliders;
    bool haveRef = false, haveSrc = false;
    juce::Rectangle<int> plotArea, refRow, srcRow;
};

} // namespace zygote::eq::ui
