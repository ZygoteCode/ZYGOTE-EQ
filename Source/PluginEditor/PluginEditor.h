#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Analysis/SpectrumAnalyzer.h"
#include "DSP/ZPBA/EqDesign.h"
#include "DSP/ZPBA/Stability.h"
#include "Parameters/ParameterLayout.h"
#include "UI/AdaptivePanel.h"
#include "UI/DynamicsPanel.h"
#include "UI/PresetBrowser.h"
#include "UI/AnalysisPanel.h"
#include "UI/BandSliders.h"
#include "UI/Controls.h"
#include "UI/MatchPanel.h"
#include "UI/Meters.h"
#include "UI/MorphStrip.h"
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
class ZygoteEqEditor final : public juce::AudioProcessorEditor, public ui::ParameterMenuHost, private juce::Timer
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
    /** Shows one page of the bottom area: 0 graphic faders, 1 adaptive bands, 2 analysis, 3 match, 4 dynamic faders. */
    void showPage (int page);
    void showHistory (bool undo);
    void setPalette (ui::Palette palette);
    /** UI size (0.6.0): the whole interface scaled by 75 to 200 %, on top of the host's own display scale;
        a preference shared by every instance (ui-settings.json). */
    void setUserZoom (float zoom);
    [[nodiscard]] float getUserZoom() const noexcept { return userZoom; }
    void setScaleFactor (float newScale) override;
    void showParameterMenu (const juce::String& parameterId, juce::Component& target) override;
    void openPresetBrowser();
    /** Draw mode of the response display (the DRAW switch). */
    void setDrawMode (bool on);

private:
    bool learnRelative = true; // detection mode of the band being learned
    float linearWorstDb = 0.0f;       // linear phase: largest FIR deviation at a band centre
    std::uint32_t realisedVersion = 0; // last FIR response shown
    void timerCallback() override { refreshFromProcessor(); }
    void recomputeCurves (const dsp::EqParameters& p);
    void updateOverlays (const dsp::EqParameters& p);
    void refreshAnalysis();
    void configureAnalyzers();
    void showAnalyzerMenu();
    void showSpectrumMenu (float frequencyHz);
    void takeSnapshot();
    void setMaskingTarget (std::uint64_t id);
    void showCopyMenu();
    void setBandValue (int band, float db);
    void setParameter (const juce::String& id, float value);
    void useResonance (const ui::AnalysisPanel::Resonance& r);
    /** Listening sources are exclusive: starting one stops the others. */
    void listenBandPass (bool on, double frequencyHz, double q);
    void listenAdaptive (int band, bool delta, bool on);
    void refreshMatch();
    void updateLevelChange();
    void applyProblem (const ui::AnalysisPanel::Problem& p);

    ZygoteEqProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    params::ParameterReader reader;

    ui::PresetBar presetBar;
    ui::MenuButton undoButton { "UNDO" }, redoButton { "REDO" };
    ui::Toggle bypass;
    ui::SegmentedChoice modeSelector, layoutSelector;
    ui::ChoiceBox stereoBox;
    juce::TextButton preButton { "PRE" }, postButton { "POST" }, bandsButton { "BANDS" }, diffButton { "DIFF" },
        rangeButton { "RANGE 12" }, analyzerButton { "ANALYZER" };

    ui::SegmentedChoice phaseSelector, gainCompSelector;
    ui::ChoiceBox qualityBox, gainCompWeightBox;
    juce::TextButton slotButtons[3] { juce::TextButton ("A"), juce::TextButton ("B"), juce::TextButton ("C") };
    ui::MorphStrip morphStrip;
    juce::TextButton drawButton { "DRAW" };
    juce::TextButton copyButton { "COPY" }, matchButton { "MATCH" };
    juce::TextButton pageButtons[5] { juce::TextButton ("GRAPHIC"), juce::TextButton ("ADAPTIVE"), juce::TextButton ("ANALYSIS"),
                                      juce::TextButton ("MATCH"), juce::TextButton ("DYNAMIC") };

    ui::ResponseDisplay display;
    ui::BandSliders bands;
    ui::AdaptivePanel adaptivePanel;
    ui::DynamicsPanel dynamicsPanel;
    std::unique_ptr<ui::PresetBrowser> presetBrowser;
    ui::AnalysisPanel analysisPanel;
    ui::MatchPanel matchPanel;
    std::unique_ptr<juce::FileChooser> fileChooser;
    ui::LevelMeter inputMeter { "IN" }, outputMeter { "OUT" };
    juce::TextButton loudnessReset { "RESET" };
    ui::Knob inputGain, outputGain, scale, width, hpFreq, lpFreq;
    ui::Toggle hpOn, lpOn;
    ui::ChoiceBox hpSlope, lpSlope;
    ui::ChoiceBox characterBox; // 0.6.0
    ui::Knob drive;
    juce::TooltipWindow tooltips { this, 600 };

    dsp::SpectrumAnalyzer analyzerPre, analyzerPost, analyzerSc;
    bool analyzerFrozen = false, showSidechain = false;
    std::uint64_t maskingTarget = 0; // another instance shown for masking (0: none)
    int maskTick = 0, accessibilityTick = 0;
    juce::Label statusLabel;
    std::vector<float> fifoScratch;
    int fftOrder = 13, overlap = 4;
    double averagingSeconds = 0.25, peakFallDbPerSecond = 12.0, analyzerRate = 0.0;

    dsp::GraphicSolver solver;
    dsp::EqDesign lastDesign;
    dsp::StabilityReport stability;
    double levelChange = 0.0, inPeakHoldDb = -120.0, outPeakHoldDb = -120.0, inHoldTime = 0.0, outHoldTime = 0.0;
    // True peaks (dBTP, 10 s holds) and 10 s mean powers, for the crest-aware headroom read-out.
    double inTpHoldDb = -120.0, outTpHoldDb = -120.0, inTpTime = 0.0, outTpTime = 0.0, inMeanPower = 0.0, outMeanPower = 0.0;
    bool levelFromProgramme = false;
    int levelTick = 0;
    dsp::EqParameters lastParams;
    bool haveParams = false;
    dsp::LayoutId shownLayout = dsp::LayoutId::Third31;
    juce::String statusText;
    juce::Colour statusColour;
    juce::Rectangle<int> headerArea, statusArea, sideArea, processArea, lufsArea, gcReadoutArea;
    double lastTime = 0.0;
    int page = 0, analysisTick = 0;

    std::vector<std::pair<float, float>> resonanceMarks, problemRegions;
    float hostScale = 1.0f, userZoom = 1.0f; // UI size (0.6.0)
    static juce::var loadUiSettings();
    static void saveUiSetting (const juce::Identifier& key, const juce::var& value);
};

} // namespace zygote::eq
