#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Analysis/SpectrumAnalyzer.h"
#include "DSP/ZPBA/EqDesign.h"
#include "Parameters/ParameterLayout.h"
#include "UI/AdaptivePanel.h"
#include "UI/AnalysisPanel.h"
#include "UI/BandSliders.h"
#include "UI/Controls.h"
#include "UI/Meters.h"
#include "UI/PresetBar.h"
#include "UI/ResponseDisplay.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote::eq
{
class ZygoteEqProcessor;

/** ZYGOTE EQ editor: header with presets and undo/redo; mode row (band mode, layout, stereo,
    display options); processing row (phase mode and quality, gain compensation, A/B/C with level
    matching); frequency response display with live adaptive curves, resonance markers and problem
    regions; a bottom area with three pages (graphic faders, adaptive bands, analysis); side panel
    (meters with BS.1770 loudness, gains, scale, width, pass filters) and a status bar with the
    stability report and the latency. Visual identity shared with ZYGOTE COMP. */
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
    /** Shows one page of the bottom area: 0 graphic faders, 1 adaptive bands, 2 analysis. */
    void showPage (int page);

private:
    void timerCallback() override { refreshFromProcessor(); }
    void recomputeCurves (const dsp::EqParameters& p);
    void updateOverlays (const dsp::EqParameters& p);
    void refreshAnalysis();
    void configureAnalyzers();
    void showAnalyzerMenu();
    void showCopyMenu();
    void setBandValue (int band, float db);
    void setParameter (const juce::String& id, float value);
    void useResonance (const ui::AnalysisPanel::Resonance& r);
    void applyProblem (const ui::AnalysisPanel::Problem& p);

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

    ui::SegmentedChoice phaseSelector, gainCompSelector;
    ui::ChoiceBox qualityBox, gainCompWeightBox;
    juce::TextButton slotButtons[3] { juce::TextButton ("A"), juce::TextButton ("B"), juce::TextButton ("C") };
    juce::TextButton copyButton { "COPY" }, matchButton { "MATCH" };
    juce::TextButton pageButtons[3] { juce::TextButton ("GRAPHIC"), juce::TextButton ("ADAPTIVE"), juce::TextButton ("ANALYSIS") };

    ui::ResponseDisplay display;
    ui::BandSliders bands;
    ui::AdaptivePanel adaptivePanel;
    ui::AnalysisPanel analysisPanel;
    ui::LevelMeter inputMeter { "IN" }, outputMeter { "OUT" };
    juce::TextButton loudnessReset { "RESET" };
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
    juce::Rectangle<int> headerArea, statusArea, sideArea, processArea, lufsArea, gcReadoutArea;
    double lastTime = 0.0;
    int page = 0, analysisTick = 0;

    std::vector<std::pair<float, float>> resonanceMarks, problemRegions;
};

} // namespace zygote::eq
