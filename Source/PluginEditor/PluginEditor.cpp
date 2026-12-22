#include "PluginEditor/PluginEditor.h"

#include <complex>

#include "DSP/Filters/BiquadDesign.h"
#include "PluginProcessor/PluginProcessor.h"

namespace zygote::eq
{
namespace
{
    namespace c = ui::colours;
    constexpr int kDisplayPoints = 360;

    void styleToggleButton (juce::TextButton& b, const juce::String& tip, bool on)
    {
        b.setClickingTogglesState (true);
        b.setToggleState (on, juce::dontSendNotification);
        b.setTooltip (tip);
        b.setWantsKeyboardFocus (true);
    }

    juce::String lufs (float v)
    {
        return v <= -99.0f ? juce::String ("  -inf") : juce::String (v, 1);
    }
} // namespace

ZygoteEqEditor::ZygoteEqEditor (ZygoteEqProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      reader (p.getValueTreeState()),
      presetBar (p.getPresetManager(), p.getValueTreeState()),
      bypass (p.getValueTreeState(), params::id::bypass, "BYPASS", "Click-free bypass (20 ms cross-fade), aligned with the latency."),
      modeSelector (p.getValueTreeState(), params::id::mode, { "CLASSIC", "PRECISION", "MUSICAL", "PERCEPTUAL" }, "Band mode",
                    { "Classic: constant-Q bands at the slider gains. Neighbouring bands add up, as on a traditional graphic EQ.",
                      "Precision (ZPBA): the sliders are target gains; the band filters are solved so the summed response hits "
                      "every slider at its band centre.",
                      "Musical: proportional-Q bands, wide for small moves and narrower for large ones (Width scales them).",
                      "Perceptual: the Precision bands, solved for the smallest error the ear resolves between the band centres "
                      "(auditory filter widths, ERB). Between centres the curve follows the sliders more closely; at the centres "
                      "it may miss a steep setting by a fraction of a dB." }),
      layoutSelector (p.getValueTreeState(), params::id::layout, { "10", "15", "31" }, "Band layout",
                      { "10 bands, one octave apart (31.5 Hz - 16 kHz).", "15 bands, two-thirds of an octave apart (25 Hz - 16 kHz).",
                        "31 bands, one-third of an octave apart (20 Hz - 20 kHz)." }),
      stereoBox (p.getValueTreeState(), params::id::stereo, "Stereo",
                 "Process both channels, only the mid or side signal, or only the left or right channel."),
      phaseSelector (p.getValueTreeState(), params::id::phase, { "MIN PHASE", "LINEAR", "NATURAL" }, "Phase mode",
                     { "Minimum phase: IIR filters, zero latency (the analog-like phase of the curve).",
                       "Linear phase: an FIR with exactly the same magnitude and no phase shift; adds latency (shown in the status "
                       "bar) and pre-ringing on strong low-frequency moves.",
                       "Natural phase: an FIR with the magnitude and the phase of the analog filters, also near Nyquist where IIR "
                       "filters bend; 64 samples of latency at 48 kHz (1.3 ms), no pre-ringing beyond it." }),
      gainCompSelector (p.getValueTreeState(), params::id::gainComp, { "OFF", "CURVE", "PROGRAM" }, "Gain compensation",
                        { "No gain compensation.",
                          "Compensate the level change the curve would cause on a reference spectrum (-4.5 dB/octave).",
                          "Compensate the level change the curve causes on the long-term spectrum of the input (measured over 5 s)." }),
      qualityBox (p.getValueTreeState(), params::id::linQuality, "Quality",
                  "Length of the FIR at 48 kHz: Lowest 512, Lower 1024, Low 2048, Standard 4096, High 8192, Max 16384, Ultra 32768 "
                  "taps. Linear phase: latency half the length (Lowest: 256 samples, 5.3 ms). Natural phase: latency 64 samples "
                  "whatever the length. Longer = more accurate at low frequencies.", params::qualityDisplayOrder()),
      gainCompWeightBox (p.getValueTreeState(), params::id::gainCompWeight, "Weighting",
                         "RMS: plain power. Loudness: K-weighted power (BS.1770), closer to perceived loudness."),
      bands (p.getValueTreeState()),
      adaptivePanel (p.getValueTreeState()),
      dynamicsPanel (p.getValueTreeState()),
      inputGain (p.getValueTreeState(), params::id::inputGain, "Input", c::metalLight, "Gain before the equalizer."),
      outputGain (p.getValueTreeState(), params::id::outputGain, "Output", c::metalLight, "Gain after the equalizer."),
      scale (p.getValueTreeState(), params::id::scale, "Scale", c::target,
             "Curve scale: multiplies every slider (0 % = flat, 100 % = as drawn, 200 % = doubled)."),
      width (p.getValueTreeState(), params::id::width, "Width", c::bandCurve, "Bandwidth factor of the Musical mode bands."),
      hpFreq (p.getValueTreeState(), params::id::hpFreq, "HP Freq", c::passFilter, "High-pass cutoff (-3 dB, Butterworth)."),
      lpFreq (p.getValueTreeState(), params::id::lpFreq, "LP Freq", c::passFilter, "Low-pass cutoff (-3 dB, Butterworth)."),
      hpOn (p.getValueTreeState(), params::id::hpOn, "HIGH-PASS", "Enable the high-pass filter."),
      lpOn (p.getValueTreeState(), params::id::lpOn, "LOW-PASS", "Enable the low-pass filter."),
      hpSlope (p.getValueTreeState(), params::id::hpSlope, "HP Slope", "High-pass slope, 6 to 48 dB per octave."),
      lpSlope (p.getValueTreeState(), params::id::lpSlope, "LP Slope", "Low-pass slope, 6 to 48 dB per octave."),
      characterBox (p.getValueTreeState(), params::id::character, "Character",
                    "Analog-style saturation after the curve, oversampled (no latency). Clean: untouched. Subtle: soft, odd "
                    "harmonics. Warm: asymmetric, second harmonic first. Tape: the highs saturate first. Small signals pass "
                    "unchanged; louder ones bend."),
      drive (p.getValueTreeState(), params::id::drive, "Drive", c::metalLight,
             "How hard the signal hits the character curve, 0 to 24 dB; the level is compensated (small signals keep "
             "their gain).")
{
    processor.setEditorOpen (true);
    layoutSelector.onSelect = [this] (int previous, int next) {
        // Carry the current curve over to the new layout's own sliders (undoable).
        params::convertCurve (processor.getValueTreeState(), static_cast<dsp::LayoutId> (previous), static_cast<dsp::LayoutId> (next));
    };

    undoButton.setTooltip ("Undo the last change (Ctrl+Z).");
    redoButton.setTooltip ("Redo (Ctrl+Y).");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };
    undoButton.setTooltip ("Undo the last change (Ctrl+Z). Right-click: the history, to go back several steps at once.");
    redoButton.setTooltip ("Redo (Ctrl+Y). Right-click: the history of undone steps.");
    undoButton.onRightClick = [this] { showHistory (true); };
    redoButton.onRightClick = [this] { showHistory (false); };

    styleToggleButton (preButton, "Show the input spectrum (before the equalizer).", true);
    styleToggleButton (postButton, "Show the output spectrum (after the equalizer).", true);
    styleToggleButton (bandsButton, "Show the response of every band.", true);
    styleToggleButton (diffButton, "Show the difference between the target curve and the result of the bands.", false);
    for (auto* b : { &preButton, &postButton, &bandsButton, &diffButton })
        b->onClick = [this] {
            auto o = display.getOptions();
            o.showPre = preButton.getToggleState();
            o.showPost = postButton.getToggleState();
            o.showBands = bandsButton.getToggleState();
            o.showDifference = diffButton.getToggleState();
            display.setOptions (o);
        };
    rangeButton.setTooltip ("Vertical range of the response display.");
    rangeButton.onClick = [this] {
        auto o = display.getOptions();
        o.rangeDb = o.rangeDb >= 24.0f ? 6.0f : (o.rangeDb >= 18.0f ? 24.0f : (o.rangeDb >= 12.0f ? 18.0f : 12.0f));
        rangeButton.setButtonText (juce::String (juce::CharPointer_UTF8 ("RANGE \xc2\xb1")) + juce::String ((int) o.rangeDb));
        display.setOptions (o);
    };
    analyzerButton.setTooltip ("Analyser settings: FFT size, averaging, peak hold, smoothing and display tilt.");
    analyzerButton.onClick = [this] { showAnalyzerMenu(); };

    // A / B / C.
    const char* slotTips[3] = { "Curve A. Switching keeps every curve; session settings (phase, gain compensation, bypass) are shared.",
                                "Curve B (starts as a copy of the current curve the first time).", "Curve C (starts as a copy of the current curve the first time)." };
    for (int s = 0; s < 3; ++s)
    {
        slotButtons[s].setRadioGroupId (4711);
        slotButtons[s].setClickingTogglesState (false);
        slotButtons[s].setTooltip (slotTips[s]);
        slotButtons[s].onClick = [this, s] { processor.selectSlot (s); };
    }
    copyButton.setTooltip ("Copy one curve slot to another, or store the current curve (for example a morph blend) in a slot.");
    morphStrip.setMargin (17.0f);
    morphStrip.onBegin = [this] { processor.beginMorph(); };
    morphStrip.onMove = [this] (double position) { processor.morphTo (position); };
    morphStrip.onEnd = [this] { processor.endMorph(); };
    styleToggleButton (drawButton, "Draw the curve: drag across the display to set every slider the path crosses (Ctrl + drag "
                                   "draws without this switch). The whole stroke is one undo step.", false);
    drawButton.onClick = [this] { display.setDrawMode (drawButton.getToggleState()); };
    display.setComponentID ("display");
    morphStrip.setComponentID ("morph");
    copyButton.onClick = [this] { showCopyMenu(); };
    styleToggleButton (matchButton, "Level match: every curve is heard at the loudness of the input (programme gain compensation, "
                                    "K-weighted), so A/B/C comparisons are not decided by volume.", false);
    matchButton.onClick = [this] { processor.setLevelMatched (matchButton.getToggleState()); };

    // Pages of the bottom area.
    const char* pageTips[5] = { "Graphic faders (Alt-click a fader to listen to its band).",
                                "Adaptive bands: act only while their condition holds.",
                                "Resonance detector and spectral problem finder.",
                                "Match EQ: move the programme's long-term spectrum towards a reference.",
                                "Dynamic faders: every fader can move with the level of its own band." };
    for (int i = 0; i < 5; ++i)
    {
        pageButtons[i].setRadioGroupId (4712);
        pageButtons[i].setClickingTogglesState (false);
        pageButtons[i].setTooltip (pageTips[i]);
        pageButtons[i].onClick = [this, i] { showPage (i); };
    }

    loudnessReset.setTooltip ("Restart the integrated loudness measurement (BS.1770, gated).");
    loudnessReset.onClick = [this] { processor.resetIntegratedLoudness(); };

    display.onBandGestureBegin = [this] (int b) {
        if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, b)))
            prm->beginChangeGesture();
    };
    display.onBandValue = [this] (int b, float v) { setBandValue (b, v); };
    display.onSpectrumMenu = [this] (float hz) { showSpectrumMenu (hz); };
    display.onBandGestureEnd = [this] (int b) {
        if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, b)))
            prm->endChangeGesture();
    };
    display.onAudition = [this] (bool on, float hz) {
        listenBandPass (on, hz, 4.0);
        analysisPanel.setListening (-1, -1);
    };
    bands.onListenBand = [this] (int b, bool on) {
        // The band alone: a band-pass at its centre with the bandwidth of the current mode.
        const auto p = reader.read();
        const auto& layout = dsp::bandLayout (p.layout);
        if (b < 0 || b >= layout.numBands)
            return;
        double q = dsp::GraphicSolver::precisionQ (p.layout);
        if (p.mode == dsp::BandMode::Classic)
            q = dsp::GraphicSolver::nominalQ (p.layout);
        else if (p.mode == dsp::BandMode::Musical)
            q = dsp::GraphicSolver::musicalQ (p.layout, p.activeGains()[(size_t) b], p.width);
        listenBandPass (on, layout.centreHz[(size_t) b], q);
        analysisPanel.setListening (-1, -1);
    };
    adaptivePanel.onListen = [this] (int b, bool delta, bool on) { listenAdaptive (b, delta, on); };
    adaptivePanel.onLearn = [this] (int b, bool on) {
        if (on)
        {
            learnRelative = params::ParameterReader (processor.getValueTreeState()).read().adaptive[(size_t) b].relative;
            processor.startLearning (b, 8.0);
        }
        else
            processor.cancelLearning();
    };

    matchPanel.setSettings (processor.getMatchSettings());
    matchPanel.onCapture = [this] (bool ref, bool fromSidechain, bool src) { processor.setMatchCapture (ref, fromSidechain, src); };
    matchPanel.onClearReference = [this] { processor.clearMatch (true, false); };
    matchPanel.onClearSource = [this] { processor.clearMatch (false, true); };
    matchPanel.onSettingsChanged = [this] (const dsp::SpectrumMatcher::Settings& s) { processor.setMatchSettings (s); };
    matchPanel.onApply = [this] { processor.applyMatch (matchPanel.getSettings()); };
    matchPanel.onLoadFile = [this] {
        fileChooser = std::make_unique<juce::FileChooser> ("Reference audio file", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& chooser) {
                                      const auto file = chooser.getResult();
                                      if (file.existsAsFile())
                                          processor.loadMatchReference (file);
                                  });
    };
    bands.onSelectionChanged = [this] {
        if (haveParams)
            recomputeCurves (lastParams);
    };

    analysisPanel.onAnalysisToggled = [this] (bool r, bool pr) { processor.setAnalysisEnabled (r, pr); };
    analysisPanel.onReset = [this] { processor.resetAnalysis(); };
    analysisPanel.onListen = [this] (bool on, double f, double q) { listenBandPass (on, f, q); };
    analysisPanel.onUseResonance = [this] (const ui::AnalysisPanel::Resonance& r) { useResonance (r); };
    analysisPanel.onApplyProblem = [this] (const ui::AnalysisPanel::Problem& pr) { applyProblem (pr); };
    analysisPanel.setAnalysisState (processor.isResonanceAnalysisOn(), processor.isProblemAnalysisOn());

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &presetBar, &undoButton, &redoButton, &bypass, &modeSelector, &layoutSelector, &stereoBox, &preButton, &postButton,
             &bandsButton, &diffButton, &rangeButton, &analyzerButton, &phaseSelector, &qualityBox, &gainCompSelector,
             &gainCompWeightBox, &slotButtons[0], &slotButtons[1], &slotButtons[2], &morphStrip, &copyButton, &matchButton,
             &drawButton, &pageButtons[0], &pageButtons[1], &pageButtons[2], &pageButtons[3], &pageButtons[4], &display, &bands, &adaptivePanel, &dynamicsPanel,
             &analysisPanel, &matchPanel, &inputMeter, &outputMeter,
             &loudnessReset, &inputGain, &outputGain, &scale, &width, &hpFreq, &lpFreq, &hpOn, &lpOn, &hpSlope, &lpSlope,
             &characterBox, &drive })
        addAndMakeVisible (comp);

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    // The palette is a user preference shared by every instance (ui-settings.json next to the presets).
    {
        const auto settings = juce::JSON::parse (presets::PresetManager::getRootDirectory().getChildFile ("ui-settings.json").loadFileAsString());
        ui::applyPalette (settings["palette"].toString() == "colourblind" ? ui::Palette::ColourBlindSafe : ui::Palette::Standard);
        lookAndFeel.applyColours();
    }
    setLookAndFeel (&lookAndFeel);
    display.setTitle ("Frequency response");
    presetBar.onBrowse = [this] { openPresetBrowser(); };
    inputMeter.setTitle ("Input level");
    outputMeter.setTitle ("Output level");
    // The status line is painted; this transparent label carries the same text for screen readers.
    statusLabel.setColour (juce::Label::textColourId, juce::Colours::transparentBlack);
    statusLabel.setInterceptsMouseClicks (false, false);
    statusLabel.setTitle ("Status");
    addAndMakeVisible (statusLabel);

    stereoBox.setHorizontal (true);
    qualityBox.setHorizontal (true);
    gainCompWeightBox.setHorizontal (true);
    rangeButton.setButtonText (juce::String (juce::CharPointer_UTF8 ("RANGE \xc2\xb1")) + "12");
    fifoScratch.resize (1 << 15);
    configureAnalyzers();
    display.setSpectra (&analyzerPre, &analyzerPost);
    showPage (0);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1100, 720, 2400, 1500);
    setSize (1280, 860);
    // UI size: the preference of the last session (1 = 100 %).
    if (const float zoom = juce::jlimit (0.75f, 2.0f, (float) (double) loadUiSettings().getProperty ("zoom", 1.0)); zoom != 1.0f)
    {
        userZoom = zoom;
        AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
    }
    refreshFromProcessor();
    startTimerHz (30);
}

