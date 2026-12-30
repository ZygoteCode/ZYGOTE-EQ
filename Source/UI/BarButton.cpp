#include "UI/BarButton.h"

namespace zygote::eq::ui
{
namespace
{
    constexpr float kTextHeight = 13.5f;
    float widthOf (const juce::String& t, bool bold) { return t.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font (kTextHeight, bold), t); }
} // namespace

BarButton::BarButton (juce::String name, Icon i) : text (i == Icon::None ? name : juce::String()), icon (i)
{
    setTitle (name);
    setName (name);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void BarButton::setText (const juce::String& t)
{
    if (t == text)
        return;
    text = t;
    setTitle (t.isNotEmpty() ? t : getName());
    repaint();
}

void BarButton::setValue (const juce::String& v)
{
    if (v == value)
        return;
    value = v;
    repaint();
}

void BarButton::setIcon (Icon i)
{
    if (i == icon)
        return;
    icon = i;
    repaint();
}

void BarButton::setOn (bool b)
{
    if (b == on)
        return;
    on = b;
    repaint();
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
}

int BarButton::idealWidth() const
{
    float w = 18.0f + widthOf (text, bold);
    if (value.isNotEmpty())
        w += widthOf (value, true) + (text.isNotEmpty() ? 6.0f : 0.0f);
    if (icon != Icon::None)
        w += 14.0f;
    if (hasMenu)
        w += 11.0f;
    return juce::roundToInt (std::ceil (w));
}

void BarButton::drawIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) const
{
    const auto m = r.getCentre();
    juce::Path p;
    const juce::PathStrokeType line (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (c);
    switch (icon)
    {
        case Icon::Undo:
        case Icon::Redo:
        {
            const float s = icon == Icon::Undo ? -1.0f : 1.0f;
            p.startNewSubPath (m.x - s * 5.0f, m.y + 4.0f);
            p.cubicTo (m.x - s * 5.5f, m.y - 3.5f, m.x + s * 1.0f, m.y - 3.5f, m.x + s * 5.0f, m.y - 1.0f);
            p.startNewSubPath (m.x + s * 5.6f, m.y - 5.0f);
            p.lineTo (m.x + s * 5.2f, m.y - 0.8f);
            p.lineTo (m.x + s * 1.0f, m.y - 0.6f);
            g.strokePath (p, line);
            break;
        }
        case Icon::Previous:
        case Icon::Next:
        {
            const float s = icon == Icon::Previous ? -1.0f : 1.0f;
            p.startNewSubPath (m.x - s * 2.2f, m.y - 4.4f);
            p.lineTo (m.x + s * 2.2f, m.y);
            p.lineTo (m.x - s * 2.2f, m.y + 4.4f);
            g.strokePath (p, line);
            break;
        }
        case Icon::Menu:
            for (int i = -1; i <= 1; ++i)
                g.fillRoundedRectangle (m.x - 6.0f, m.y + 4.2f * (float) i - 0.8f, 12.0f, 1.6f, 0.8f);
            break;
        case Icon::More:
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (m.x + 4.6f * (float) i - 1.3f, m.y - 1.3f, 2.6f, 2.6f);
            break;
        case Icon::Power:
            p.addCentredArc (m.x, m.y + 0.5f, 5.2f, 5.2f, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
            p.startNewSubPath (m.x, m.y - 6.0f);
            p.lineTo (m.x, m.y - 0.4f);
            g.strokePath (p, line);
            break;
        case Icon::Star:
        case Icon::StarFull:
            p.addStar (m, 5, 2.8f, 6.4f);
            if (icon == Icon::StarFull)
                g.fillPath (p);
            else
                g.strokePath (p, juce::PathStrokeType (1.3f));
            break;
        case Icon::Save:
            p.startNewSubPath (m.x, m.y - 6.0f);
            p.lineTo (m.x, m.y + 1.6f);
            p.startNewSubPath (m.x - 3.2f, m.y - 1.4f);
            p.lineTo (m.x, m.y + 1.8f);
            p.lineTo (m.x + 3.2f, m.y - 1.4f);
            p.startNewSubPath (m.x - 5.6f, m.y + 2.0f);
            p.lineTo (m.x - 5.6f, m.y + 5.4f);
            p.lineTo (m.x + 5.6f, m.y + 5.4f);
            p.lineTo (m.x + 5.6f, m.y + 2.0f);
            g.strokePath (p, line);
            break;
        case Icon::Grow:
            for (const float s : { -1.0f, 1.0f })
            {
                p.startNewSubPath (m.x + s * 1.4f, m.y - s * 1.4f);
                p.lineTo (m.x + s * 5.2f, m.y - s * 5.2f);
                p.startNewSubPath (m.x + s * 1.6f, m.y - s * 5.2f);
                p.lineTo (m.x + s * 5.2f, m.y - s * 5.2f);
                p.lineTo (m.x + s * 5.2f, m.y - s * 1.6f);
            }
            g.strokePath (p, line);
            break;
        case Icon::None: break;
    }
}

void BarButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f, 3.0f);
    const bool over = isMouseOverOrDragging() && isEnabled();
    const auto tint = colours::accent;
    if (on)
    {
        g.setColour (tint.withAlpha (over ? 0.26f : 0.17f));
        g.fillRoundedRectangle (r, 7.0f);
    }
    else if (over)
    {
        g.setColour (juce::Colours::white.withAlpha (0.085f));
        g.fillRoundedRectangle (r, 7.0f);
    }
    const float a = isEnabled() ? 1.0f : 0.32f;
    const auto ink = (on ? tint.brighter (0.55f) : juce::Colour (0xffc4cede)).withMultipliedAlpha ((over || on ? 1.0f : 0.82f) * a);
    const auto bright = juce::Colours::white.withAlpha (0.96f * a);
    const float textWidth = widthOf (text, bold), valueWidth = widthOf (value, true), gap = text.isNotEmpty() && value.isNotEmpty() ? 6.0f : 0.0f;
    const float iconWidth = icon != Icon::None ? 14.0f : 0.0f, arrow = hasMenu ? 11.0f : 0.0f;
    const float total = iconWidth + textWidth + gap + valueWidth + arrow;
    float x = centred ? r.getCentreX() - 0.5f * std::min (total, r.getWidth() - 8.0f) : r.getX() + 9.0f;
    if (icon != Icon::None)
    {
        drawIcon (g, { x, r.getY(), 14.0f, r.getHeight() }, icon == Icon::StarFull ? colours::selection.withMultipliedAlpha (a) : ink);
        x += iconWidth;
    }
    const float right = r.getRight() - 4.0f - arrow;
    auto draw = [&] (const juce::String& t, bool heavy, juce::Colour c, float w) {
        if (t.isEmpty() || right - x < 4.0f)
            return;
        g.setColour (c);
        g.setFont (font (kTextHeight, heavy));
        g.drawText (t, juce::Rectangle<float> (x, r.getY(), std::min (w + 2.0f, right - x), r.getHeight()), juce::Justification::centredLeft, true);
        x += w;
    };
    draw (text, bold, bold ? bright : ink, textWidth);
    x += gap;
    draw (value, true, bright, valueWidth);
    if (hasMenu)
    {
        const float ax = std::min (x + 6.0f, r.getRight() - 9.0f), ay = r.getCentreY() + 0.6f;
        juce::Path p;
        p.startNewSubPath (ax, ay - 1.4f);
        p.lineTo (ax + 3.0f, ay + 1.6f);
        p.lineTo (ax + 6.0f, ay - 1.4f);
        g.setColour (ink.withMultipliedAlpha (0.6f));
        g.strokePath (p, juce::PathStrokeType (1.3f));
    }
}

