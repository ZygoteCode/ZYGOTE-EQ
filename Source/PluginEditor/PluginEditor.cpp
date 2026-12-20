#include "PluginEditor/PluginEditor.h"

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
      phaseSelector (p.getValueTreeState(), params::id::phase, { "MIN PHASE", "LINEAR" }, "Phase mode",
                     { "Minimum phase: IIR filters, zero latency (the analog-like phase of the curve).",
                       "Linear phase: an FIR with exactly the same magnitude and no phase shift; adds latency (shown in the status "
                       "bar) and pre-ringing on strong low-frequency moves." }),
      gainCompSelector (p.getValueTreeState(), params::id::gainComp, { "OFF", "CURVE", "PROGRAM" }, "Gain compensation",
                        { "No gain compensation.",
                          "Compensate the level change the curve would cause on a reference spectrum (-4.5 dB/octave).",
                          "Compensate the level change the curve causes on the long-term spectrum of the input (measured over 5 s)." }),
      qualityBox (p.getValueTreeState(), params::id::linQuality, "Quality",
                  "Length of the linear-phase FIR: Standard 4096, High 8192, Max 16384 taps at 48 kHz. Longer = more accurate at "
                  "low frequencies, more latency."),
      gainCompWeightBox (p.getValueTreeState(), params::id::gainCompWeight, "Weighting",
                         "RMS: plain power. Loudness: K-weighted power (BS.1770), closer to perceived loudness."),
      bands (p.getValueTreeState()),
      adaptivePanel (p.getValueTreeState()),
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
    copyButton.setTooltip ("Copy one curve slot to another.");
    copyButton.onClick = [this] { showCopyMenu(); };
    styleToggleButton (matchButton, "Level match: every curve is heard at the loudness of the input (programme gain compensation, "
                                    "K-weighted), so A/B/C comparisons are not decided by volume.", false);
    matchButton.onClick = [this] { processor.setLevelMatched (matchButton.getToggleState()); };

    // Pages of the bottom area.
    const char* pageTips[3] = { "Graphic faders.", "Adaptive bands: act only while their condition holds.",
                                "Resonance detector and spectral problem finder." };
    for (int i = 0; i < 3; ++i)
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
    display.onBandGestureEnd = [this] (int b) {
        if (auto* prm = processor.getValueTreeState().getParameter (params::bandId (shownLayout, b)))
            prm->endChangeGesture();
    };
    display.onAudition = [this] (bool on, float hz) {
        processor.setAudition (on, hz, 4.0);
        analysisPanel.setListening (-1, -1);
    };
    bands.onSelectionChanged = [this] {
        if (haveParams)
            recomputeCurves (lastParams);
    };

    analysisPanel.onAnalysisToggled = [this] (bool r, bool pr) { processor.setAnalysisEnabled (r, pr); };
    analysisPanel.onReset = [this] { processor.resetAnalysis(); };
    analysisPanel.onListen = [this] (bool on, double f, double q) { processor.setAudition (on, f, q); };
    analysisPanel.onUseResonance = [this] (const ui::AnalysisPanel::Resonance& r) { useResonance (r); };
    analysisPanel.onApplyProblem = [this] (const ui::AnalysisPanel::Problem& pr) { applyProblem (pr); };
    analysisPanel.setAnalysisState (processor.isResonanceAnalysisOn(), processor.isProblemAnalysisOn());

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &presetBar, &undoButton, &redoButton, &bypass, &modeSelector, &layoutSelector, &stereoBox, &preButton, &postButton,
             &bandsButton, &diffButton, &rangeButton, &analyzerButton, &phaseSelector, &qualityBox, &gainCompSelector,
             &gainCompWeightBox, &slotButtons[0], &slotButtons[1], &slotButtons[2], &copyButton, &matchButton, &pageButtons[0],
             &pageButtons[1], &pageButtons[2], &display, &bands, &adaptivePanel, &analysisPanel, &inputMeter, &outputMeter,
             &loudnessReset, &inputGain, &outputGain, &scale, &width, &hpFreq, &lpFreq, &hpOn, &lpOn, &hpSlope, &lpSlope })
        addAndMakeVisible (comp);

    // After the children exist, so that every child (e.g. slider text boxes) is rebuilt with it.
    setLookAndFeel (&lookAndFeel);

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
    refreshFromProcessor();
    startTimerHz (30);
}