ZygoteEqEditor::~ZygoteEqEditor()
{
    processor.setEditorOpen (false);
    processor.setSidechainSpectrum (false);
    if (maskingTarget != 0)
        MaskingRegistry::instance().removeViewer();
    stopTimer();
    processor.setAudition (false, 1000.0, 4.0);
    processor.setAdaptiveListen (-1, false);
    if (processor.isMorphing())
        processor.endMorph();
    setLookAndFeel (nullptr);
}

void ZygoteEqEditor::showPage (int newPage)
{
    page = juce::jlimit (0, 4, newPage);
    for (int i = 0; i < 5; ++i)
        pageButtons[i].setToggleState (i == page, juce::dontSendNotification);
    bands.setVisible (page == 0);
    dynamicsPanel.setVisible (page == 4);
    adaptivePanel.setVisible (page == 1);
    analysisPanel.setVisible (page == 2);
    matchPanel.setVisible (page == 3);
    if (page == 3)
        refreshMatch();
}

void ZygoteEqEditor::setDrawMode (bool on)
{
    drawButton.setToggleState (on, juce::dontSendNotification);
    display.setDrawMode (on);
}

void ZygoteEqEditor::configureAnalyzers()
{
    analyzerRate = processor.getCurrentSampleRate();
    analyzerPre.configure (analyzerRate, fftOrder, overlap, averagingSeconds, peakFallDbPerSecond);
    analyzerPost.configure (analyzerRate, fftOrder, overlap, averagingSeconds, peakFallDbPerSecond);
    analyzerSc.configure (analyzerRate, fftOrder, overlap, averagingSeconds, peakFallDbPerSecond);
}

