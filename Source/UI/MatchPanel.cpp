#include "UI/MatchPanel.h"

#include "DSP/EqParameters.h"

namespace zygote::eq::ui
{
namespace
{
    namespace c = colours;

    juce::String seconds (double s)
    {
        return juce::String (s, s < 10.0 ? 1 : 0) + " s";
    }
} // namespace

MatchPanel::MatchPanel()
{
    captureInput.setClickingTogglesState (true);
    captureSidechain.setClickingTogglesState (true);
    captureSource.setClickingTogglesState (true);
    captureInput.setTooltip ("Capture the reference from the plugin input: play the reference track through this channel.");
    captureSidechain.setTooltip ("Capture the reference from the sidechain input, for example while the programme plays on the main "
                                 "input (both can be captured at the same time).");
    loadFile.setTooltip ("Analyse an audio file (WAV, AIFF, FLAC, Ogg) as the reference.");
    clearRef.setTooltip ("Forget the reference spectrum.");
    captureSource.setTooltip ("Capture the programme to be matched from the plugin input (before the equalizer).");
    clearSrc.setTooltip ("Forget the programme spectrum.");
    apply.setTooltip ("Set the faders of the current layout to the match curve (one undo step). The curve is realised exactly at the "
                      "band centres by ZPBA, so Precision mode is selected unless Perceptual is.");

    auto capture = [this] {
        if (onCapture)
            onCapture (captureInput.getToggleState() || captureSidechain.getToggleState(), captureSidechain.getToggleState(),
                       captureSource.getToggleState());
    };
    captureInput.onClick = [this, capture] {
        if (captureInput.getToggleState())
            captureSidechain.setToggleState (false, juce::dontSendNotification);
        capture();
    };
    captureSidechain.onClick = [this, capture] {
        if (captureSidechain.getToggleState())
            captureInput.setToggleState (false, juce::dontSendNotification);
        capture();
    };
    captureSource.onClick = capture;
    loadFile.onClick = [this] { if (onLoadFile) onLoadFile(); };
    clearRef.onClick = [this] { if (onClearReference) onClearReference(); };
    clearSrc.onClick = [this] { if (onClearSource) onClearSource(); };
    apply.onClick = [this] { if (onApply) onApply(); };

    setupKnob (amount, amountLabel, "Amount", "How much of the match curve is applied (100 % = all of it).");
    amount.setRange (0.0, 100.0, 1.0);
    amount.setTextValueSuffix (" %");
    setupKnob (smoothing, smoothingLabel, "Smooth", "Smoothing of both spectra, in octaves (the faders are never finer than their spacing).");
    smoothing.setRange (1.0 / 12.0, 2.0, 0.0);
    smoothing.setSkewFactorFromMidPoint (0.5);
    smoothing.textFromValueFunction = [] (double v) { return juce::String (v, 2) + " oct"; };
    setupKnob (range, rangeLabel, "Range", "Largest boost or cut of the match curve.");
    range.setRange (1.0, 18.0, 0.5);
    range.setTextValueSuffix (" dB");
    setupKnob (low, lowLabel, "Low", "Lowest matched frequency (the curve fades to 0 dB below it).");
    low.setRange (16.0, 500.0, 1.0);
    low.setSkewFactorFromMidPoint (60.0);
    low.setTextValueSuffix (" Hz");
    setupKnob (high, highLabel, "High", "Highest matched frequency (the curve fades to 0 dB above it).");
    high.setRange (2000.0, 22000.0, 10.0);
    high.setSkewFactorFromMidPoint (10000.0);
    high.textFromValueFunction = [] (double v) { return juce::String (v / 1000.0, 1) + " kHz"; };

    for (juce::Component* comp : std::initializer_list<juce::Component*> { &captureInput, &captureSidechain, &loadFile, &clearRef,
                                                                          &captureSource, &clearSrc, &apply })
        addAndMakeVisible (comp);
    setSettings ({});
}

void MatchPanel::setupKnob (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& tip)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
    s.setTooltip (tip);
    s.onValueChange = [this] { settingsChanged(); };
    l.setText (name, juce::dontSendNotification);
    l.setJustificationType (juce::Justification::centred);
    l.setFont (font (11.5f, true));
    l.setColour (juce::Label::textColourId, c::textSecondary);
    addAndMakeVisible (s);
    addAndMakeVisible (l);
}

