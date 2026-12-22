#include "UI/ResponseDisplay.h"

namespace zygote::eq::ui
{
namespace
{
    constexpr float kMinHz = 20.0f, kMaxHz = 20000.0f;
    constexpr float kSpecTopDb = 6.0f, kSpecBottomDb = -96.0f;

    juce::String hzLabel (float f)
    {
        return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f || std::fmod (f, 1000.0f) == 0.0f ? 0 : 1) + "k"
                            : juce::String (juce::roundToInt (f));
    }
} // namespace

ResponseDisplay::ResponseDisplay()
{
    setTitle ("Frequency response display");
    setDescription ("Analyser spectra, band responses, target curve and the actual response of the equalizer. "
                    "Drag a band marker vertically to change its gain; double-click a marker to reset it; Alt + drag to listen to "
                    "a region of the input alone.");
    setRepaintsOnMouseActivity (false);
}

void ResponseDisplay::setCurves (Curves c)
{
    curves = std::move (c);
    repaint();
}

void ResponseDisplay::setSpectra (const dsp::SpectrumAnalyzer* p, const dsp::SpectrumAnalyzer* q)
{
    pre = p;
    post = q;
    repaint();
}

void ResponseDisplay::setOptions (const Options& o)
{
    options = o;
    repaint();
}

void ResponseDisplay::setOverlays (Overlays o)
{
    overlays = std::move (o);
    repaint();
}

juce::Rectangle<float> ResponseDisplay::plot() const
{
    return getLocalBounds().toFloat().reduced (10.0f, 8.0f).withTrimmedLeft (26.0f).withTrimmedRight (30.0f).withTrimmedBottom (14.0f);
}

float ResponseDisplay::xFor (float hz) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * std::log (juce::jlimit (kMinHz, kMaxHz, hz) / kMinHz) / std::log (kMaxHz / kMinHz);
}

float ResponseDisplay::hzFor (float x) const
{
    const auto r = plot();
    return kMinHz * std::pow (kMaxHz / kMinHz, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth()));
}

float ResponseDisplay::yFor (float db) const
{
    const auto r = plot();
    return juce::jmap (db, -options.rangeDb, options.rangeDb, r.getBottom(), r.getY());
}

float ResponseDisplay::dbFor (float y) const
{
    const auto r = plot();
    return juce::jmap (y, r.getBottom(), r.getY(), -options.rangeDb, options.rangeDb);
}

float ResponseDisplay::ySpectrum (float dbfs) const
{
    const auto r = plot();
    return juce::jmap (juce::jlimit (kSpecBottomDb, kSpecTopDb, dbfs), kSpecBottomDb, kSpecTopDb, r.getBottom(), r.getY());
}

juce::Path ResponseDisplay::curvePath (const std::vector<float>& db) const
{
    juce::Path p;
    const auto r = plot();
    for (size_t i = 0; i < db.size() && i < curves.freqs.size(); ++i)
    {
        const float x = xFor (curves.freqs[i]);
        const float y = juce::jlimit (r.getY() - 40.0f, r.getBottom() + 40.0f, yFor (db[i]));
        if (i == 0)
            p.startNewSubPath (x, y);
        else
            p.lineTo (x, y);
    }
    return p;
}

void ResponseDisplay::setSnapshot (std::vector<float> hz, std::vector<float> db, const juce::String& label)
{
    snapHz = std::move (hz);
    snapDb = std::move (db);
    snapLabel = label;
    repaint();
}

void ResponseDisplay::setMasking (std::vector<float> hz, std::vector<float> db, const juce::String& name)
{
    maskHz = std::move (hz);
    maskDb = std::move (db);
    maskName = name;
    repaint();
}

std::vector<ResponseDisplay::MaskedRegion> ResponseDisplay::maskedRegions() const
{
    std::vector<MaskedRegion> out;
    if (post == nullptr || post->numBins() == 0 || maskHz.empty())
        return out;
    MaskedRegion current;
    bool open = false;
    for (size_t k = 0; k < maskHz.size(); ++k)
    {
        const float own = (float) post->smoothedDb (maskHz[k], 1.0 / 6.0, false);
        const bool masked = maskDb[k] > -90.0f && own > -90.0f && maskDb[k] >= own - 3.0f;
        if (masked)
        {
            if (! open)
            {
                current = { maskHz[k], maskHz[k], maskDb[k] - own };
                open = true;
            }
            current.highHz = maskHz[k];
            current.excessDb = std::max (current.excessDb, maskDb[k] - own);
        }
        else if (open)
        {
            out.push_back (current);
            open = false;
        }
    }
    if (open)
        out.push_back (current);
    return out;
}