void ZygoteEqEditor::showAnalyzerMenu()
{
    juce::PopupMenu m, sizes, avg, smooth, tilt;
    for (int o = 11; o <= 15; ++o)
        sizes.addItem (100 + o, juce::String (1 << o) + " points (" + juce::String ((analyzerRate > 0 ? analyzerRate : 48000.0) / (1 << o), 1)
                                    + " Hz per bin)", true, fftOrder == o);
    const double averages[] = { 0.0, 0.1, 0.25, 0.5, 1.0, 3.0 };
    for (int i = 0; i < 6; ++i)
        avg.addItem (200 + i, averages[i] == 0.0 ? juce::String ("Off") : juce::String (averages[i], 2) + " s", true,
                     std::abs (averagingSeconds - averages[i]) < 1.0e-9);
    const float smooths[] = { 0.0f, 1.0f / 24.0f, 1.0f / 12.0f, 1.0f / 6.0f, 1.0f / 3.0f };
    const char* smoothNames[] = { "Off", "1/24 octave", "1/12 octave", "1/6 octave", "1/3 octave" };
    for (int i = 0; i < 5; ++i)
        smooth.addItem (300 + i, smoothNames[i], true, std::abs (display.getOptions().smoothingOctaves - smooths[i]) < 1.0e-6f);
    const float tilts[] = { 0.0f, 3.0f, 4.5f };
    for (int i = 0; i < 3; ++i)
        tilt.addItem (400 + i, juce::String (tilts[i], 1) + " dB/octave", true, std::abs (display.getOptions().tiltDbPerOctave - tilts[i]) < 1.0e-6f);
    m.addSubMenu ("FFT size", sizes);
    m.addSubMenu ("Averaging", avg);
    m.addSubMenu ("Smoothing", smooth);
    m.addSubMenu ("Display tilt", tilt);
    m.addItem (500, "Peak hold", true, display.getOptions().peakHold);
    m.addSeparator();
    m.addItem (600, "Freeze the analyser", true, analyzerFrozen);
    m.addItem (601, "Take a snapshot of the output spectrum");
    m.addItem (602, "Clear the snapshot");
    m.addItem (603, "Show the sidechain spectrum", true, showSidechain);
    m.addItem (604, "Show the phase response", true, display.getOptions().showPhase);
    m.addItem (605, "Show the group delay (latency included)", true, display.getOptions().showGroupDelay);
    juce::PopupMenu masking;
    masking.addItem (699, "None", true, maskingTarget == 0);
    const auto others = MaskingRegistry::instance().others (processor.getMaskingId(), 0.0, false);
    for (size_t i = 0; i < others.size() && i < 64; ++i)
        masking.addItem (700 + (int) i, others[i].name, true, others[i].id == maskingTarget);
    if (others.empty())
        masking.addItem (698, "(no other ZYGOTE EQ in this host process)", false);
    m.addSubMenu ("Masking: compare with", masking);
    m.addSeparator();
    m.addItem (800, "Colour-blind safe palette", true, ui::currentPalette() == ui::Palette::ColourBlindSafe);
    juce::PopupMenu sizeMenu;
    const float zooms[] = { 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
    for (int i = 0; i < 6; ++i)
        sizeMenu.addItem (810 + i, juce::String (juce::roundToInt (zooms[i] * 100.0f)) + " %", true, std::abs (userZoom - zooms[i]) < 1.0e-3f);
    m.addSubMenu ("UI size", sizeMenu);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&analyzerButton), [this, averages, smooths, tilts, others] (int r) {
        auto o = display.getOptions();
        if (r >= 111 && r <= 115) { fftOrder = r - 100; configureAnalyzers(); }
        else if (r >= 200 && r < 206) { averagingSeconds = averages[r - 200]; configureAnalyzers(); }
        else if (r >= 300 && r < 305) { o.smoothingOctaves = smooths[r - 300]; display.setOptions (o); }
        else if (r >= 400 && r < 403) { o.tiltDbPerOctave = tilts[r - 400]; display.setOptions (o); }
        else if (r == 500) { o.peakHold = ! o.peakHold; display.setOptions (o); }
        else if (r == 600) analyzerFrozen = ! analyzerFrozen;
        else if (r == 601) takeSnapshot();
        else if (r == 602) display.setSnapshot ({}, {}, {});
        else if (r == 603)
        {
            showSidechain = ! showSidechain;
            processor.setSidechainSpectrum (showSidechain);
            display.setSidechainSpectrum (showSidechain ? &analyzerSc : nullptr);
        }
        else if (r == 604) { o.showPhase = ! o.showPhase; o.showGroupDelay = false; display.setOptions (o); }
        else if (r == 605) { o.showGroupDelay = ! o.showGroupDelay; o.showPhase = false; display.setOptions (o); }
        else if (r == 699) setMaskingTarget (0);
        else if (r == 800) setPalette (ui::currentPalette() == ui::Palette::Standard ? ui::Palette::ColourBlindSafe : ui::Palette::Standard);
        else if (r >= 810 && r < 816) setUserZoom (0.75f + 0.25f * (float) (r - 810));
        else if (r >= 700 && r < 700 + (int) others.size()) setMaskingTarget (others[(size_t) (r - 700)].id);
    });
}

void ZygoteEqEditor::showCopyMenu()
{
    juce::PopupMenu m;
    const char* names[3] = { "A", "B", "C" };
    for (int from = 0; from < 3; ++from)
        for (int to = 0; to < 3; ++to)
            if (from != to)
                m.addItem (1 + from * 3 + to, juce::String ("Copy ") + names[from] + " to " + names[to]);
    m.addSeparator();
    for (int to = 0; to < 3; ++to)
        m.addItem (100 + to, juce::String ("Store the current curve in ") + names[to]);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&copyButton), [this] (int r) {
        if (r >= 100)
            processor.storeToSlot (r - 100);
        else if (r > 0)
            processor.copySlot ((r - 1) / 3, (r - 1) % 3);
    });
}

void ZygoteEqEditor::listenBandPass (bool on, double frequencyHz, double q)
{
    if (on)
    {
        processor.setAdaptiveListen (-1, false);
        adaptivePanel.setListening (-1, false);
    }
    processor.setAudition (on, frequencyHz, q);
}

void ZygoteEqEditor::listenAdaptive (int band, bool delta, bool on)
{
    if (on)
    {
        processor.setAudition (false, 1000.0, 4.0);
        analysisPanel.setListening (-1, -1);
        processor.setAdaptiveListen (band, delta);
        adaptivePanel.setListening (band, delta);
    }
    else
    {
        processor.setAdaptiveListen (-1, false);
        adaptivePanel.setListening (-1, false);
    }
}

void ZygoteEqEditor::refreshMatch()
{
    const auto spectra = processor.getMatchSpectra();
    ui::MatchPanel::Model model;
    model.reference = spectra.reference;
    model.source = spectra.source;
    model.referenceSeconds = spectra.referenceSeconds;
    model.sourceSeconds = spectra.sourceSeconds;
    model.referenceName = spectra.referenceName;
    model.capturingRef = processor.isCapturingReference();
    model.refFromSidechain = processor.isReferenceFromSidechain();
    model.capturingSrc = processor.isCapturingSource();
    model.sidechainPresent = processor.getMeters().sidechainPresent.load();
    model.loadProgress = processor.getMatchLoadProgress();
    model.layout = reader.read().layout;
    matchPanel.setModel (model);
}

void ZygoteEqEditor::updateLevelChange()
{
    // Level change of the curve on the programme (problem finder spectrum, when analysed) or on the
    // reference spectrum of the gain compensation.
    std::array<double, dsp::ProblemFinder::kBands> levels {};
    levelFromProgramme = processor.getProgrammeBandLevels (levels);
    if (levelFromProgramme)
    {
        std::array<double, dsp::ProblemFinder::kBands> centres {};
        for (int b = 0; b < dsp::ProblemFinder::kBands; ++b)
            centres[(size_t) b] = dsp::ProblemFinder::bandCentreHz (b);
        levelChange = dsp::levelChangeDb (lastDesign, levels.data(), centres.data(), dsp::ProblemFinder::kBands);
    }
    else
        levelChange = dsp::referenceLevelChangeDb (lastDesign);
}

void ZygoteEqEditor::setBandValue (int band, float db)
{
    if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, band)))
        prm->setValueNotifyingHost (prm->convertTo0to1 (db));
}

void ZygoteEqEditor::setParameter (const juce::String& id, float value)
{
    if (auto* prm = processor.getValueTreeState().getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (value));
        prm->endChangeGesture();
    }
}

