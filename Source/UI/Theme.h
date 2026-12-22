#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace zygote::eq::ui
{
/** Visual identity shared with ZYGOTE COMP: dark graphite, restrained metal, one accent colour per
    role. Text colours keep at least ~7:1 contrast against the panels (WCAG AAA for body text). */
namespace colours
{
    // Mutable so the palette can change at run time (applyPalette); read them at paint time.
    inline juce::Colour background   { 0xff15171b };
    inline juce::Colour panel        { 0xff1d2026 };
    inline juce::Colour panelRaised  { 0xff252930 };
    inline juce::Colour panelEdge    { 0xff32373f };
    inline juce::Colour metalLight   { 0xffc9ced6 };
    inline juce::Colour metalDark    { 0xff4a5059 };
    inline juce::Colour textPrimary  { 0xffe8eaee };
    inline juce::Colour textSecondary{ 0xffa3aab5 };
    inline juce::Colour textMuted    { 0xff6f7782 };
    inline juce::Colour accent       { 0xff62c6e4 }; // ZYGOTE family accent
    inline juce::Colour response     { 0xff62c6e4 }; // actual DSP response
    inline juce::Colour target       { 0xfff0aa3c }; // slider target curve
    inline juce::Colour bandCurve    { 0xffad86f5 }; // individual band responses
    inline juce::Colour difference   { 0xffe8615a }; // target - actual
    inline juce::Colour passFilter   { 0xff5fd394 }; // high / low pass
    inline juce::Colour spectrumPre  { 0xff6f7782 };
    inline juce::Colour spectrumPost { 0xffc9ced6 };
    inline juce::Colour selection    { 0xfff2d65e };
    inline juce::Colour meterLow     { 0xff4fbf8a };
    inline juce::Colour meterMid     { 0xffe2c24f };
    inline juce::Colour meterHigh    { 0xffe8615a };
    inline juce::Colour dynamic      { 0xfff08a4b }; // dynamic faders
    inline juce::Colour adaptive     { 0xff4fd1c5 }; // adaptive bands
} // namespace colours

/** Colour palettes. ColourBlindSafe uses the Okabe-Ito set (sky blue, orange, reddish purple, vermillion,
    bluish green, yellow, blue): the roles stay apart for protanopia, deuteranopia and tritanopia, and
    meters go blue / orange / vermillion instead of green / yellow / red. */
enum class Palette
{
    Standard,
    ColourBlindSafe
};

inline Palette& currentPalette() noexcept
{
    static Palette p = Palette::Standard;
    return p;
}

inline void applyPalette (Palette p) noexcept
{
    namespace c = colours;
    currentPalette() = p;
    const bool safe = p == Palette::ColourBlindSafe;
    c::accent = c::response = juce::Colour (safe ? 0xff56b4e9 : 0xff62c6e4);
    c::target = juce::Colour (safe ? 0xffe69f00 : 0xfff0aa3c);
    c::bandCurve = juce::Colour (safe ? 0xffcc79a7 : 0xffad86f5);
    c::difference = juce::Colour (safe ? 0xffd55e00 : 0xffe8615a);
    c::passFilter = juce::Colour (safe ? 0xff009e73 : 0xff5fd394);
    c::selection = juce::Colour (safe ? 0xfff0e442 : 0xfff2d65e);
    c::meterLow = juce::Colour (safe ? 0xff0072b2 : 0xff4fbf8a);
    c::meterMid = juce::Colour (safe ? 0xffe69f00 : 0xffe2c24f);
    c::meterHigh = juce::Colour (safe ? 0xffd55e00 : 0xffe8615a);
    c::dynamic = juce::Colour (safe ? 0xffcc79a7 : 0xfff08a4b);
    c::adaptive = juce::Colour (safe ? 0xff009e73 : 0xff4fd1c5);
}

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions ("Segoe UI", height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font displayFont (float height)
{
    return juce::Font (juce::FontOptions ("Segoe UI Semibold", height, juce::Font::plain)).withExtraKerningFactor (0.06f);
}

/** Draws a recessed panel with a soft top highlight. */
inline void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, float corner = 8.0f)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, corner);
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.035f), r.getX(), r.getY(),
                                juce::Colours::transparentWhite, r.getX(), r.getY() + r.getHeight() * 0.35f, false);
    g.setGradientFill (sheen);
    g.fillRoundedRectangle (r, corner);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

inline float gainToDb (float g) { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

} // namespace zygote::eq::ui
