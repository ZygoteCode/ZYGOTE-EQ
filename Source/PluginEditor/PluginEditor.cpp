#include "PluginEditor/PluginEditor.h"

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
} // namespace

ZygoteEqEditor::ZygoteEqEditor (ZygoteEqProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      reader (p.getValueTreeState()),
      presetBar (p.getPresetManager(), p.getValueTreeState()),
      bypass (p.getValueTreeState(), params::id::bypass, "BYPASS", "Click-free bypass (20 ms cross-fade)."),
      modeSelector (p.getValueTreeState(), params::id::mode, { "CLASSIC", "PRECISION", "MUSICAL" }, "Band mode",
                    { "Classic: constant-Q bands at the slider gains. Neighbouring bands add up, as on a traditional graphic EQ.",
                      "Precision (ZPBA): the sliders are target gains; the band filters are solved so the summed response hits "
                      "every slider at its band centre.",
                      "Musical: proportional-Q bands, wide for small moves and narrower for large ones (Width scales them)." }),
      layoutSelector (p.getValueTreeState(), params::id::layout, { "10", "15", "31" }, "Band layout",
                      { "10 bands, one octave apart (31.5 Hz - 16 kHz).", "15 bands, two-thirds of an octave apart (25 Hz - 16 kHz).",
                        "31 bands, one-third of an octave apart (20 Hz - 20 kHz)." }),
      stereoBox (p.getValueTreeState(), params::id::stereo, "Stereo",
                 "Process both channels, only the mid or side signal, or only the left or right channel."),
      bands (p.getValueTreeState()),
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
      lpSlope (p.getValueTreeState(), params::id::lpSlope, "LP Slope", "Low-pass slope, 6 to 48 dB per octave.")
{
    layoutSelector.onSelect = [this] (int previous, int next) {
        // Carry the current curve over to the new layout's own sliders (undoable).
        params::convertCurve (processor.getValueTreeState(), static_cast<dsp::LayoutId> (previous), static_cast<dsp::LayoutId> (next));
    };

    undoButton.setTooltip ("Undo the last change (Ctrl+Z).");
    redoButton.setTooltip ("Redo (Ctrl+Y).");
    undoButton.onClick = [this] { processor.getUndoManager().undo(); };
    redoButton.onClick = [this] { processor.getUndoManager().redo(); };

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

    display.onBandGestureBegin = [this] (int b) {
        if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, b)))
            prm->beginChangeGesture();
    };
    display.onBandValue = [this] (int b, float v) { setBandValue (b, v); };
    display.onBandGestureEnd = [this] (int b) {
        if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, b)))
            prm->endChangeGesture();
    };
    bands.onSelectionChanged = [this] {
        if (haveParams)
            recomputeCurves (lastParams);
    };

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &presetBar, &undoButton, &redoButton, &bypass, &modeSelector, &layoutSelector, &stereoBox, &preButton, &postButton,
             &bandsButton, &diffButton, &rangeButton, &analyzerButton, &display, &bands, &inputMeter, &outputMeter, &inputGain,
             &outputGain, &scale, &width, &hpFreq, &lpFreq, &hpOn, &lpOn, &hpSlope, &lpSlope })
        addAndMakeVisible (comp);

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);

    stereoBox.setHorizontal (true);
    rangeButton.setButtonText (juce::String (juce::CharPointer_UTF8 ("RANGE \xc2\xb1")) + "12");
    fifoScratch.resize (1 << 15);
    configureAnalyzers();
    display.setSpectra (&analyzerPre, &analyzerPost);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1000, 660, 2400, 1500);
    setSize (1240, 800);
    refreshFromProcessor();
    startTimerHz (30);
}

ZygoteEqEditor::~ZygoteEqEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ZygoteEqEditor::configureAnalyzers()
{
    analyzerRate = processor.getCurrentSampleRate();
    analyzerPre.configure (analyzerRate, fftOrder, overlap, averagingSeconds, peakFallDbPerSecond);
    analyzerPost.configure (analyzerRate, fftOrder, overlap, averagingSeconds, peakFallDbPerSecond);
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
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&analyzerButton), [this, averages, smooths, tilts] (int r) {
        auto o = display.getOptions();
        if (r >= 111 && r <= 115) { fftOrder = r - 100; configureAnalyzers(); }
        else if (r >= 200 && r < 206) { averagingSeconds = averages[r - 200]; configureAnalyzers(); }
        else if (r >= 300 && r < 305) { o.smoothingOctaves = smooths[r - 300]; display.setOptions (o); }
        else if (r >= 400 && r < 403) { o.tiltDbPerOctave = tilts[r - 400]; display.setOptions (o); }
        else if (r == 500) { o.peakHold = ! o.peakHold; display.setOptions (o); }
    });
}

