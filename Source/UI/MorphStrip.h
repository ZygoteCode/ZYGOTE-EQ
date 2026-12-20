#pragma once

#include "UI/Theme.h"

#include <functional>

namespace zygote::eq::ui
{
/** Thin morph track under the A / B / C buttons: its ticks sit under the button centres, the thumb
    shows the morph position. Dragging morphs between the stored curves (the slots do not change);
    double-click returns to the nearest slot. */
class MorphStrip final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MorphStrip();

    /** Distance from the edges to the first and last tick (half a slot button). */
    void setMargin (float m) { margin = m; repaint(); }
    void setState (double position, bool blend, bool morphing);

    std::function<void()> onBegin, onEnd;
    std::function<void (double position)> onMove;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    float xFor (double position) const;
    double positionFor (float x) const;

    double position = 0.0;
    bool blend = false, morphing = false, dragging = false;
    float margin = 17.0f;
};

} // namespace zygote::eq::ui