void MatchPanel::setSettings (const dsp::SpectrumMatcher::Settings& s)
{
    amount.setValue (s.amount * 100.0, juce::dontSendNotification);
    smoothing.setValue (s.smoothingOctaves, juce::dontSendNotification);
    range.setValue (s.rangeDb, juce::dontSendNotification);
    low.setValue (s.lowHz, juce::dontSendNotification);
    high.setValue (s.highHz, juce::dontSendNotification);
    recompute();
}

dsp::SpectrumMatcher::Settings MatchPanel::getSettings() const
{
    dsp::SpectrumMatcher::Settings s;
    s.amount = amount.getValue() / 100.0;
    s.smoothingOctaves = smoothing.getValue();
    s.rangeDb = range.getValue();
    s.lowHz = low.getValue();
    s.highHz = high.getValue();
    return s;
}

void MatchPanel::settingsChanged()
{
    recompute();
    if (onSettingsChanged)
        onSettingsChanged (getSettings());
}

void MatchPanel::setModel (const Model& m)
{
    const bool spectraChanged = m.referenceSeconds != model.referenceSeconds || m.sourceSeconds != model.sourceSeconds
                                || m.layout != model.layout || m.referenceName != model.referenceName;
    model = m;
    captureInput.setToggleState (m.capturingRef && ! m.refFromSidechain, juce::dontSendNotification);
    captureSidechain.setToggleState (m.capturingRef && m.refFromSidechain, juce::dontSendNotification);
    captureSource.setToggleState (m.capturingSrc, juce::dontSendNotification);
    loadFile.setEnabled (m.loadProgress < 0.0f || m.loadProgress == -2.0f);
    if (spectraChanged)
        recompute();
    repaint();
}

void MatchPanel::recompute()
{
    haveRef = model.referenceSeconds > 0.0;
    haveSrc = model.sourceSeconds > 0.0;
    const auto s = getSettings();
    auto toDb = [&] (const dsp::SpectrumMatcher::Spectrum& p, dsp::SpectrumMatcher::Spectrum& out) {
        const auto sm = dsp::SpectrumMatcher::smoothPower (p, s.smoothingOctaves);
        for (std::size_t b = 0; b < out.size(); ++b)
            out[b] = sm[b] > 1.0e-20 ? 10.0 * std::log10 (sm[b]) : -200.0;
    };
    toDb (model.reference, refDb);
    toDb (model.source, srcDb);
    // Draw the reference at the programme's level (mean over the matched range), as the curve sees it.
    if (haveRef && haveSrc)
    {
        double sum = 0.0;
        int count = 0;
        for (int b = 0; b < dsp::SpectrumMatcher::kBands; ++b)
        {
            const double f = dsp::SpectrumMatcher::bandCentreHz (b);
            if (f >= s.lowHz && f <= s.highHz && refDb[(std::size_t) b] > -199.0 && srcDb[(std::size_t) b] > -199.0)
            {
                sum += refDb[(std::size_t) b] - srcDb[(std::size_t) b];
                ++count;
            }
        }
        const double offset = count > 0 ? sum / count : 0.0;
        for (auto& v : refDb)
            if (v > -199.0)
                v -= offset;
        curve = dsp::SpectrumMatcher::matchCurve (model.reference, model.source, s);
        const auto& l = dsp::bandLayout (model.layout);
        sliders.assign ((std::size_t) l.numBands, 0.0);
        dsp::SpectrumMatcher::slidersFor (model.reference, model.source, s, model.layout, sliders.data());
    }
    else
    {
        curve.fill (0.0);
        sliders.clear();
    }
    apply.setEnabled (haveRef && haveSrc);
    repaint();
}

float MatchPanel::xFor (float hz, juce::Rectangle<float> r) const
{
    return r.getX() + r.getWidth() * std::log (hz / 20.0f) / std::log (1000.0f);
}