void ZygoteEqEditor::useResonance (const ui::AnalysisPanel::Resonance& r)
{
    // The first free adaptive band (or the last one) becomes a relative, cut-only band on the resonance.
    const auto p = reader.read();
    int band = dsp::kNumAdaptiveBands - 1;
    for (int k = 0; k < dsp::kNumAdaptiveBands; ++k)
        if (! p.adaptive[(size_t) k].enabled)
        {
            band = k;
            break;
        }
    namespace a = params::adaptive;
    processor.getUndoManager().beginNewTransaction();
    setParameter (params::adaptiveId (band, a::freq), (float) r.frequency);
    setParameter (params::adaptiveId (band, a::q), (float) juce::jlimit (2.0, 20.0, r.q));
    setParameter (params::adaptiveId (band, a::detect), 0.0f); // relative
    setParameter (params::adaptiveId (band, a::dir), 0.0f);    // cut
    setParameter (params::adaptiveId (band, a::thresh), 3.0f);
    setParameter (params::adaptiveId (band, a::range), (float) juce::jlimit (3.0, 12.0, std::abs (r.cutDb)));
    setParameter (params::adaptiveId (band, a::on), 1.0f);
    showPage (1);
}

void ZygoteEqEditor::applyProblem (const ui::AnalysisPanel::Problem& pr)
{
    processor.getUndoManager().beginNewTransaction();
    if (pr.kind == static_cast<int> (dsp::ProblemFinder::Kind::Rumble))
    {
        setParameter (params::id::hpFreq, 30.0f);
        setParameter (params::id::hpSlope, 3.0f); // 24 dB/oct
        setParameter (params::id::hpOn, 1.0f);
        return;
    }
    // A starting move: half of the measured deviation, at most 4 dB, on the sliders of the region.
    const double delta = -juce::jlimit (-4.0, 4.0, 0.5 * pr.deviationDb);
    const auto p = reader.read();
    const auto& layout = dsp::bandLayout (p.layout);
    for (int b = 0; b < layout.numBands; ++b)
    {
        const double fc = layout.centreHz[(size_t) b];
        if (fc < pr.lowHz * 0.99 || fc > pr.highHz * 1.01)
            continue;
        const double value = juce::jlimit (-dsp::kMaxSliderDb, dsp::kMaxSliderDb, p.activeGains()[(size_t) b] + delta);
        setParameter (params::bandId (p.layout, b), (float) (std::round (value * 10.0) / 10.0));
    }
}

bool ZygoteEqEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        return processor.getUndoManager().undo();
    if (key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0)
        || key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
        return processor.getUndoManager().redo();
    return false;
}

void ZygoteEqEditor::recomputeCurves (const dsp::EqParameters& p)
{
    const double fs = processor.getCurrentSampleRate();
    const auto design = dsp::makeDesign (p, fs, solver);
    lastDesign = design;
    stability = dsp::analyseStability (design, p);
    updateLevelChange();
    const auto& layout = dsp::bandLayout (p.layout);
    const float maxF = (float) std::min (20000.0, 0.49 * fs);

    ui::ResponseDisplay::Curves cv;
    cv.freqs.resize (kDisplayPoints);
    cv.target.resize (kDisplayPoints);
    cv.actual.resize (kDisplayPoints);
    cv.difference.resize (kDisplayPoints);
    cv.bands.assign ((size_t) layout.numBands, std::vector<float> (kDisplayPoints));
    float peakDb = -1000.0f, troughDb = 1000.0f, peakHz = 1000.0f;
    for (int i = 0; i < kDisplayPoints; ++i)
    {
        const double f = 20.0 * std::pow (maxF / 20.0, (double) i / (kDisplayPoints - 1));
        cv.freqs[(size_t) i] = (float) f;
        const float t = (float) dsp::targetCurveDb (p, f);
        const float bandsDb = (float) design.bandsMagnitudeDb (f, fs);
        const float total = (float) design.magnitudeDb (f, fs);
        cv.target[(size_t) i] = t;
        cv.actual[(size_t) i] = total;
        cv.difference[(size_t) i] = t - bandsDb;
        for (int b = 0; b < layout.numBands; ++b)
            cv.bands[(size_t) b][(size_t) i] = (float) design.bandMagnitudeDb (b, f, fs);
        if (total > peakDb) { peakDb = total; peakHz = (float) f; }
        troughDb = std::min (troughDb, total);
    }
    // Linear phase: the display shows what the FIR really does (the window limits the resolution at low
    // frequencies; the design is corrected at the fader centres, the rest is shown as it is).
    linearWorstDb = 0.0f;
    if (dsp::isFirPhase (p.phase))
    {
        dsp::LinearPhaseEngine::Realised r;
        processor.getLinearRealised (r);
        realisedVersion = r.version;
        if (r.valid && r.quality == dsp::LinearPhaseEngine::codeOf (p.linearQuality, p.phase == dsp::PhaseMode::Natural))
        {
            const double lo = std::log ((double) r.hz.front()), span = std::log ((double) r.hz.back()) - lo;
            peakDb = -1000.0f;
            troughDb = 1000.0f;
            for (int i = 0; i < kDisplayPoints; ++i)
            {
                const double pos = juce::jlimit (0.0, (double) (r.kPoints - 1), (std::log ((double) cv.freqs[(size_t) i]) - lo) / span * (r.kPoints - 1));
                const int j = juce::jmin ((int) pos, r.kPoints - 2);
                const float t = (float) (pos - j);
                const float v = r.db[(size_t) j] + t * (r.db[(size_t) j + 1] - r.db[(size_t) j]);
                cv.actual[(size_t) i] = v;
                if (v > peakDb) { peakDb = v; peakHz = cv.freqs[(size_t) i]; }
                troughDb = std::min (troughDb, v);
            }
            linearWorstDb = r.worstCentreDb;
        }
    }
    double maxDeviation = 0.0;
    for (int b = 0; b < layout.numBands; ++b)
    {
        const double fc = layout.centreHz[(size_t) b];
        cv.centres.push_back ((float) fc);
        cv.sliderDb.push_back ((float) p.activeGains()[(size_t) b]);
        if (fc < 0.49 * fs)
            maxDeviation = std::max (maxDeviation, std::abs (design.bandsMagnitudeDb (fc, fs) - dsp::targetCurveDb (p, fc)));
    }
    // Phase (the latency removed) and group delay (the latency included) of what plays (0.6.0): the IIR cascade,
    // the analog prototype (natural phase) or no phase at all (linear phase: a pure delay).
    {
        const bool natural = p.phase == dsp::PhaseMode::Natural, linearMode = p.phase == dsp::PhaseMode::Linear;
        const double delayMs = dsp::isFirPhase (p.phase) ? 1000.0 * dsp::LinearPhaseEngine::latencyFor (fs, p.linearQuality, natural) / fs : 0.0;
        auto phaseAt = [&] (double f) {
            return linearMode ? 0.0 : std::arg (natural ? design.analogResponse (f) : design.digitalResponse (f, fs));
        };
        constexpr double pi = juce::MathConstants<double>::pi;
        cv.phaseDeg.resize (kDisplayPoints);
        cv.groupDelayMs.resize (kDisplayPoints);
        for (int i = 0; i < kDisplayPoints; ++i)
        {
            const double f = cv.freqs[(size_t) i], df = 1.0e-3 * f;
            cv.phaseDeg[(size_t) i] = (float) (phaseAt (f) * 180.0 / pi);
            const double dphi = std::remainder (phaseAt (f + df) - phaseAt (f - df), 2.0 * pi);
            cv.groupDelayMs[(size_t) i] = (float) (delayMs - 1000.0 * dphi / (2.0 * pi * 2.0 * df));
        }
    }
    cv.selected = bands.getSelection();
    cv.passFilters = p.hpOn || p.lpOn;
    display.setCurves (std::move (cv));

    // Stability report (docs/MATHEMATICAL_MODEL.md sections 5 and 10): what the curve really does.
    auto hz = [] (double f) {
        return f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
    };
    juce::String s = juce::String (dsp::bandModeName (p.mode)).toUpperCase() + " - ";
    statusColour = c::textSecondary;
    if (stability.numPeaks > 0)
    {
        const auto& pk = stability.peaks[0];
        s << "the curve rises " << juce::String (pk.excessDb, 1) << " dB above the target at " << hz (pk.frequencyHz);
        if (stability.numPeaks > 1)
            s << " (" << (stability.numPeaks - 1) << " more)";
        s << (p.mode == dsp::BandMode::Classic || p.mode == dsp::BandMode::Musical ? ": neighbouring bands add up"
                                                                                 : ": target finer than the bands");
        statusColour = c::meterMid;
    }
    else if (p.mode == dsp::BandMode::Precision || p.mode == dsp::BandMode::Perceptual)
    {
        s << "max deviation from the sliders at the band centres " << juce::String (maxDeviation, 2) << " dB";
        if (design.bands.clamped)
        {
            s << " (a band reached its gain limit)";
            statusColour = c::target;
        }
    }
    else
        s << "neighbouring bands add up: up to " << juce::String (maxDeviation, 1) << " dB away from the sliders at the centres";
    s << "   |   curve peak " << juce::String (peakDb, 1) << " dB at " << hz (peakHz) << ", lowest " << juce::String (troughDb, 1) << " dB";
    if (linearWorstDb > 0.5f)
    {
        // The FIR of this quality cannot follow the curve at some band centre (too fine for its length).
        s << "   |   LINEAR " << params::qualityChoices()[static_cast<int> (p.linearQuality)].toUpperCase() << ": up to "
          << juce::String (linearWorstDb, 1) << " dB from the curve at a band centre (a longer quality resolves it)";
        statusColour = c::meterMid;
    }
    if (p.hasRoutedFaders())
    {
        // Per-fader placement: the display shows every fader together; say where they act.
        std::array<int, dsp::kNumStereoModes> count {};
        for (int b = 0; b < dsp::bandLayout (p.layout).numBands; ++b)
            if (std::abs (p.activeGains()[(size_t) b]) > 0.05)
                ++count[(size_t) static_cast<int> (p.routeOf (b))];
        const char* names[dsp::kNumStereoModes] = { "L+R", "Mid", "Side", "Left", "Right" };
        s << "   |   placement:";
        for (int r = 0; r < dsp::kNumStereoModes; ++r)
            if (count[(size_t) r] > 0)
                s << " " << names[r] << " " << count[(size_t) r];
    }
    statusText = s;
    display.setDescription (s); // the curve summary for screen readers
    statusLabel.setText (s, juce::dontSendNotification);
    repaint (statusArea);
}

