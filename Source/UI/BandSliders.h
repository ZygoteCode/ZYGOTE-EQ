#pragma once

#include "DSP/ZPBA/BandLayout.h"
#include "UI/Controls.h"
#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <vector>

namespace zygote::eq::ui
{
/** Vertical fader of one graphic band. Ctrl/Cmd-click toggles its selection; right-click opens
    the band menu; Alt-click (held) listens to the band alone; everything else (drag, Shift for
    fine velocity mode, double-click to 0 dB, arrow keys, accessibility) is the standard JUCE
    slider behaviour. */
class BandFader final : public juce::Slider
{
public:
    BandFader();
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    std::function<void()> onToggleSelection;
    std::function<void()> onContextMenu;
    std::function<void (bool on)> onListen;

private:
    bool listening = false;
};

/** The graphic band section: one fader per band of the active layout, bound to that layout's own
    parameters, with frequency labels below and values above. Selected faders move together
    (the same dB offset), so a group of bands can be raised or cut at once. */
class BandSliders final : public juce::Component, private juce::Slider::Listener
{
public:
    /** dynamicRanges: the faders edit each band's dynamic range (DynamicsPanel) instead of its gain. */
    explicit BandSliders (juce::AudioProcessorValueTreeState& state, bool dynamicRanges = false);
    ~BandSliders() override;

    void setLayout (dsp::LayoutId layout);
    [[nodiscard]] dsp::LayoutId getLayout() const noexcept { return layout; }
    [[nodiscard]] const std::vector<bool>& getSelection() const noexcept { return selected; }
    void setSelection (const std::vector<bool>& s);
    void selectAll (bool on);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    /** Dynamic ranges: the change each band makes now (dB), drawn on its fader. */
    void setLiveGains (const std::array<float, dsp::kMaxBands>& gainDb);

    std::function<void()> onSelectionChanged;
    /** Alt-click on a fader: listen to that band alone while the button is held. */
    std::function<void (int band, bool on)> onListenBand;

private:
    void sliderValueChanged (juce::Slider*) override;
    void sliderDragStarted (juce::Slider*) override;
    void sliderDragEnded (juce::Slider*) override;
    void showMenu (int band);
    void applyToSelection (const std::function<float (int band, float value)>& f);
    juce::RangedAudioParameter* parameterFor (int band) const;
    void updateFaderSelectionLook();

    [[nodiscard]] juce::String idFor (int band) const;

    juce::AudioProcessorValueTreeState& state;
    const bool ranges = false;
    std::array<float, dsp::kMaxBands> live {};
    dsp::LayoutId layout = dsp::LayoutId::Third31;
    juce::OwnedArray<BandFader> faders;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments;
    std::vector<bool> selected;
    std::vector<float> dragStart;
    int draggingBand = -1;
    bool groupDrag = false;
};

} // namespace zygote::eq::ui