void BarButton::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    lastY = e.position.y;
    if (! isEnabled())
        return;
    if (e.mods.isPopupMenu())
    {
        dragged = true;
        if (onRightClick)
            onRightClick();
        else if (onClick)
            onClick();
        return;
    }
    repaint();
}

void BarButton::mouseDrag (const juce::MouseEvent& e)
{
    if (! isEnabled() || ! onStep || e.mods.isPopupMenu())
        return;
    if (! dragged && std::abs (e.getDistanceFromDragStartY()) < 4)
        return;
    dragged = true;
    onStep ((lastY - e.position.y) / 5.0, e.mods.isShiftDown());
    lastY = e.position.y;
}

void BarButton::mouseUp (const juce::MouseEvent& e)
{
    repaint();
    if (! isEnabled())
        return;
    if (dragged)
    {
        if (onStepsDone && onStep && ! e.mods.isPopupMenu())
            onStepsDone();
        return;
    }
    if (contains (e.getPosition()) && onClick && e.getNumberOfClicks() < 2)
        onClick();
}

void BarButton::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! isEnabled() || e.mods.isPopupMenu())
        return;
    if (onReset)
        onReset();
    else if (onClick)
        onClick();
}

void BarButton::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! isEnabled() || ! onStep)
    {
        Component::mouseWheelMove (e, w);
        return;
    }
    const float d = std::abs (w.deltaY) >= std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    onStep ((w.isReversed ? -d : d) / (60.0 / 256.0), e.mods.isShiftDown());
    if (onStepsDone)
        onStepsDone();
}

std::unique_ptr<juce::AccessibilityHandler> BarButton::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button,
                                                         juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] {
                                                             if (isEnabled() && onClick)
                                                                 onClick();
                                                         }));
}

} // namespace zygote::eq::ui
