#pragma once

#include "UI/Theme.h"

#include <functional>
#include <vector>

namespace zygote::eq::ui
{
/** Analysis panel: resonance candidates (with the five confidence sub-scores) and the spectral
    problem finder's findings (with measured deviation, explanation and suggestion). Every row can
    be auditioned; a resonance can become an adaptive band, a finding can be applied as a starting
    move on the sliders. Nothing is applied without a click. */
class AnalysisPanel final : public juce::Component, public juce::TooltipClient
{
public:
    struct Resonance
    {
        double frequency = 0.0, q = 0.0, confidence = 0.0, cutDb = 0.0, prominenceDb = 0.0;
        double sProm = 0.0, sPers = 0.0, sStab = 0.0, sHarm = 0.0, sCross = 0.0;
        bool qLowerBound = false;
        bool fromPartials = false;
    };

    struct Problem
    {
        juce::String title, explanation, suggestion;
        double lowHz = 0.0, highHz = 0.0, centreHz = 0.0, deviationDb = 0.0, confidence = 0.0;
        int kind = 0;
    };

    AnalysisPanel();

    void setResonances (std::vector<Resonance> r);
    void setProblems (std::vector<Problem> p, double analysedSeconds);
    void setAnalysisState (bool resonances, bool problems);
    void setListening (int column, int row); // -1 = none

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    std::function<void (bool resonances, bool problems)> onAnalysisToggled;
    std::function<void()> onReset;
    /** Audition request: on = false stops. */
    std::function<void (bool on, double frequencyHz, double q)> onListen;
    std::function<void (const Resonance&)> onUseResonance;
    std::function<void (const Problem&)> onApplyProblem;

private:
    struct Hit
    {
        int column = -1, row = -1, button = -1; // button: 0 = listen, 1 = use / apply, -1 = row body
    };
    Hit hitTest (juce::Point<int> p) const;
    juce::Rectangle<int> rowArea (int column, int row) const;
    juce::Rectangle<int> buttonArea (int column, int row, int button) const;

    juce::ToggleButton resonanceToggle { "ANALYSE RESONANCES" }, problemToggle { "FIND PROBLEMS" };
    juce::TextButton resetButton { "RESET" };
    std::vector<Resonance> resonances;
    std::vector<Problem> problems;
    double seconds = 0.0;
    juce::Rectangle<int> columns[2];
    Hit hover;
    int listenColumn = -1, listenRow = -1;
};

} // namespace zygote::eq::ui