void ZygoteEqEditor::setBandValue (int band, float db)
{
    if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, band)))
        prm->setValueNotifyingHost (prm->convertTo0to1 (db));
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
    double maxDeviation = 0.0;
    for (int b = 0; b < layout.numBands; ++b)
    {
        const double fc = layout.centreHz[(size_t) b];
        cv.centres.push_back ((float) fc);
        cv.sliderDb.push_back ((float) p.activeGains()[(size_t) b]);
        if (fc < 0.49 * fs)
            maxDeviation = std::max (maxDeviation, std::abs (design.bandsMagnitudeDb (fc, fs) - dsp::targetCurveDb (p, fc)));
    }
    cv.selected = bands.getSelection();
    cv.passFilters = p.hpOn || p.lpOn;
    display.setCurves (std::move (cv));

    // Stability report (docs/MATHEMATICAL_MODEL.md section 5): what the curve really does.
    juce::String s = juce::String (dsp::bandModeName (p.mode)).toUpperCase() + " - ";
    statusColour = c::textSecondary;
    if (p.mode == dsp::BandMode::Precision)
    {
        s << "max deviation from the sliders at the band centres " << juce::String (maxDeviation, 2) << " dB";
        if (design.bands.clamped || maxDeviation > 0.25)
        {
            s << " (target finer than the band resolution: shown curve is the best reachable)";
            statusColour = c::target;
        }
    }
    else
    {
        s << "neighbouring bands add up: the response departs from the sliders by up to " << juce::String (maxDeviation, 1)
          << " dB at the band centres";
    }
    s << "   |   peak " << juce::String (peakDb, 1) << " dB at "
      << (peakHz >= 1000.0f ? juce::String (peakHz / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (peakHz)) + " Hz")
      << ", lowest " << juce::String (troughDb, 1) << " dB";
    if (peakDb > 15.0f)
    {
        s << "   |   large boost: check headroom";
        statusColour = c::meterHigh;
    }
    statusText = s;
    repaint (statusArea);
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
    for (auto [ring, analyzer] : { std::pair { &processor.getAnalyzerInput(), &analyzerPre },
                                   std::pair { &processor.getAnalyzerOutput(), &analyzerPost } })
    {
        int got;
        while ((got = ring->pop (fifoScratch.data(), (int) fifoScratch.size())) > 0)
            analyzer->push (fifoScratch.data(), got);
    }
    display.repaint();

    auto& m = processor.getMeters();
    const int ch = m.numChannels.load();
    inputMeter.push (MeterState::take (m.inputPeak[0]), MeterState::take (m.inputPeak[1]), m.inputRmsDb.load(), ch, dt);
    outputMeter.push (MeterState::take (m.outputPeak[0]), MeterState::take (m.outputPeak[1]), m.outputRmsDb.load(), ch, dt);

    const auto p = reader.read();
    if (p.layout != shownLayout || ! haveParams)
    {
        shownLayout = p.layout;
        bands.setLayout (p.layout);
    }
    const bool changed = ! haveParams || p.layout != lastParams.layout || p.mode != lastParams.mode || p.gains != lastParams.gains
                         || p.width != lastParams.width || p.scale != lastParams.scale || p.hpOn != lastParams.hpOn
                         || p.hpFreq != lastParams.hpFreq || p.hpSlope != lastParams.hpSlope || p.lpOn != lastParams.lpOn
                         || p.lpFreq != lastParams.lpFreq || p.lpSlope != lastParams.lpSlope;
    if (changed)
    {
        lastParams = p;
        haveParams = true;
        recomputeCurves (p);
    }
    width.setEnabled (p.mode == dsp::BandMode::Musical);
    hpFreq.setEnabled (p.hpOn);
    hpSlope.setEnabled (p.hpOn);
    lpFreq.setEnabled (p.lpOn);
    lpSlope.setEnabled (p.lpOn);
    presetBar.update();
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

    // Side panel frame and status bar.
    ui::drawPanel (g, sideArea.toFloat(), 8.0f);
    g.setColour (c::textSecondary);
    g.setFont (ui::font (11.0f, true));
    auto st = statusArea.toFloat();
    g.setColour (c::panel);
    g.fillRoundedRectangle (st, 6.0f);
    g.setColour (statusColour);
    g.setFont (ui::font (12.0f));
    g.drawFittedText (statusText, statusArea.reduced (10, 2), juce::Justification::centredLeft, 1);
    g.setColour (c::textMuted);
    const juce::String right = "Latency 0 samples   " + juce::String (processor.getCurrentSampleRate() / 1000.0, 1) + " kHz";
    g.drawText (right, statusArea.reduced (10, 2), juce::Justification::centredRight);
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
        modeSelector.setBounds (modeRow.removeFromLeft (330));
        modeRow.removeFromLeft (14);
        layoutSelector.setBounds (modeRow.removeFromLeft (170));
        modeRow.removeFromLeft (14);
        stereoBox.setBounds (modeRow.removeFromLeft (190));
        analyzerButton.setBounds (modeRow.removeFromRight (96));
        modeRow.removeFromRight (6);
        rangeButton.setBounds (modeRow.removeFromRight (86));
        modeRow.removeFromRight (6);
        for (auto* b : { &diffButton, &bandsButton, &postButton, &preButton })
        {
            b->setBounds (modeRow.removeFromRight (62));
            modeRow.removeFromRight (4);
        }
    }
    r.removeFromTop (8);
    statusArea = r.removeFromBottom (26);
    r.removeFromBottom (8);

    sideArea = r.removeFromRight (250);
    r.removeFromRight (10);
    {
        auto s = sideArea.reduced (10, 10);
        auto meters = s.removeFromTop (juce::jmax (180, s.getHeight() * 38 / 100));
        inputMeter.setBounds (meters.removeFromLeft (meters.getWidth() / 2).reduced (6, 0));
        outputMeter.setBounds (meters.reduced (6, 0));
        s.removeFromTop (8);
        const int knobH = juce::jlimit (78, 104, s.getHeight() / 4);
        auto row1 = s.removeFromTop (knobH);
        inputGain.setBounds (row1.removeFromLeft (row1.getWidth() / 2));
        outputGain.setBounds (row1);
        auto row2 = s.removeFromTop (knobH);
        scale.setBounds (row2.removeFromLeft (row2.getWidth() / 2));
        width.setBounds (row2);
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

    const int sliderH = juce::jlimit (150, 260, r.getHeight() * 36 / 100);
    bands.setBounds (r.removeFromBottom (sliderH));
    r.removeFromBottom (8);
    display.setBounds (r);
}

} // namespace zygote::eq
