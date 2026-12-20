#include "UI/AnalysisPanel.h"

namespace zygote::eq::ui
{
namespace
{
    constexpr int kHeaderH = 26, kRowH = 34, kButtonW = 58;

    juce::String hz (double f)
    {
        return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
    }

    juce::Colour confidenceColour (double c)
    {
        return c >= 0.8 ? colours::meterHigh : (c >= 0.6 ? colours::target : colours::textMuted);
    }
} // namespace

AnalysisPanel::AnalysisPanel()
{
    resonanceToggle.setTooltip ("Run the resonance detector on the input (off the audio thread). It needs a few seconds of material "
                                "with some broadband content; note partials are not reported as resonances.");
    problemToggle.setTooltip ("Compare the long-term spectrum of the input with the programme's own spectral trend and list the "
                              "regions that depart from it (after 3 s of analysis).");
    resetButton.setTooltip ("Forget the analysis so far and start again.");
    auto toggled = [this] {
        if (onAnalysisToggled)
            onAnalysisToggled (resonanceToggle.getToggleState(), problemToggle.getToggleState());
    };
    resonanceToggle.onClick = toggled;
    problemToggle.onClick = toggled;
    resetButton.onClick = [this] {
        if (onReset)
            onReset();
    };
    addAndMakeVisible (resonanceToggle);
    addAndMakeVisible (problemToggle);
    addAndMakeVisible (resetButton);
}

void AnalysisPanel::setResonances (std::vector<Resonance> r)
{
    resonances = std::move (r);
    repaint();
}

void AnalysisPanel::setProblems (std::vector<Problem> p, double analysedSeconds)
{
    problems = std::move (p);
    seconds = analysedSeconds;
    repaint();
}

void AnalysisPanel::setAnalysisState (bool r, bool p)
{
    resonanceToggle.setToggleState (r, juce::dontSendNotification);
    problemToggle.setToggleState (p, juce::dontSendNotification);
}

void AnalysisPanel::setListening (int column, int row)
{
    listenColumn = column;
    listenRow = row;
    repaint();
}

void AnalysisPanel::resized()
{
    auto r = getLocalBounds();
    columns[0] = r.removeFromLeft (r.getWidth() / 2).reduced (0, 0).withTrimmedRight (5);
    columns[1] = r.withTrimmedLeft (5);
    auto h0 = columns[0].withHeight (kHeaderH).reduced (8, 3);
    resonanceToggle.setBounds (h0.removeFromLeft (200));
    auto h1 = columns[1].withHeight (kHeaderH).reduced (8, 3);
    resetButton.setBounds (h1.removeFromRight (64));
    problemToggle.setBounds (h1.removeFromLeft (170));
}

juce::Rectangle<int> AnalysisPanel::rowArea (int column, int row) const
{
    return columns[column].withTrimmedTop (kHeaderH + 4 + row * kRowH).withHeight (kRowH - 4).reduced (8, 0);
}

juce::Rectangle<int> AnalysisPanel::buttonArea (int column, int row, int button) const
{
    auto r = rowArea (column, row);
    auto right = r.removeFromRight (kButtonW * 2 + 6);
    return (button == 0 ? right.removeFromLeft (kButtonW) : right.removeFromRight (kButtonW)).reduced (0, 5);
}

AnalysisPanel::Hit AnalysisPanel::hitTest (juce::Point<int> p) const
{
    for (int c = 0; c < 2; ++c)
    {
        const int n = c == 0 ? (int) resonances.size() : (int) problems.size();
        for (int row = 0; row < n; ++row)
        {
            if (rowArea (c, row).getBottom() > columns[c].getBottom())
                break;
            if (! rowArea (c, row).contains (p))
                continue;
            for (int b = 0; b < 2; ++b)
                if (buttonArea (c, row, b).contains (p))
                    return { c, row, b };
            return { c, row, -1 };
        }
    }
    return {};
}

void AnalysisPanel::paint (juce::Graphics& g)
{
    namespace c = colours;
    for (int col = 0; col < 2; ++col)
    {
        drawPanel (g, columns[col].toFloat(), 6.0f);
        const bool active = col == 0 ? resonanceToggle.getToggleState() : problemToggle.getToggleState();
        const int n = col == 0 ? (int) resonances.size() : (int) problems.size();
        if (n == 0)
        {
            g.setColour (c::textMuted);
            g.setFont (font (12.0f));
            juce::String msg;
            if (! active)
                msg = col == 0 ? "Resonance detector off." : "Problem finder off.";
            else if (col == 0)
                msg = "No resonance candidate yet. Fixed resonances show up after a few seconds of material with broadband content.";
            else
                msg = seconds < 3.0 ? "Listening to the input... (" + juce::String (seconds, 1) + " s of 3 s)"
                                    : "No region departs from the programme's trend by more than its threshold.";
            g.drawFittedText (msg, columns[col].withTrimmedTop (kHeaderH + 6).reduced (12, 4), juce::Justification::topLeft, 3);
            continue;
        }
        for (int row = 0; row < n; ++row)
        {
            auto r = rowArea (col, row);
            if (r.getBottom() > columns[col].getBottom())
                break;
            const bool listening = listenColumn == col && listenRow == row;
            g.setColour (hover.column == col && hover.row == row ? c::panelRaised.brighter (0.06f) : c::panelRaised);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);
            auto text = r.withTrimmedRight (kButtonW * 2 + 12).reduced (8, 2);
            double confidence = 0.0;
            juce::String line1, line2;
            if (col == 0)
            {
                const auto& x = resonances[(size_t) row];
                confidence = x.confidence;
                line1 = hz (x.frequency) + "   Q " + (x.qLowerBound ? ">= " : "") + juce::String (x.q, 1) + "   +"
                        + juce::String (x.prominenceDb, 1) + " dB";
                line2 = "confidence " + juce::String (juce::roundToInt (x.confidence * 100.0)) + " %   suggested cut "
                        + juce::String (x.cutDb, 1) + " dB" + (x.fromPartials ? "   via partials" : "");
            }
            else
            {
                const auto& x = problems[(size_t) row];
                confidence = x.confidence;
                line1 = x.title;
                line2 = hz (x.lowHz) + " - " + hz (x.highHz) + "   " + (x.deviationDb >= 0.0 ? "+" : "") + juce::String (x.deviationDb, 1)
                        + " dB vs trend   " + juce::String (juce::roundToInt (x.confidence * 100.0)) + " %";
            }
            g.setColour (confidenceColour (confidence));
            g.fillRoundedRectangle (r.toFloat().withWidth (4.0f), 2.0f);
            g.setColour (c::textPrimary);
            g.setFont (font (12.5f, true));
            g.drawText (line1, text.removeFromTop (text.getHeight() / 2), juce::Justification::centredLeft);
            g.setColour (c::textSecondary);
            g.setFont (font (11.5f));
            g.drawText (line2, text, juce::Justification::centredLeft);

            for (int b = 0; b < 2; ++b)
            {
                auto br = buttonArea (col, row, b).toFloat();
                const bool on = b == 0 && listening;
                g.setColour (on ? c::accent : (hover.column == col && hover.row == row && hover.button == b ? c::metalDark : c::panelEdge));
                g.fillRoundedRectangle (br, 4.0f);
                g.setColour (on ? c::background : c::textPrimary);
                g.setFont (font (11.0f, true));
                g.drawText (b == 0 ? (on ? "STOP" : "LISTEN") : (col == 0 ? "ADAPT" : "APPLY"), br, juce::Justification::centred);
            }
        }
    }
}

void AnalysisPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());
    if (h.column != hover.column || h.row != hover.row || h.button != hover.button)
    {
        hover = h;
        repaint();
    }
}

void AnalysisPanel::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void AnalysisPanel::mouseDown (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());
    if (h.button < 0 || h.row < 0)
        return;
    if (h.button == 0)
    {
        const bool stop = listenColumn == h.column && listenRow == h.row;
        if (onListen)
        {
            if (stop)
                onListen (false, 1000.0, 4.0);
            else if (h.column == 0)
            {
                const auto& x = resonances[(size_t) h.row];
                onListen (true, x.frequency, juce::jlimit (2.0, 12.0, x.q));
            }
            else
            {
                const auto& x = problems[(size_t) h.row];
                const double q = x.highHz > x.lowHz ? juce::jlimit (0.7, 8.0, x.centreHz / (x.highHz - x.lowHz)) : 4.0;
                onListen (true, x.centreHz, q);
            }
        }
        setListening (stop ? -1 : h.column, stop ? -1 : h.row);
    }
    else if (h.column == 0 && onUseResonance)
        onUseResonance (resonances[(size_t) h.row]);
    else if (h.column == 1 && onApplyProblem)
        onApplyProblem (problems[(size_t) h.row]);
}

juce::String AnalysisPanel::getTooltip()
{
    if (hover.row < 0)
        return {};
    if (hover.button == 0)
        return "Listen to this region of the input alone (spectral audition). Click again to stop.";
    if (hover.column == 0)
    {
        if (hover.button == 1)
            return "Put an adaptive band on this resonance (relative detection, cut up to the suggested depth): it acts only when "
                   "the resonance stands out.";
        const auto& x = resonances[(size_t) hover.row];
        if (x.fromPartials)
            return "Found through the partials: notes that pass through this region come out louder than their neighbouring "
                   "partials, consistently across different notes. Confidence = excess (" + juce::String (x.sProm, 2) + ") x amount of "
                   "evidence (" + juce::String (x.sPers, 2) + ") x number of different notes (" + juce::String (x.sCross, 2) + ").";
        return "Confidence = product of five measured sub-scores: prominence " + juce::String (x.sProm, 2) + ", persistence "
               + juce::String (x.sPers, 2) + ", frequency stability " + juce::String (x.sStab, 2) + ", non-harmonicity "
               + juce::String (x.sHarm, 2) + ", across notes " + juce::String (x.sCross, 2)
               + ". A suggestion appears at 60 %, a strong indication at 80 %.";
    }
    const auto& x = problems[(size_t) hover.row];
    if (hover.button == 1)
        return "Apply a starting move on the sliders of this region (half of the measured deviation, at most 4 dB; undoable). " + x.suggestion;
    return x.explanation + "\n\n" + x.suggestion;
}

} // namespace zygote::eq::ui