void ZygoteEqEditor::updateOverlays (const dsp::EqParameters& p)
{
    const double fs = processor.getCurrentSampleRate();
    const auto& freqs = display.displayFrequencies();
    auto& m = processor.getMeters();
    ui::ResponseDisplay::Overlays o;
    o.adaptiveTotalDb.assign (freqs.size(), 0.0f);
    bool anyActive = false;
    std::array<float, dsp::kNumAdaptiveBands> gains {}, levels {};
    std::array<bool, dsp::kNumAdaptiveBands> enabled {}, relative {};
    for (int k = 0; k < dsp::kNumAdaptiveBands; ++k)
    {
        const auto& s = p.adaptive[(size_t) k];
        const float g = m.adaptiveGainDb[(size_t) k].load();
        gains[(size_t) k] = g;
        levels[(size_t) k] = m.adaptiveLevelDb[(size_t) k].load();
        enabled[(size_t) k] = s.enabled;
        relative[(size_t) k] = s.relative;
        ui::ResponseDisplay::Overlays::Adaptive a;
        a.frequencyHz = (float) s.frequency;
        a.gainDb = g;
        a.enabled = s.enabled;
        if (std::abs (g) > 0.01f)
        {
            // Current response of the band: |1 + (K - 1) BP(e^jw)|, BP the band's 0 dB band-pass.
            const auto bp = dsp::AdaptiveBand::audioBandPass (std::min (s.frequency, 0.45 * fs), s.q, fs);
            const double k1 = std::pow (10.0, g / 20.0) - 1.0;
            a.db.resize (freqs.size());
            for (size_t i = 0; i < freqs.size(); ++i)
            {
                const auto h = 1.0 + k1 * bp.response (dsp::kTwoPi * freqs[i] / fs);
                a.db[i] = (float) (20.0 * std::log10 (std::max (std::abs (h), 1.0e-6)));
                o.adaptiveTotalDb[i] += a.db[i];
            }
            anyActive = true;
        }
        o.adaptive.push_back (std::move (a));
    }
    // Dynamic faders: what they do now, |1 + sum (K_k - 1) BP_k| (parallel band-passes at the fader centres).
    if (m.dynamicsActive.load())
    {
        const auto& bl = dsp::bandLayout (p.layout);
        const double q = dsp::DynamicFaders::bandQ (p.layout);
        std::vector<std::complex<double>> sum (freqs.size(), std::complex<double> (1.0, 0.0));
        bool moving = false;
        for (int k = 0; k < bl.numBands; ++k)
        {
            const float g = m.dynamicGainDb[(size_t) k].load();
            if (std::abs (g) <= 0.01f)
                continue;
            const auto bp = dsp::AdaptiveBand::audioBandPass (std::min (bl.centreHz[(size_t) k], 0.45 * fs), q, fs);
            const double k1 = std::pow (10.0, g / 20.0) - 1.0;
            for (size_t i = 0; i < freqs.size(); ++i)
                sum[i] += k1 * bp.response (dsp::kTwoPi * freqs[i] / fs);
            moving = true;
        }
        if (moving)
        {
            for (size_t i = 0; i < freqs.size(); ++i)
                o.adaptiveTotalDb[i] += (float) (20.0 * std::log10 (std::max (std::abs (sum[i]), 1.0e-6)));
            anyActive = true;
        }
    }
    if (! anyActive)
        o.adaptiveTotalDb.clear();
    o.resonances = resonanceMarks;
    o.problemRegions = problemRegions;
    o.auditioning = processor.isAuditioning();
    o.auditionHz = (float) processor.getAuditionFrequency();
    const int listenBand = processor.getAdaptiveListenBand();
    if (listenBand >= 0)
        o.listenLabel = "LISTENING TO ADAPTIVE BAND " + juce::String (listenBand + 1)
                        + (processor.isAdaptiveListenDelta() ? ": WHAT IT CHANGES (DELTA)" : ": WHAT ITS DETECTOR HEARS");
    for (int k = 0; k < stability.numPeaks; ++k)
    {
        const auto& pk = stability.peaks[(size_t) k];
        o.stabilityPeaks.push_back ({ (float) pk.frequencyHz, (float) pk.levelDb, (float) pk.excessDb });
    }
    display.setOverlays (std::move (o));
    if (adaptivePanel.isVisible())
    {
        std::array<bool, dsp::kNumAdaptiveBands> sidechain {};
        for (int k = 0; k < dsp::kNumAdaptiveBands; ++k)
            sidechain[(size_t) k] = p.adaptive[(size_t) k].sidechain;
        adaptivePanel.setLive (gains, levels, enabled, relative, sidechain, m.sidechainPresent.load());
    }
    if (dynamicsPanel.isVisible())
    {
        std::array<float, dsp::kMaxBands> dyn {};
        for (int k = 0; k < dsp::kMaxBands; ++k)
            dyn[(size_t) k] = m.dynamicGainDb[(size_t) k].load();
        dynamicsPanel.setLive (dyn, m.dynamicsActive.load());
    }

    // Threshold learning: cancelled if the band's detection changes; when complete, the threshold goes to
    // the 90th percentile of the levels heard (cut) or the 10th (boost), as one undoable gesture.
    const auto learning = processor.getLearnStatus();
    if (learning.band >= 0)
    {
        const auto& s = p.adaptive[(size_t) learning.band];
        if (s.relative != learnRelative)
            processor.cancelLearning();
        else if (learning.progress >= 1.0f)
        {
            const double value = processor.learnedPercentileDb (s.boost ? 0.10 : 0.90);
            processor.cancelLearning();
            if (std::isfinite (value))
                if (auto* param = processor.getValueTreeState().getParameter (params::adaptiveId (learning.band, params::adaptive::thresh)))
                {
                    const auto range = param->getNormalisableRange();
                    param->beginChangeGesture();
                    param->setValueNotifyingHost (param->convertTo0to1 (juce::jlimit (range.start, range.end, (float) value)));
                    param->endChangeGesture();
                    adaptivePanel.showLearned (learning.band, value, s.relative);
                }
        }
    }
    const auto shown = processor.getLearnStatus();
    adaptivePanel.setLearning (shown.band, shown.progress);
}

void ZygoteEqEditor::refreshAnalysis()
{
    const bool resonancesOn = processor.isResonanceAnalysisOn(), problemsOn = processor.isProblemAnalysisOn();
    std::vector<ui::AnalysisPanel::Resonance> rows;
    resonanceMarks.clear();
    if (resonancesOn)
        for (const auto& c : processor.getResonanceCandidates (8))
        {
            if (c.confidence < 0.2)
                continue; // weak candidates are not shown at all
            ui::AnalysisPanel::Resonance r;
            r.frequency = c.frequency;
            r.q = c.q;
            r.confidence = c.confidence;
            r.cutDb = c.suggestedCutDb;
            r.prominenceDb = c.prominenceDb;
            r.sProm = c.sProminence;
            r.sPers = c.sPersistence;
            r.sStab = c.sStability;
            r.sHarm = c.sHarmonic;
            r.sCross = c.sCrossNote;
            r.qLowerBound = c.qIsLowerBound;
            r.fromPartials = c.fromPartials;
            rows.push_back (r);
            resonanceMarks.push_back ({ (float) c.frequency, (float) c.confidence });
        }
    std::vector<ui::AnalysisPanel::Problem> findings;
    problemRegions.clear();
    double seconds = 0.0;
    if (problemsOn)
        for (const auto& f : processor.getProblems (seconds))
        {
            ui::AnalysisPanel::Problem pr;
            pr.title = f.title;
            pr.explanation = f.explanation;
            pr.suggestion = f.suggestion;
            pr.lowHz = f.lowHz;
            pr.highHz = f.highHz;
            pr.centreHz = f.centreHz;
            pr.deviationDb = f.deviationDb;
            pr.confidence = f.confidence;
            pr.kind = static_cast<int> (f.kind);
            findings.push_back (pr);
            problemRegions.push_back ({ (float) f.lowHz, (float) f.highHz });
        }
    analysisPanel.setResonances (std::move (rows));
    analysisPanel.setProblems (std::move (findings), seconds);
}