void MatchPanel::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), 6.0f);
    g.setFont (font (11.5f, true));
    auto status = [&] (juce::Rectangle<int> row, const juce::String& title, const juce::String& text, juce::Colour colour) {
        g.setColour (c::textPrimary);
        g.drawText (title, row.removeFromLeft (98), juce::Justification::centredLeft);
        g.setColour (colour);
        g.setFont (font (11.5f));
        g.drawFittedText (text, row, juce::Justification::centredLeft, 1);
        g.setFont (font (11.5f, true));
    };
    juce::String refText = "none";
    juce::Colour refColour = c::textMuted;
    if (model.loadProgress >= 0.0f)
    {
        refText = "loading " + juce::String (juce::roundToInt (model.loadProgress * 100.0f)) + " %";
        refColour = c::accent;
    }
    else if (model.loadProgress == -2.0f && ! haveRef)
    {
        refText = "the file could not be read, or held only silence";
        refColour = c::meterHigh;
    }
    else if (haveRef)
    {
        refText = seconds (model.referenceSeconds) + (model.referenceName.isNotEmpty() ? "  -  " + model.referenceName : juce::String());
        refColour = c::target;
    }
    if (model.capturingRef)
    {
        refText = (model.refFromSidechain ? "capturing the sidechain  " : "capturing the input  ") + seconds (model.referenceSeconds);
        refColour = c::accent;
        if (model.refFromSidechain && ! model.sidechainPresent)
        {
            refText << "  (no sidechain connected)";
            refColour = c::meterHigh;
        }
    }
    status (refRow, "REFERENCE", refText, refColour);
    status (srcRow, "PROGRAMME",
            model.capturingSrc ? "capturing the input  " + seconds (model.sourceSeconds)
                               : (haveSrc ? seconds (model.sourceSeconds) : juce::String ("none")),
            model.capturingSrc ? c::accent : (haveSrc ? c::spectrumPost : c::textMuted));

    // Plot: spectra (left scale, relative dB) and the match curve (right scale, +-range).
    auto r = plotArea.toFloat();
    g.setColour (c::background.withAlpha (0.55f));
    g.fillRoundedRectangle (r, 4.0f);
    r = r.reduced (6.0f, 6.0f);
    g.setColour (c::panelEdge);
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        g.drawVerticalLine (juce::roundToInt (xFor (f, r)), r.getY(), r.getBottom());
    g.setFont (font (10.5f));
    g.setColour (c::textMuted);
    for (auto [f, t] : { std::pair { 100.0f, "100" }, std::pair { 1000.0f, "1k" }, std::pair { 10000.0f, "10k" } })
        g.drawText (t, juce::Rectangle<float> (xFor (f, r) + 2.0f, r.getBottom() - 13.0f, 30.0f, 12.0f), juce::Justification::left);
    const auto s = getSettings();
    // Matched range.
    g.setColour (c::accent.withAlpha (0.06f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor ((float) s.lowHz, r), r.getY(), xFor ((float) s.highHz, r), r.getBottom()));

    auto spectrumPath = [&] (const dsp::SpectrumMatcher::Spectrum& db, float top, float span) {
        juce::Path path;
        bool started = false;
        for (int b = 0; b < dsp::SpectrumMatcher::kBands; ++b)
        {
            const float f = (float) dsp::SpectrumMatcher::bandCentreHz (b);
            if (f < 20.0f || f > 20000.0f || db[(std::size_t) b] < -199.0)
                continue;
            const float y = r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, (top - (float) db[(std::size_t) b]) / span);
            if (! started)
                path.startNewSubPath (xFor (f, r), y);
            else
                path.lineTo (xFor (f, r), y);
            started = true;
        }
        return path;
    };
    if (haveRef || haveSrc)
    {
        float top = -200.0f;
        for (auto* db : { &refDb, &srcDb })
            for (double v : *db)
                top = juce::jmax (top, (float) v);
        top += 6.0f;
        const float span = 72.0f;
        if (haveSrc)
        {
            g.setColour (c::spectrumPost.withAlpha (0.8f));
            g.strokePath (spectrumPath (srcDb, top, span), juce::PathStrokeType (1.4f));
        }
        if (haveRef)
        {
            g.setColour (c::target.withAlpha (0.9f));
            g.strokePath (spectrumPath (refDb, top, span), juce::PathStrokeType (1.4f));
        }
    }
    if (haveRef && haveSrc)
    {
        const float span = (float) juce::jmax (6.0, s.rangeDb * 1.25);
        auto yCurve = [&] (double db) { return r.getCentreY() - (float) db / span * r.getHeight() * 0.5f; };
        g.setColour (c::panelEdge.brighter (0.2f));
        g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX(), r.getRight());
        juce::Path path;
        bool started = false;
        for (int b = 0; b < dsp::SpectrumMatcher::kBands; ++b)
        {
            const float f = (float) dsp::SpectrumMatcher::bandCentreHz (b);
            if (f < 20.0f || f > 20000.0f)
                continue;
            if (! started)
                path.startNewSubPath (xFor (f, r), yCurve (curve[(std::size_t) b]));
            else
                path.lineTo (xFor (f, r), yCurve (curve[(std::size_t) b]));
            started = true;
        }
        g.setColour (c::response);
        g.strokePath (path, juce::PathStrokeType (2.0f));
        const auto& l = dsp::bandLayout (model.layout);
        g.setColour (c::selection);
        for (int b = 0; b < l.numBands && b < (int) sliders.size(); ++b)
        {
            const float x = xFor ((float) l.centreHz[(std::size_t) b], r);
            g.fillEllipse (x - 3.0f, yCurve (sliders[(std::size_t) b]) - 3.0f, 6.0f, 6.0f);
        }
        g.setColour (c::textMuted);
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (s.rangeDb, 0) + " dB",
                    r.removeFromTop (14.0f).removeFromRight (60.0f), juce::Justification::right);
    }
    else
    {
        g.setColour (c::textMuted);
        g.setFont (font (12.0f));
        g.drawFittedText ("Capture or load a reference and capture the programme: their long-term spectra and the match curve "
                          "appear here.",
                          plotArea.reduced (20), juce::Justification::centred, 3);
    }
    // Legend.
    auto legend = plotArea.toFloat().reduced (10.0f, 8.0f).removeFromTop (14.0f);
    g.setFont (font (10.5f, true));
    for (auto [name, colour] : { std::pair { "REFERENCE", c::target }, std::pair { "PROGRAMME", c::spectrumPost },
                                 std::pair { "MATCH CURVE", c::response }, std::pair { "FADERS", c::selection } })
    {
        g.setColour (colour);
        g.drawText (name, legend.removeFromLeft (86.0f), juce::Justification::centredLeft);
    }
}

