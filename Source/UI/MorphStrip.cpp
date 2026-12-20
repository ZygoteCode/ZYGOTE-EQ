#include "UI/MorphStrip.h"

namespace zygote::eq::ui
{
MorphStrip::MorphStrip()
{
    setTooltip ("Morph: drag to blend the stored curves A, B and C (the slots themselves do not change; store a blend with "
                "COPY > Store). Double-click returns to the nearest slot.");
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

void MorphStrip::setState (double newPosition, bool isBlend, bool isMorphing)
{
    if (newPosition == position && isBlend == blend && isMorphing == morphing)
        return;
    position = newPosition;
    blend = isBlend;
    morphing = isMorphing;
    repaint();
}

float MorphStrip::xFor (double p) const
{
    return margin + (float) (juce::jlimit (0.0, 2.0, p) / 2.0) * ((float) getWidth() - 2.0f * margin);
}

double MorphStrip::positionFor (float x) const
{
    const float span = juce::jmax (1.0f, (float) getWidth() - 2.0f * margin);
    return juce::jlimit (0.0, 2.0, 2.0 * (double) (x - margin) / span);
}

void MorphStrip::paint (juce::Graphics& g)
{
    namespace c = colours;
    auto r = getLocalBounds().toFloat();
    const float cy = r.getCentreY();
    g.setColour (c::panelRaised);
    g.fillRoundedRectangle (juce::Rectangle<float> (xFor (0.0) - 4.0f, cy - 2.0f, xFor (2.0) - xFor (0.0) + 8.0f, 4.0f), 2.0f);
    for (int s = 0; s < 3; ++s)
    {
        g.setColour (c::panelEdge.brighter (0.4f));
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ xFor (s), cy }));
    }
    const bool show = blend || morphing || isMouseOverOrDragging();
    if (show)
    {
        const float x = xFor (position);
        g.setColour ((blend || morphing) ? c::selection : c::textMuted);
        g.fillRoundedRectangle (juce::Rectangle<float> (8.0f, juce::jmin (r.getHeight(), 9.0f)).withCentre ({ x, cy }), 2.5f);
    }
}

void MorphStrip::mouseDown (const juce::MouseEvent& e)
{
    dragging = true;
    if (onBegin)
        onBegin();
    if (onMove)
        onMove (positionFor (e.position.x));
}

void MorphStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging && onMove)
        onMove (positionFor (e.position.x));
}

void MorphStrip::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;
    dragging = false;
    if (onEnd)
        onEnd();
}

void MorphStrip::mouseDoubleClick (const juce::MouseEvent&)
{
    if (onBegin)
        onBegin();
    if (onMove)
        onMove (std::round (position));
    if (onEnd)
        onEnd();
}

} // namespace zygote::eq::ui