void ZygoteEqEditor::refreshFromProcessor()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 1.0e-3;
    const float dt = lastTime > 0.0 ? (float) juce::jlimit (0.001, 0.2, now - lastTime) : 1.0f / 30.0f;
    lastTime = now;

    // Undo grouping: every completed gesture becomes one undo step.
    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        processor.getUndoManager().beginNewTransaction();
    undoButton.setEnabled (processor.getUndoManager().canUndo());
    redoButton.setEnabled (processor.getUndoManager().canRedo());

    if (std::abs (processor.getCurrentSampleRate() - analyzerRate) > 0.5)
        configureAnalyzers();
    if (++accessibilityTick >= 15)
    {
        accessibilityTick = 0; // twice a second: the meter readings for screen readers
        inputMeter.setDescription (inputMeter.readout());
        outputMeter.setDescription (outputMeter.readout());
    }
    for (auto [ring, analyzer] : { std::pair { &processor.getAnalyzerInput(), &analyzerPre },
                                   std::pair { &processor.getAnalyzerOutput(), &analyzerPost },
                                   std::pair { &processor.getAnalyzerSidechain(), &analyzerSc } })
    {
        int got;
        while ((got = ring->pop (fifoScratch.data(), (int) fifoScratch.size())) > 0)
            if (! analyzerFrozen)
                analyzer->push (fifoScratch.data(), got); // frozen: the rings are drained, the picture stays
    }
    if (maskingTarget != 0 && ++maskTick >= 8)
    {
        maskTick = 0;
        MaskingRegistry::Entry other;
        if (! MaskingRegistry::instance().find (maskingTarget, other))
            setMaskingTarget (0); // the other instance is gone
        else if (other.hasSpectrum)
        {
            std::vector<float> hz ((size_t) MaskingRegistry::kBands), db ((size_t) MaskingRegistry::kBands);
            for (int k = 0; k < MaskingRegistry::kBands; ++k)
            {
                hz[(size_t) k] = (float) MaskingRegistry::bandHz (k);
                db[(size_t) k] = other.db[(size_t) k];
            }
            display.setMasking (std::move (hz), std::move (db), other.name);
        }
    }

    auto& m = processor.getMeters();
    const int ch = m.numChannels.load();
    const float inL = MeterState::take (m.inputPeak[0]), inR = MeterState::take (m.inputPeak[1]);
    const float outL = MeterState::take (m.outputPeak[0]), outR = MeterState::take (m.outputPeak[1]);
    inputMeter.push (inL, inR, m.inputRmsDb.load(), ch, dt);
    outputMeter.push (outL, outR, m.outputRmsDb.load(), ch, dt);
    // Peak holds (10 s) for the headroom read-out.
    auto hold = [now] (double& holdDb, double& holdTime, float peak) {
        const double db = peak > 1.0e-6f ? 20.0 * std::log10 ((double) peak) : -120.0;
        if (db >= holdDb || now - holdTime > 10.0)
        {
            holdDb = db;
            holdTime = now;
        }
    };
    hold (inPeakHoldDb, inHoldTime, juce::jmax (inL, inR));
    hold (outPeakHoldDb, outHoldTime, juce::jmax (outL, outR));
    hold (inTpHoldDb, inTpTime, MeterState::take (m.inputTruePeak));
    hold (outTpHoldDb, outTpTime, MeterState::take (m.outputTruePeak));
    {
        // 10 s mean powers of the input and output (from the per-block RMS), for their crest factors.
        const double a = std::exp (-dt / 10.0);
        const double pin = std::pow (10.0, m.inputRmsDb.load() / 10.0), pout = std::pow (10.0, m.outputRmsDb.load() / 10.0);
        inMeanPower = pin + a * (inMeanPower - pin);
        outMeanPower = pout + a * (outMeanPower - pout);
    }
    if (++levelTick >= 30)
    {
        levelTick = 0;
        if (haveParams)
            updateLevelChange();
    }

    const auto p = reader.read();
    if (p.layout != shownLayout || ! haveParams)
    {
        shownLayout = p.layout;
        bands.setLayout (p.layout);
        dynamicsPanel.setLayout (p.layout);
    }
    const bool changed = ! haveParams || p.layout != lastParams.layout || p.mode != lastParams.mode || p.gains != lastParams.gains
                         || p.width != lastParams.width || p.scale != lastParams.scale || p.hpOn != lastParams.hpOn
                         || p.hpFreq != lastParams.hpFreq || p.hpSlope != lastParams.hpSlope || p.lpOn != lastParams.lpOn
                         || p.lpFreq != lastParams.lpFreq || p.lpSlope != lastParams.lpSlope || p.routes != lastParams.routes
                         || p.stereo != lastParams.stereo;
    if (! changed && haveParams && dsp::isFirPhase (p.phase))
    {
        // A new FIR arrived from the service thread: show what it does.
        dsp::LinearPhaseEngine::Realised r;
        processor.getLinearRealised (r);
        if (r.version != realisedVersion)
            recomputeCurves (lastParams);
    }
    if (changed)
    {
        bands.repaint(); // placement tags
        lastParams = p;
        haveParams = true;
        recomputeCurves (p);
    }
    if (++analysisTick >= 15 || analysisTick == 1)
    {
        analysisTick = analysisTick >= 15 ? 0 : analysisTick;
        refreshAnalysis();
    }
    if (page == 3 && analysisTick % 5 == 0)
        refreshMatch();
    morphStrip.setState (processor.isMorphing() || processor.isLiveBlend() ? processor.getMorphPosition() : (double) processor.getActiveSlot(),
                         processor.isLiveBlend(), processor.isMorphing());
    updateOverlays (p);

    width.setEnabled (p.mode == dsp::BandMode::Musical);
    drive.setEnabled (p.character != dsp::CharacterMode::Clean);
    hpFreq.setEnabled (p.hpOn);
    hpSlope.setEnabled (p.hpOn);
    lpFreq.setEnabled (p.lpOn);
    lpSlope.setEnabled (p.lpOn);
    qualityBox.setEnabled (dsp::isFirPhase (p.phase));
    gainCompWeightBox.setEnabled (p.gainComp != dsp::GainCompMode::Off && ! processor.isLevelMatched());
    gainCompSelector.setEnabled (! processor.isLevelMatched());
    for (int s = 0; s < 3; ++s)
        slotButtons[s].setToggleState (processor.getActiveSlot() == s, juce::dontSendNotification);
    matchButton.setToggleState (processor.isLevelMatched(), juce::dontSendNotification);
    presetBar.update();
    display.repaint();
    repaint (lufsArea);
    repaint (gcReadoutArea);
    repaint (statusArea);
}

