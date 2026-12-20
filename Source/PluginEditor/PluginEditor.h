#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Analysis/SpectrumAnalyzer.h"
#include "DSP/ZPBA/EqDesign.h"
#include "Parameters/ParameterLayout.h"
#include "UI/BandSliders.h"
#include "UI/Controls.h"
#include "UI/Meters.h"
#include "UI/PresetBar.h"
#include "UI/ResponseDisplay.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote::eq
{
class ZygoteEqProcessor;

/** ZYGOTE EQ editor: header with presets and undo/redo, mode row, frequency response display,
    graphic faders, side panel (gains, scale, width, pass filters, meters) and a status bar with
    the stability report of the current curve. Visual identity shared with ZYGOTE COMP. */
class ZygoteEqEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ZygoteEqEditor (ZygoteEqProcessor&);
    ~ZygoteEqEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    /** Pulls meters, analyser data and parameter changes from the processor (also used by the
        off-screen snapshot tool). */
    void refreshFromProcessor();

private:
    void timerCallback() override { refreshFromProcessor(); }
    void recomputeCurves (const dsp::EqParameters& p);
    void configureAnalyzers();
    void showAnalyzerMenu();
    void setBandValue (int band, float db);

    ZygoteEqProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    params::ParameterReader reader;

    ui::PresetBar presetBar;
    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" };
    ui::Toggle bypass;
    ui::SegmentedChoice modeSelector, layoutSelector;
    ui::ChoiceBox stereoBox;
    juce::TextButton preButton { "PRE" }, postButton { "POST" }, bandsButton { "BANDS" }, diffButton { "DIFF" },
        rangeButton { "RANGE 12" }, analyzerButton { "ANALYZER" };
    ui::ResponseDisplay display;
    ui::BandSliders bands;
    ui::LevelMeter inputMeter { "IN" }, outputMeter { "OUT" };
    ui::Knob inputGain, outputGain, scale, width, hpFreq, lpFreq;
    ui::Toggle hpOn, lpOn;
    ui::ChoiceBox hpSlope, lpSlope;
    juce::TooltipWindow tooltips { this, 600 };

    dsp::SpectrumAnalyzer analyzerPre, analyzerPost;
    std::vector<float> fifoScratch;
    int fftOrder = 13, overlap = 4;
    double averagingSeconds = 0.25, peakFallDbPerSecond = 12.0, analyzerRate = 0.0;

    dsp::GraphicSolver solver;
    dsp::EqParameters lastParams;
    bool haveParams = false;
    dsp::LayoutId shownLayout = dsp::LayoutId::Third31;
    juce::String statusText;
    juce::Colour statusColour;
    juce::Rectangle<int> headerArea, statusArea, sideArea;
    double lastTime = 0.0;
};

} // namespace zygote::eq