ZygoteEqEditor::~ZygoteEqEditor()
{
    stopTimer();
    processor.setAudition (false, 1000.0, 4.0);
    setLookAndFeel (nullptr);
}

void ZygoteEqEditor::showPage (int newPage)
{
    page = juce::jlimit (0, 2, newPage);
    for (int i = 0; i < 3; ++i)
        pageButtons[i].setToggleState (i == page, juce::dontSendNotification);
    bands.setVisible (page == 0);
    adaptivePanel.setVisible (page == 1);
    analysisPanel.setVisible (page == 2);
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

void ZygoteEqEditor::showCopyMenu()
{
    juce::PopupMenu m;
    const char* names[3] = { "A", "B", "C" };
    for (int from = 0; from < 3; ++from)
        for (int to = 0; to < 3; ++to)
            if (from != to)
                m.addItem (1 + from * 3 + to, juce::String ("Copy ") + names[from] + " to " + names[to]);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&copyButton), [this] (int r) {
        if (r > 0)
            processor.copySlot ((r - 1) / 3, (r - 1) % 3);
    });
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
    if (! anyActive)
        o.adaptiveTotalDb.clear();
    o.resonances = resonanceMarks;
    o.problemRegions = problemRegions;
    o.auditioning = processor.isAuditioning();
    o.auditionHz = (float) processor.getAuditionFrequency();
    display.setOverlays (std::move (o));
    if (adaptivePanel.isVisible())
        adaptivePanel.setLive (gains, levels, enabled, relative);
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
    for (auto [ring, analyzer] : { std::pair { &processor.getAnalyzerInput(), &analyzerPre },
                                   std::pair { &processor.getAnalyzerOutput(), &analyzerPost } })
    {
        int got;
        while ((got = ring->pop (fifoScratch.data(), (int) fifoScratch.size())) > 0)
            analyzer->push (fifoScratch.data(), got);
    }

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
    if (++analysisTick >= 15 || analysisTick == 1)
    {
        analysisTick = analysisTick >= 15 ? 0 : analysisTick;
        refreshAnalysis();
    }
    updateOverlays (p);

    width.setEnabled (p.mode == dsp::BandMode::Musical);
    hpFreq.setEnabled (p.hpOn);
    hpSlope.setEnabled (p.hpOn);
    lpFreq.setEnabled (p.lpOn);
    lpSlope.setEnabled (p.lpOn);
    qualityBox.setEnabled (p.phase == dsp::PhaseMode::Linear);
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
    juce::String right = (m.linearPlaying.load() ? "Linear phase   " : "") + juce::String ("Latency ") + juce::String (latency) + " samples";
    if (latency > 0)
        right << " (" << juce::String (1000.0 * latency / fs, 1) << " ms)";
    right << "   " << juce::String (fs / 1000.0, 1) << " kHz";
    if (processor.isAuditioning())
        right = "LISTENING " + juce::String (processor.getAuditionFrequency(), 0) + " Hz   " + right;
    const int rightW = juce::jmin (440, statusArea.getWidth() / 2);
    g.drawFittedText (statusText, statusArea.reduced (10, 2).withTrimmedRight (rightW), juce::Justification::centredLeft, 1);
    g.setColour (processor.isAuditioning() ? c::accent : c::textMuted);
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
    }
    r.removeFromTop (8);
    statusArea = r.removeFromBottom (26);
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
        const int knobH = juce::jlimit (74, 100, s.getHeight() / 4);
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

    const int bottomH = juce::jlimit (190, 300, r.getHeight() * 40 / 100);
    auto bottom = r.removeFromBottom (bottomH);
    auto tabs = bottom.removeFromTop (26);
    for (auto& b : pageButtons)
    {
        b.setBounds (tabs.removeFromLeft (96));
        tabs.removeFromLeft (4);
    }
    bottom.removeFromTop (4);
    bands.setBounds (bottom);
    adaptivePanel.setBounds (bottom);
    analysisPanel.setBounds (bottom);
    r.removeFromBottom (8);
    display.setBounds (r);
}

} // namespace zygote::eq