void MatchPanel::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto left = r.removeFromLeft (juce::jmin (420, r.getWidth() / 2));
    r.removeFromLeft (8);
    plotArea = r;

    refRow = left.removeFromTop (20);
    auto refButtons = left.removeFromTop (26);
    captureInput.setBounds (refButtons.removeFromLeft (118).reduced (1));
    captureSidechain.setBounds (refButtons.removeFromLeft (86).reduced (1));
    loadFile.setBounds (refButtons.removeFromLeft (100).reduced (1));
    clearRef.setBounds (refButtons.removeFromLeft (60).reduced (1));
    left.removeFromTop (4);
    srcRow = left.removeFromTop (20);
    auto srcButtons = left.removeFromTop (26);
    captureSource.setBounds (srcButtons.removeFromLeft (150).reduced (1));
    clearSrc.setBounds (srcButtons.removeFromLeft (60).reduced (1));
    left.removeFromTop (4);
    auto applyRow = left.removeFromBottom (28);
    apply.setBounds (applyRow.removeFromLeft (180).reduced (1));
    left.removeFromBottom (4);
    const int w = left.getWidth() / 5;
    for (auto [slider, label] : { std::pair { &amount, &amountLabel }, std::pair { &smoothing, &smoothingLabel },
                                  std::pair { &range, &rangeLabel }, std::pair { &low, &lowLabel }, std::pair { &high, &highLabel } })
    {
        auto col = left.removeFromLeft (w);
        label->setBounds (col.removeFromTop (16));
        slider->setBounds (col);
    }
}

} // namespace zygote::eq::ui