void ZygoteEqEditor::paint (juce::Graphics& g)
{
    g.fillAll (c::background);
    juce::ColourGradient vignette (juce::Colour (0xff1b1e23), (float) getWidth() * 0.5f, 0.0f, c::background,
                                   (float) getWidth() * 0.5f, (float) getHeight(), false);
    g.setGradientFill (vignette);
    g.fillRect (getLocalBounds());

    auto h = headerArea.toFloat();
    g.setColour (c::textPrimary);
    g.setFont (ui::displayFont (h.getHeight() * 0.46f));
    const juce::String title ("ZYGOTE EQ");
    const float titleW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title);
    g.drawText (title, h.withWidth (titleW + 4.0f), juce::Justification::centredLeft);
    g.setColour (c::textSecondary);
    g.setFont (ui::font (12.0f, true));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("GRAPHIC EQUALIZER \xc2\xb7 ZPBA")),
                h.withTrimmedLeft (titleW + 16.0f).withWidth (260.0f), juce::Justification::centredLeft);

    // Side panel frame, loudness read-outs and status bar.
    ui::drawPanel (g, sideArea.toFloat(), 8.0f);
    const auto& m = processor.getMeters();
    g.setFont (ui::font (11.5f));
    auto l = lufsArea;
    auto rowIn = l.removeFromTop (l.getHeight() / 2), rowOut = l;
    auto drawRow = [&g] (juce::Rectangle<int> r, const juce::String& name, float mom, float st, float integ) {
        g.setColour (c::textMuted);
        g.drawText (name, r.removeFromLeft (34), juce::Justification::centredLeft);
        g.setColour (c::textSecondary);
        g.drawText ("M " + lufs (mom) + "   S " + lufs (st) + "   I " + lufs (integ) + " LUFS", r, juce::Justification::centredLeft);
    };
    drawRow (rowIn, "IN", m.inMomentary.load(), m.inShortTerm.load(), m.inIntegrated.load());
    drawRow (rowOut, "OUT", m.outMomentary.load(), m.outShortTerm.load(), m.outIntegrated.load());

    // Gain compensation read-out next to its selector.
    const auto p = reader.read();
    g.setColour (processor.isLevelMatched() || p.gainComp != dsp::GainCompMode::Off ? c::target : c::textMuted);
    g.setFont (ui::font (11.5f, true));
    g.drawText ((processor.isLevelMatched() ? juce::String ("MATCH ") : juce::String ("GC ")) + juce::String (m.gainCompDb.load(), 1) + " dB",
                gcReadoutArea, juce::Justification::centredLeft);

    auto st = statusArea.toFloat();
    g.setColour (c::panel);
    g.fillRoundedRectangle (st, 6.0f);
    g.setColour (statusColour);
    g.setFont (ui::font (12.0f));
    const int latency = processor.getLatencySamples();
    const double fs = processor.getCurrentSampleRate();
    juce::String right = (m.naturalPlaying.load() ? "Natural phase   " : m.linearPlaying.load() ? "Linear phase   " : "") + juce::String ("Latency ")
                         + juce::String (latency) + " samples";
    if (latency > 0)
        right << " (" << juce::String (1000.0 * latency / fs, 1) << " ms)";
    right << "   " << juce::String (fs / 1000.0, 1) << " kHz";
    if (auto* bus = processor.getBus (true, 0); bus != nullptr && bus->getNumberOfChannels() > 2)
        right << "   " << bus->getCurrentLayout().getDescription() << " (" << processor.getNumChannelGroups() << " groups)";
    if (processor.isAuditioning())
        right = "LISTENING " + juce::String (processor.getAuditionFrequency(), 0) + " Hz   " + right;
    if (const auto learn = processor.midiLearnTarget(); learn.isNotEmpty())
        if (auto* lp = processor.getValueTreeState().getParameter (learn))
            right = "MIDI LEARN: move a controller for " + lp->getName (40) + "   " + right;
    if (m.sidechainPresent.load())
        right = "SC   " + right;
    // Headroom: an estimate from the input peak and the curve's level change on the programme (or on
    // the reference spectrum), next to the measured output peak.
    juce::String head;
    juce::Colour headColour = c::textMuted;
    if (inPeakHoldDb > -100.0)
    {
        // True peaks (4x oversampled) instead of sample peaks, and the measured change of the crest factor
        // (peak over mean power) from input to output: boosting narrow bands raises the peaks more than the level.
        const double inPeak = juce::jmax (inPeakHoldDb, inTpHoldDb);
        double crestChange = 0.0;
        if (inMeanPower > 1.0e-9 && outMeanPower > 1.0e-9 && outTpHoldDb > -100.0)
            crestChange = juce::jmax (0.0, (outTpHoldDb - 10.0 * std::log10 (outMeanPower)) - (inPeak - 10.0 * std::log10 (inMeanPower)));
        const double headroom = dsp::estimatedHeadroomDb (inPeak, p.inputGainDb, levelChange, p.outputGainDb, m.gainCompDb.load()) - crestChange;
        head << juce::String (juce::CharPointer_UTF8 ("HEADROOM \xe2\x89\x88 ")) << juce::String (headroom, 1) << " dB"
             << (crestChange > 0.05 ? " (crest +" + juce::String (crestChange, 1) + ")" : (levelFromProgramme ? juce::String (" (programme)") : juce::String (" (reference)")))
             << "   OUT TP " << juce::String (juce::jmax (outPeakHoldDb, outTpHoldDb), 1) << " dBTP   ";
        headColour = (headroom < 0.0 || outTpHoldDb > -0.1) ? c::meterHigh : (headroom < 1.0 ? c::meterMid : c::textSecondary);
    }
    auto bar = statusArea.reduced (10, 2);
    const int rightW = juce::jmin (430, bar.getWidth() / 3);
    auto rightArea = bar.removeFromRight (rightW);
    const int headW = head.isEmpty() ? 0 : juce::jmin (330, bar.getWidth() / 2);
    auto headArea = bar.removeFromRight (headW);
    g.drawFittedText (statusText, bar, juce::Justification::centredLeft, 1);
    g.setColour (headColour);
    g.drawFittedText (head, headArea, juce::Justification::centredRight, 1);
    g.setColour (processor.isAuditioning() ? c::accent : c::textMuted);
    g.drawFittedText (right, rightArea, juce::Justification::centredRight, 1);
}

void ZygoteEqEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    headerArea = r.removeFromTop (44);
    {
        auto h = headerArea;
        bypass.setBounds (h.removeFromRight (110).reduced (0, 10));
        h.removeFromRight (10);
        redoButton.setBounds (h.removeFromRight (62).reduced (0, 8));
        h.removeFromRight (6);
        undoButton.setBounds (h.removeFromRight (62).reduced (0, 8));
        h.removeFromRight (16);
        presetBar.setBounds (h.removeFromRight (juce::jmin (520, h.getWidth() - 330)).reduced (0, 6));
    }
    r.removeFromTop (6);
    auto modeRow = r.removeFromTop (34);
    {
        modeSelector.setBounds (modeRow.removeFromLeft (410));
        modeRow.removeFromLeft (12);
        layoutSelector.setBounds (modeRow.removeFromLeft (150));
        modeRow.removeFromLeft (12);
        stereoBox.setBounds (modeRow.removeFromLeft (176));
        modeRow.removeFromLeft (8);
        analyzerButton.setBounds (modeRow.removeFromRight (90));
        modeRow.removeFromRight (6);
        rangeButton.setBounds (modeRow.removeFromRight (80));
        modeRow.removeFromRight (6);
        const int toggleW = juce::jlimit (40, 62, modeRow.getWidth() / 4 - 4);
        for (auto* b : { &diffButton, &bandsButton, &postButton, &preButton })
        {
            b->setBounds (modeRow.removeFromRight (toggleW));
            modeRow.removeFromRight (4);
        }
    }
    r.removeFromTop (6);
    processArea = r.removeFromTop (30);
    {
        auto row = processArea;
        phaseSelector.setBounds (row.removeFromLeft (220));
        row.removeFromLeft (8);
        qualityBox.setBounds (row.removeFromLeft (180));
        row.removeFromLeft (14);
        gainCompSelector.setBounds (row.removeFromLeft (250));
        row.removeFromLeft (8);
        gainCompWeightBox.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (8);
        gcReadoutArea = row.removeFromLeft (110);
        matchButton.setBounds (row.removeFromRight (70));
        row.removeFromRight (6);
        copyButton.setBounds (row.removeFromRight (64));
        row.removeFromRight (6);
        for (int s = 2; s >= 0; --s)
        {
            slotButtons[s].setBounds (row.removeFromRight (34));
            row.removeFromRight (3);
        }
        // The morph track sits in the gap under the slot buttons, its ticks under their centres.
        morphStrip.setBounds (slotButtons[0].getX(), processArea.getBottom() + 1, slotButtons[2].getRight() - slotButtons[0].getX(), 7);
    }
    r.removeFromTop (8);
    statusArea = r.removeFromBottom (26);
    statusLabel.setBounds (statusArea);
    r.removeFromBottom (8);

    sideArea = r.removeFromRight (260);
    r.removeFromRight (10);
    {
        auto s = sideArea.reduced (10, 10);
        auto meters = s.removeFromTop (juce::jmax (170, s.getHeight() * 32 / 100));
        inputMeter.setBounds (meters.removeFromLeft (meters.getWidth() / 2).reduced (6, 0));
        outputMeter.setBounds (meters.reduced (6, 0));
        s.removeFromTop (4);
        auto loud = s.removeFromTop (36);
        loudnessReset.setBounds (loud.removeFromRight (52).reduced (0, 6));
        lufsArea = loud.withTrimmedLeft (2);
        s.removeFromTop (4);
        const int knobH = juce::jlimit (64, 92, s.getHeight() / 5);
        auto row1 = s.removeFromTop (knobH);
        inputGain.setBounds (row1.removeFromLeft (row1.getWidth() / 2));
        outputGain.setBounds (row1);
        auto row2 = s.removeFromTop (knobH);
        scale.setBounds (row2.removeFromLeft (row2.getWidth() / 2));
        width.setBounds (row2);
        auto row3 = s.removeFromTop (knobH);
        auto charArea = row3.removeFromLeft (row3.getWidth() / 2).reduced (4, 0);
        characterBox.setBounds (charArea.withSizeKeepingCentre (charArea.getWidth(), 44));
        drive.setBounds (row3);
        s.removeFromTop (6);
        auto passRows = s;
        auto hpCol = passRows.removeFromLeft (passRows.getWidth() / 2).reduced (2, 0);
        auto lpCol = passRows.reduced (2, 0);
        hpOn.setBounds (hpCol.removeFromTop (22));
        lpOn.setBounds (lpCol.removeFromTop (22));
        hpSlope.setBounds (hpCol.removeFromBottom (40));
        lpSlope.setBounds (lpCol.removeFromBottom (40));
        hpFreq.setBounds (hpCol);
        lpFreq.setBounds (lpCol);
    }

    const int bottomH = juce::jlimit (190, 300, r.getHeight() * 40 / 100);
    auto bottom = r.removeFromBottom (bottomH);
    auto tabs = bottom.removeFromTop (26);
    for (int i : { 0, 4, 1, 2, 3 }) // DYNAMIC next to GRAPHIC
    {
        pageButtons[i].setBounds (tabs.removeFromLeft (96));
        tabs.removeFromLeft (4);
    }
    drawButton.setBounds (tabs.removeFromRight (64));
    bottom.removeFromTop (4);
    bands.setBounds (bottom);
    adaptivePanel.setBounds (bottom);
    dynamicsPanel.setBounds (bottom);
    analysisPanel.setBounds (bottom);
    matchPanel.setBounds (bottom);
    r.removeFromBottom (8);
    display.setBounds (r);
}

//==================================================================================================
void ZygoteEqEditor::takeSnapshot()
{
    if (analyzerPost.numBins() == 0)
        return;
    std::vector<float> hz (256), db (256);
    const double top = juce::jmin (20000.0, 0.49 * (analyzerRate > 0.0 ? analyzerRate : 48000.0));
    for (int i = 0; i < 256; ++i)
    {
        const double f = 20.0 * std::pow (top / 20.0, i / 255.0);
        hz[(size_t) i] = (float) f;
        db[(size_t) i] = (float) analyzerPost.smoothedDb (f, juce::jmax (1.0 / 24.0, (double) display.getOptions().smoothingOctaves), false);
    }
    display.setSnapshot (std::move (hz), std::move (db), juce::Time::getCurrentTime().toString (false, true, true, true));
}