void ResponseDisplay::drawSpectrum (juce::Graphics& g, const dsp::SpectrumAnalyzer& a, bool filled, juce::Colour c) const
{
    const auto r = plot();
    juce::Path p;
    const int points = juce::jmax (64, (int) (r.getWidth() / 2.0f));
    for (int i = 0; i <= points; ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) points;
        const float f = hzFor (x);
        const float db = (float) a.smoothedDb (f, options.smoothingOctaves, options.peakHold)
                         + options.tiltDbPerOctave * std::log2 (f / 1000.0f);
        const float y = ySpectrum (db);
        if (i == 0)
            p.startNewSubPath (x, y);
        else
            p.lineTo (x, y);
    }
    if (filled)
    {
        juce::Path area (p);
        area.lineTo (r.getRight(), r.getBottom());
        area.lineTo (r.getX(), r.getBottom());
        area.closeSubPath();
        g.setColour (c.withAlpha (0.22f));
        g.fillPath (area);
    }
    g.setColour (c.withAlpha (filled ? 0.45f : 0.75f));
    g.strokePath (p, juce::PathStrokeType (1.0f));
}

void ResponseDisplay::paint (juce::Graphics& g)
{
    const auto full = getLocalBounds().toFloat();
    drawPanel (g, full, 8.0f);
    const auto r = plot();

    // Grid: frequency decades and gain steps.
    g.setFont (font (10.0f));
    for (float f : { 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 90.0f, 100.0f, 200.0f, 300.0f, 400.0f, 500.0f, 600.0f, 700.0f, 800.0f,
                     900.0f, 1000.0f, 2000.0f, 3000.0f, 4000.0f, 5000.0f, 6000.0f, 7000.0f, 8000.0f, 9000.0f, 10000.0f, 20000.0f })
    {
        const bool major = f == 20.0f || f == 50.0f || f == 100.0f || f == 200.0f || f == 500.0f || f == 1000.0f || f == 2000.0f
                           || f == 5000.0f || f == 10000.0f || f == 20000.0f;
        const float x = xFor (f);
        g.setColour (colours::panelEdge.withAlpha (major ? 0.9f : 0.35f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        if (major)
        {
            g.setColour (colours::textMuted);
            g.drawText (hzLabel (f), juce::Rectangle<float> (x - 18.0f, r.getBottom() + 1.0f, 36.0f, 12.0f), juce::Justification::centred);
        }
    }
    const float step = options.rangeDb <= 6.0f ? 1.0f : (options.rangeDb <= 12.0f ? 3.0f : 6.0f);
    for (float db = -options.rangeDb; db <= options.rangeDb + 0.01f; db += step)
    {
        const float y = yFor (db);
        g.setColour (db == 0.0f ? colours::textMuted.withAlpha (0.8f) : colours::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (colours::textMuted);
        g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (r.getX() - 28.0f, y - 6.0f, 24.0f, 12.0f),
                    juce::Justification::centredRight);
    }
    for (float dbfs : { 0.0f, -24.0f, -48.0f, -72.0f, -96.0f })
    {
        const float y = ySpectrum (dbfs);
        g.setColour (colours::textMuted.withAlpha (0.7f));
        g.drawText (juce::String ((int) dbfs), juce::Rectangle<float> (r.getRight() + 3.0f, y - 6.0f, 28.0f, 12.0f),
                    juce::Justification::centredLeft);
    }

    g.saveState();
    g.reduceClipRegion (r.toNearestInt());

    // Problem regions and the auditioned band, behind everything else.
    for (const auto& [lo, hi] : overlays.problemRegions)
    {
        g.setColour (colours::difference.withAlpha (0.08f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (lo), r.getY(), xFor (hi), r.getBottom()));
    }
    if (overlays.auditioning)
    {
        // -3 dB edges of a band-pass with quality Q: f (sqrt(1 + 1/(4 Q^2)) -+ 1/(2 Q)).
        const float iq = 1.0f / (2.0f * juce::jmax (0.5f, overlays.auditionQ)), root = std::sqrt (1.0f + iq * iq);
        const float lo = overlays.auditionHz * (root - iq), hi = overlays.auditionHz * (root + iq);
        g.setColour (colours::accent.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (lo), r.getY(), xFor (hi), r.getBottom()));
        g.setColour (colours::accent);
        g.setFont (font (11.0f, true));
        g.drawText ("LISTENING", juce::Rectangle<float> (xFor (overlays.auditionHz) - 40.0f, r.getY() + 4.0f, 80.0f, 14.0f),
                    juce::Justification::centred);
    }

    if (pre != nullptr && options.showPre && pre->numBins() > 0)
        drawSpectrum (g, *pre, true, colours::spectrumPre);
    if (post != nullptr && options.showPost && post->numBins() > 0)
        drawSpectrum (g, *post, false, colours::spectrumPost);
    if (sidechain != nullptr && sidechain->numBins() > 0)
        drawSpectrum (g, *sidechain, false, colours::meterMid);
    auto stored = [this] (const std::vector<float>& hz, const std::vector<float>& db) {
        juce::Path p;
        for (size_t i = 0; i < hz.size(); ++i)
        {
            const float x = xFor (hz[i]), y = ySpectrum (db[i] + options.tiltDbPerOctave * std::log2 (hz[i] / 1000.0f));
            if (i == 0)
                p.startNewSubPath (x, y);
            else
                p.lineTo (x, y);
        }
        return p;
    };
    if (! snapHz.empty())
    {
        juce::Path dashed;
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, stored (snapHz, snapDb), dashes, 2);
        g.setColour (colours::metalLight.withAlpha (0.8f));
        g.fillPath (dashed);
        g.setFont (font (11.0f));
        g.drawText ("SNAPSHOT " + snapLabel, plot().reduced (8.0f, 4.0f).removeFromTop (14.0f), juce::Justification::centredLeft);
    }
    if (! maskHz.empty())
    {
        for (const auto& m : maskedRegions())
        {
            const float x0 = xFor (m.lowHz * std::exp2 (-1.0f / 12.0f)), x1 = xFor (m.highHz * std::exp2 (1.0f / 12.0f));
            g.setColour (colours::difference.withAlpha (juce::jlimit (0.08f, 0.28f, 0.08f + 0.02f * (m.excessDb + 3.0f))));
            g.fillRect (juce::Rectangle<float> (x0, r.getY(), x1 - x0, r.getHeight()));
        }
        juce::Path dotted;
        const float dots[] = { 1.5f, 3.0f };
        juce::PathStrokeType (1.4f).createDashedStroke (dotted, stored (maskHz, maskDb), dots, 2);
        g.setColour (colours::difference.withAlpha (0.9f));
        g.fillPath (dotted);
        g.setFont (font (11.0f));
        g.drawText ("MASKING: " + maskName, plot().reduced (8.0f, 4.0f).removeFromTop (28.0f).removeFromBottom (14.0f), juce::Justification::centredLeft);
    }

    if (options.showBands)
    {
        g.setColour (colours::bandCurve.withAlpha (0.35f));
        for (const auto& b : curves.bands)
            g.strokePath (curvePath (b), juce::PathStrokeType (1.0f));
    }
    if (options.showDifference && ! curves.difference.empty())
    {
        g.setColour (colours::difference.withAlpha (0.9f));
        g.strokePath (curvePath (curves.difference), juce::PathStrokeType (1.2f));
    }
    if (! curves.target.empty())
    {
        juce::Path dashed;
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, curvePath (curves.target), dashes, 2);
        g.setColour (colours::target.withAlpha (0.9f));
        g.fillPath (dashed);
    }
    for (const auto& a : overlays.adaptive)
        if (a.enabled && ! a.db.empty())
        {
            g.setColour (colours::adaptive.withAlpha (0.75f));
            g.strokePath (curvePath (a.db), juce::PathStrokeType (1.2f));
        }
    if (! curves.actual.empty())
    {
        auto shown = curves.actual;
        if (overlays.adaptiveTotalDb.size() == shown.size())
            for (size_t i = 0; i < shown.size(); ++i)
                shown[i] += overlays.adaptiveTotalDb[i];
        const auto p = curvePath (shown);
        g.setColour (colours::response.withAlpha (0.18f));
        g.strokePath (p, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::response);
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Phase or group delay (0.6.0), on their own scale at the right edge of the plot.
    const bool phaseShown = options.showPhase && curves.phaseDeg.size() == curves.freqs.size();
    const bool delayShown = ! phaseShown && options.showGroupDelay && curves.groupDelayMs.size() == curves.freqs.size();
    if (phaseShown || delayShown)
    {
        const auto& v = phaseShown ? curves.phaseDeg : curves.groupDelayMs;
        float lo = -180.0f, hi = 180.0f;
        if (delayShown)
        {
            float top = 0.0f, bottom = 0.0f;
            for (float d : v)
            {
                top = std::max (top, d);
                bottom = std::min (bottom, d);
            }
            const float span = std::max (1.0f, top - bottom);
            const float msStep = span <= 2.0f ? 0.5f : (span <= 10.0f ? 2.0f : (span <= 50.0f ? 10.0f : (span <= 200.0f ? 50.0f : 250.0f)));
            const float fine = msStep / 4.0f;
            lo = bottom < 0.0f ? std::floor (bottom / fine) * fine : 0.0f;
            hi = std::ceil (top * 1.1f / msStep) * msStep;
            if (hi <= lo)
                hi = lo + msStep;
        }
        auto yOf = [&] (float value) { return r.getBottom() - (juce::jlimit (lo, hi, value) - lo) / (hi - lo) * r.getHeight(); };
        juce::Path path;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const float x = xFor (curves.freqs[i]), y = yOf (v[i]);
            // Phase wraps at +-180 degrees: the line breaks there instead of crossing the plot.
            if (i == 0 || (phaseShown && std::abs (v[i] - v[i - 1]) > 180.0f))
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
        g.setColour (colours::passFilter.withAlpha (0.9f));
        g.strokePath (path, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (font (10.0f));
        auto label = [&] (float value, const juce::String& text) {
            g.drawText (text, juce::Rectangle<float> (r.getRight() - 60.0f, yOf (value) - 6.0f, 56.0f, 12.0f), juce::Justification::centredRight);
        };
        if (phaseShown)
        {
            label (170.0f, "+180" + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")));
            label (0.0f, "0" + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")));
            label (-170.0f, "-180" + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")));
        }
        else
        {
            label (hi - 0.04f * (hi - lo), juce::String (hi, hi < 10.0f ? 1 : 0) + " ms");
            label (lo + 0.04f * (hi - lo), juce::String (lo, std::abs (lo) < 10.0f ? 1 : 0) + " ms");
            if (lo < 0.0f)
                label (0.0f, "0 ms");
        }
    }

    // Adaptive band markers at their current gain, resonance candidates along the top edge.
    for (const auto& a : overlays.adaptive)
    {
        if (! a.enabled)
            continue;
        const float x = xFor (a.frequencyHz), y = juce::jlimit (r.getY() + 4.0f, r.getBottom() - 4.0f, yFor (a.gainDb));
        juce::Path diamond;
        diamond.addQuadrilateral (x, y - 6.0f, x + 6.0f, y, x, y + 6.0f, x - 6.0f, y);
        g.setColour (colours::adaptive);
        g.fillPath (diamond);
    }
    for (const auto& [f, confidence] : overlays.resonances)
    {
        const float x = xFor (f);
        juce::Path tri;
        tri.addTriangle (x - 6.0f, r.getY(), x + 6.0f, r.getY(), x, r.getY() + 10.0f);
        g.setColour ((confidence >= 0.8f ? colours::meterHigh : (confidence >= 0.6f ? colours::target : colours::textMuted)).withAlpha (0.95f));
        g.fillPath (tri);
        g.setColour (colours::textMuted.withAlpha (0.35f));
        g.drawVerticalLine ((int) x, r.getY() + 10.0f, r.getBottom());
    }

    // Stability: where the realised curve rises above the target between bands.
    for (const auto& pk : overlays.stabilityPeaks)
    {
        const float x = xFor (pk.frequencyHz);
        const float y = juce::jlimit (r.getY() + 16.0f, r.getBottom() - 4.0f, yFor (pk.levelDb)) - 8.0f;
        juce::Path warn;
        warn.addTriangle (x - 5.0f, y - 8.0f, x + 5.0f, y - 8.0f, x, y);
        g.setColour (colours::meterMid);
        g.fillPath (warn);
        g.setFont (font (10.5f, true));
        g.drawText ("+" + juce::String (pk.excessDb, 1), juce::Rectangle<float> (x - 24.0f, y - 22.0f, 48.0f, 12.0f), juce::Justification::centred);
    }

    // Band markers at the slider values.
    for (size_t b = 0; b < curves.centres.size() && b < curves.sliderDb.size(); ++b)
    {
        const float x = xFor (curves.centres[b]);
        const float y = juce::jlimit (r.getY() + 4.0f, r.getBottom() - 4.0f, yFor (curves.sliderDb[b]));
        const bool sel = b < curves.selected.size() && curves.selected[b];
        const bool hot = (int) b == hoverBand || (int) b == dragBand;
        const float d = hot ? 9.0f : 7.0f;
        g.setColour ((sel ? colours::selection : colours::target).withAlpha (hot ? 1.0f : 0.85f));
        g.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ x, y }));
        g.setColour (colours::background);
        g.drawEllipse (juce::Rectangle<float> (d, d).withCentre ({ x, y }), 1.0f);
    }
    if (overlays.listenLabel.isNotEmpty())
    {
        g.setColour (colours::accent);
        g.setFont (font (11.5f, true));
        g.drawText (overlays.listenLabel, r.withHeight (16.0f).translated (0.0f, 4.0f), juce::Justification::centredTop);
    }
    if (drawMode)
    {
        g.setColour (colours::selection.withAlpha (0.8f));
        g.setFont (font (11.0f, true));
        g.drawText ("DRAW", r.withHeight (16.0f).translated (8.0f, 4.0f), juce::Justification::topLeft);
    }
    g.restoreState();

    // Hover read-out: frequency and actual response under the cursor.
    if (hover.x >= r.getX() && hover.x <= r.getRight() && ! curves.actual.empty())
    {
        const float f = hzFor (hover.x);
        size_t idx = 0;
        while (idx + 1 < curves.freqs.size() && curves.freqs[idx + 1] < f)
            ++idx;
        // The musical note of the frequency (A4 = 440 Hz) and how far from it, in cents (0.6.0).
        const double midi = 69.0 + 12.0 * std::log2 ((double) f / 440.0);
        const int note = (int) std::lround (midi);
        const int cents = (int) std::lround (100.0 * (midi - note));
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const juce::String noteText = juce::String (names[((note % 12) + 12) % 12]) + juce::String (note / 12 - 1)
                                      + (cents == 0 ? juce::String() : (cents > 0 ? " +" : " ") + juce::String (cents) + " c");
        juce::String text = (f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String (f, 1) + " Hz") + " (" + noteText + ")   "
                            + juce::String (curves.actual[idx], 2) + " dB";
        if (! curves.target.empty())
            text << "   target " << juce::String (curves.target[idx], 2) << " dB";
        if (options.showPhase && idx < curves.phaseDeg.size())
            text << "   phase " << juce::String (curves.phaseDeg[idx], 1) << juce::String (juce::CharPointer_UTF8 ("\xc2\xb0"));
        else if (options.showGroupDelay && idx < curves.groupDelayMs.size())
            text << "   delay " << juce::String (curves.groupDelayMs[idx], 3) << " ms";
        g.setFont (font (11.5f));
        g.setColour (colours::textPrimary);
        g.drawText (text, r.withHeight (16.0f).translated (0.0f, 2.0f).reduced (8.0f, 0.0f), juce::Justification::topRight);
    }
}

int ResponseDisplay::bandNear (juce::Point<float> p) const
{
    int best = -1;
    float bestDist = 14.0f;
    for (size_t b = 0; b < curves.centres.size(); ++b)
    {
        const float dx = std::abs (xFor (curves.centres[b]) - p.x);
        if (dx < bestDist)
        {
            bestDist = dx;
            best = (int) b;
        }
    }
    return best;
}

void ResponseDisplay::mouseMove (const juce::MouseEvent& e)
{
    hover = e.position;
    hoverBand = bandNear (e.position);
    repaint();
}

void ResponseDisplay::mouseExit (const juce::MouseEvent&)
{
    hover = { -1.0f, -1.0f };
    hoverBand = -1;
    repaint();
}

void ResponseDisplay::setDrawMode (bool on)
{
    drawMode = on;
    setMouseCursor (on ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ResponseDisplay::drawStroke (juce::Point<float> from, juce::Point<float> to)
{
    // Every band whose centre lies on the segment takes the gain of the segment at that centre; a
    // click (no movement) sets the nearest band.
    const float x0 = juce::jmin (from.x, to.x), x1 = juce::jmax (from.x, to.x);
    auto setBand = [this] (int b, float y) {
        const float value = std::round (juce::jlimit (-18.0f, 18.0f, dbFor (y)) * 10.0f) / 10.0f;
        if (std::find (drawnBands.begin(), drawnBands.end(), b) == drawnBands.end())
        {
            drawnBands.push_back (b);
            if (onBandGestureBegin)
                onBandGestureBegin (b);
        }
        if (onBandValue)
            onBandValue (b, value);
    };
    bool any = false;
    for (size_t b = 0; b < curves.centres.size(); ++b)
    {
        const float x = xFor (curves.centres[b]);
        if (x < x0 || x > x1)
            continue;
        const float t = x1 > x0 ? (x - from.x) / (to.x - from.x) : 1.0f;
        setBand ((int) b, from.y + t * (to.y - from.y));
        any = true;
    }
    if (! any && from == to)
    {
        const int b = bandNear (to);
        if (b >= 0)
            setBand (b, to.y);
    }
}

void ResponseDisplay::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && ! drawMode && bandNear (e.position) < 0)
    {
        if (onSpectrumMenu)
            onSpectrumMenu (hzFor (e.position.x));
        return;
    }
    if (e.mods.isAltDown() && onAudition)
    {
        auditionDrag = true;
        onAudition (true, hzFor (e.position.x));
        return;
    }
    if (drawMode || e.mods.isCommandDown())
    {
        drawing = true;
        drawnBands.clear();
        lastDraw = e.position;
        drawStroke (e.position, e.position);
        return;
    }
    dragBand = bandNear (e.position);
    if (dragBand >= 0 && dragBand < (int) curves.sliderDb.size())
    {
        dragStartDb = curves.sliderDb[(size_t) dragBand];
        dragStartY = e.position.y;
        if (onBandGestureBegin)
            onBandGestureBegin (dragBand);
    }
}

void ResponseDisplay::mouseDrag (const juce::MouseEvent& e)
{
    hover = e.position;
    if (auditionDrag)
    {
        if (onAudition)
            onAudition (true, hzFor (e.position.x));
        return;
    }
    if (drawing)
    {
        drawStroke (lastDraw, e.position);
        lastDraw = e.position;
        return;
    }
    if (dragBand < 0)
        return;
    const float dbPerPixel = 2.0f * options.rangeDb / plot().getHeight() * (e.mods.isShiftDown() ? 0.2f : 1.0f);
    const float value = juce::jlimit (-18.0f, 18.0f, dragStartDb - (e.position.y - dragStartY) * dbPerPixel);
    if (onBandValue)
        onBandValue (dragBand, std::round (value * 10.0f) / 10.0f);
}

void ResponseDisplay::mouseUp (const juce::MouseEvent&)
{
    if (auditionDrag)
    {
        auditionDrag = false;
        if (onAudition)
            onAudition (false, 1000.0f);
        return;
    }
    if (drawing)
    {
        drawing = false;
        if (onBandGestureEnd)
            for (int b : drawnBands)
                onBandGestureEnd (b);
        drawnBands.clear();
        return;
    }
    if (dragBand >= 0 && onBandGestureEnd)
        onBandGestureEnd (dragBand);
    dragBand = -1;
}

void ResponseDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int b = bandNear (e.position);
    if (b < 0)
        return;
    if (onBandGestureBegin)
        onBandGestureBegin (b);
    if (onBandValue)
        onBandValue (b, 0.0f);
    if (onBandGestureEnd)
        onBandGestureEnd (b);
}

} // namespace zygote::eq::ui
