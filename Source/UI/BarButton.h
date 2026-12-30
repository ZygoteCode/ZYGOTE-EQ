#pragma once

#include "UI/Theme.h"

#include <functional>

namespace zygote::eq::ui
{
/** A quiet word on the bars above and below the graph: click for a switch or a menu, wheel or a vertical drag for
    a value, double-click for its usual value. It has no frame until the mouse is on it. */
class BarButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Icon
    {
        None,
        Undo,
        Redo,
        Previous,
        Next,
        Menu,
        Power,
        Star,
        StarFull,
        More,
        Save,
        Grow
    };

    explicit BarButton (juce::String name, Icon icon = Icon::None);

    void setText (const juce::String& t);
    /** A value shown brighter after the text. */
    void setValue (const juce::String& v);
    void setIcon (Icon i);
    void setOn (bool on);
    [[nodiscard]] bool isOn() const noexcept { return on; }
    /** Shows the little arrow of a menu. */
    void setHasMenu (bool b) { hasMenu = b; }
    void setCentred (bool b) { centred = b; }
    void setBold (bool b) { bold = b; }
    [[nodiscard]] const juce::String& getText() const noexcept { return text; }
    [[nodiscard]] const juce::String& getValue() const noexcept { return value; }
    [[nodiscard]] int idealWidth() const;

    std::function<void()> onClick, onRightClick, onReset;
    /** Steps of the wheel or of a drag; fine with Shift. */
    std::function<void (double steps, bool fine)> onStep;
    /** A drag or a wheel movement has ended. */
    std::function<void()> onStepsDone;

    void paint (juce::Graphics& g) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    void enablementChanged() override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void drawIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) const;

    juce::String text, value;
    Icon icon;
    bool on = false, hasMenu = false, centred = true, bold = false, dragged = false;
    float lastY = 0.0f;
};

} // namespace zygote::eq::ui