void ZygoteEqEditor::setMaskingTarget (std::uint64_t id)
{
    if ((maskingTarget != 0) != (id != 0))
    {
        if (id != 0)
            MaskingRegistry::instance().addViewer(); // every instance starts publishing its spectrum
        else
            MaskingRegistry::instance().removeViewer();
    }
    maskingTarget = id;
    maskTick = 8;
    if (id == 0)
        display.setMasking ({}, {}, {});
}

void ZygoteEqEditor::showSpectrumMenu (float hz)
{
    // The spectral peak near the click (+-1/6 octave) and how far it stands above its octave.
    const auto& a = analyzerPost.numBins() > 0 ? analyzerPost : analyzerPre;
    if (a.numBins() == 0)
        return;
    double peakF = hz, peakDb = -1000.0;
    for (int i = -8; i <= 8; ++i)
    {
        const double f = hz * std::exp2 (i / 48.0);
        const double v = a.smoothedDb (f, 1.0 / 24.0, false);
        if (v > peakDb)
        {
            peakDb = v;
            peakF = f;
        }
    }
    const double prominence = peakDb - a.smoothedDb (peakF, 1.0, false);
    const auto p = params::ParameterReader (processor.getValueTreeState()).read();
    const auto& bl = dsp::bandLayout (p.layout);
    int band = 0;
    for (int b = 1; b < bl.numBands; ++b)
        if (std::abs (std::log2 (bl.centreHz[(size_t) b] / peakF)) < std::abs (std::log2 (bl.centreHz[(size_t) band] / peakF)))
            band = b;
    const float cut = (float) juce::jlimit (1.0, 12.0, std::round (prominence * 2.0) / 2.0);
    int freeAdaptive = -1;
    for (int k = 0; k < dsp::kNumAdaptiveBands && freeAdaptive < 0; ++k)
        if (! p.adaptive[(size_t) k].enabled)
            freeAdaptive = k;
    auto hzText = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
    const juce::String label = juce::String (bl.label[(size_t) band]);
    juce::PopupMenu m;
    m.addSectionHeader ("Peak at " + hzText (peakF) + " (" + juce::String (prominence, 1) + " dB above its octave)");
    m.addItem (1, "Cut it with the " + label + " fader (-" + juce::String (cut, 1) + " dB)");
    m.addItem (2, freeAdaptive >= 0 ? "Adaptive band at " + hzText (peakF) + ": cut it only while it stands out"
                                    : juce::String ("Adaptive band (all four are in use)"),
               freeAdaptive >= 0);
    m.addItem (3, "Dynamic fader " + label + ": cut up to 6 dB while the band surges");
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, band, cut, freeAdaptive, peakF, prominence, layout = p.layout] (int r) {
        auto& s = processor.getValueTreeState();
        auto set = [&s] (const juce::String& id, float value) {
            if (auto* param = s.getParameter (id))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 (value));
                param->endChangeGesture();
            }
        };
        processor.getUndoManager().beginNewTransaction();
        if (r == 1)
        {
            const float now = s.getRawParameterValue (params::bandId (layout, band))->load();
            set (params::bandId (layout, band), juce::jlimit ((float) -dsp::kMaxSliderDb, (float) dsp::kMaxSliderDb, now - cut));
        }
        else if (r == 2 && freeAdaptive >= 0)
        {
            namespace a = params::adaptive;
            set (params::adaptiveId (freeAdaptive, a::freq), (float) peakF);
            set (params::adaptiveId (freeAdaptive, a::q), 6.0f);
            set (params::adaptiveId (freeAdaptive, a::detect), 0.0f); // relative
            set (params::adaptiveId (freeAdaptive, a::focus), 1.0f);  // focused
            set (params::adaptiveId (freeAdaptive, a::dir), 0.0f);    // cut
            set (params::adaptiveId (freeAdaptive, a::thresh), 3.0f);
            set (params::adaptiveId (freeAdaptive, a::range), (float) juce::jlimit (3.0, 12.0, prominence + 3.0));
            set (params::adaptiveId (freeAdaptive, a::on), 1.0f);
            showPage (1);
        }
        else if (r == 3)
        {
            set (params::id::dynOn, 1.0f);
            set (params::dynamicRangeId (layout, band), -6.0f);
            showPage (4);
        }
    });
}

void ZygoteEqEditor::showHistory (bool isUndo)
{
    // The named history; choosing a step undoes (or redoes) every step up to it.
    auto& um = processor.getUndoManager();
    const auto steps = isUndo ? um.getUndoDescriptions() : um.getRedoDescriptions();
    juce::PopupMenu m;
    m.addSectionHeader (isUndo ? "Undo up to" : "Redo up to");
    for (int i = 0; i < steps.size() && i < 40; ++i)
        m.addItem (i + 1, juce::String (i + 1) + ".  " + (steps[i].isNotEmpty() ? steps[i] : juce::String ("Change")));
    if (steps.isEmpty())
        m.addItem (-1, "(nothing)", false);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (isUndo ? &undoButton : &redoButton), [this, isUndo] (int r) {
        auto& u = processor.getUndoManager();
        for (int i = 0; i < r; ++i)
            if (! (isUndo ? u.undo() : u.redo()))
                break;
    });
}

void ZygoteEqEditor::setPalette (ui::Palette palette)
{
    ui::applyPalette (palette);
    lookAndFeel.applyColours();
    // Knobs keep their colour role: re-read it everywhere.
    std::function<void (juce::Component&)> refresh = [&refresh] (juce::Component& c) {
        if (auto* k = dynamic_cast<ui::Knob*> (&c))
            k->refreshColours();
        for (auto* child : c.getChildren())
            refresh (*child);
    };
    refresh (*this);
    sendLookAndFeelChange();
    if (haveParams)
        recomputeCurves (lastParams);
    repaint();
    saveUiSetting ("palette", palette == ui::Palette::ColourBlindSafe ? "colourblind" : "standard");
}

juce::var ZygoteEqEditor::loadUiSettings()
{
    return juce::JSON::parse (presets::PresetManager::getRootDirectory().getChildFile ("ui-settings.json").loadFileAsString());
}

void ZygoteEqEditor::saveUiSetting (const juce::Identifier& key, const juce::var& value)
{
    // Merge: the other preferences in the file stay.
    auto settings = loadUiSettings();
    auto* object = settings.getDynamicObject();
    juce::DynamicObject::Ptr fresh;
    if (object == nullptr)
    {
        fresh = new juce::DynamicObject();
        object = fresh.get();
        settings = juce::var (object);
    }
    object->setProperty (key, value);
    const auto dir = presets::PresetManager::getRootDirectory();
    dir.createDirectory();
    dir.getChildFile ("ui-settings.json").replaceWithText (juce::JSON::toString (settings));
}

void ZygoteEqEditor::setScaleFactor (float newScale)
{
    hostScale = newScale > 0.0f ? newScale : 1.0f;
    AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
}

void ZygoteEqEditor::setUserZoom (float zoom)
{
    userZoom = juce::jlimit (0.75f, 2.0f, zoom);
    AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
    saveUiSetting ("zoom", userZoom);
}

void ZygoteEqEditor::showParameterMenu (const juce::String& parameterId, juce::Component& target)
{
    auto* p = processor.getValueTreeState().getParameter (parameterId);
    if (p == nullptr)
        return;
    const int key = processor.midiKeyFor (parameterId);
    const bool learning = processor.midiLearnTarget() == parameterId;
    juce::PopupMenu m;
    m.addSectionHeader (p->getName (64));
    m.addItem (1, learning ? "Cancel MIDI learn" : "MIDI learn: move a controller");
    if (key >= 0)
        m.addItem (2, "Forget MIDI CC " + juce::String (key % 128) + " (channel " + juce::String (key / 128 + 1) + ")");
    m.addSeparator();
    m.addItem (3, "Reset to default (" + p->getText (p->getDefaultValue(), 32) + ")");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), [this, parameterId, learning] (int r) {
        if (r == 1)
        {
            if (learning)
                processor.cancelMidiLearn();
            else
                processor.startMidiLearn (parameterId);
        }
        else if (r == 2)
            processor.forgetMidi (parameterId);
        else if (r == 3)
            if (auto* param = processor.getValueTreeState().getParameter (parameterId))
            {
                processor.getUndoManager().beginNewTransaction();
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->getDefaultValue());
                param->endChangeGesture();
            }
    });
}

void ZygoteEqEditor::openPresetBrowser()
{
    if (presetBrowser == nullptr)
    {
        presetBrowser = std::make_unique<ui::PresetBrowser> (processor.getPresetManager(), processor.getValueTreeState());
        presetBrowser->onClose = [this] {
            presetBrowser->setVisible (false);
            presetBar.update();
        };
        addChildComponent (*presetBrowser);
    }
    // Over the display and the pages, under the header.
    presetBrowser->setBounds (display.getBounds().getUnion (bands.getBounds()).getUnion (pageButtons[0].getBounds()));
    presetBrowser->setVisible (true);
    presetBrowser->toFront (true);
    presetBrowser->open();
}

} // namespace zygote::eq
