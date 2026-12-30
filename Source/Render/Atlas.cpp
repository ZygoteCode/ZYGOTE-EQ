#include "Render/Atlas.h"

#include "UI/Theme.h"

#include <atomic>
#include <cmath>

namespace zygote::eq::render
{
namespace
{
    struct Face
    {
        float height;
        bool bold;
    };
    constexpr Face kFaces[] { { 11.0f, false }, { 12.5f, false }, { 13.5f, false }, { 14.0f, true }, { 17.0f, true }, { 24.0f, true } };
    static_assert (std::size (kFaces) == (std::size_t) kNumFonts);

    juce::String characters()
    {
        juce::String s;
        for (juce::juce_wchar c = 32; c < 127; ++c)
            s << juce::String::charToString (c);
        // degree, plus-minus, middle dot, times, en dash, ellipsis, minus, infinity, arrows, sharp, bullets
        for (const juce::juce_wchar c : { 0xb0, 0xb1, 0xb7, 0xd7, 0x2013, 0x2026, 0x2212, 0x221e, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195, 0x25cf })
            s << juce::String::charToString (c);
        return s;
    }
} // namespace

float Atlas::heightOf (Font f) noexcept
{
    return kFaces[static_cast<int> (f)].height;
}

void Atlas::build (float newScale)
{
    scale = juce::jlimit (0.5f, 6.0f, newScale);
    const auto text = characters();

    // Measure, choose a square that holds everything, draw.
    for (size = 512; size <= 4096; size *= 2)
    {
        juce::Image image (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.setColour (juce::Colours::white);
        for (auto& m : glyphs)
            m.clear();
        const int lightSize = 128, profile = 128;
        int x = 2 + lightSize + 4, y = 2, row = 0; // lights and profile keep the top left corner
        const int blocked = 2 + lightSize + 12;
        bool fits = true;
        for (int f = 0; f < kNumFonts && fits; ++f)
        {
            const auto font = ui::font (kFaces[f].height * scale, kFaces[f].bold);
            const int ascent = (int) std::ceil (font.getAscent()), h = ascent + (int) std::ceil (font.getDescent()) + 2;
            g.setFont (font);
            for (auto t = text.getCharPointer(); ! t.isEmpty();)
            {
                const auto c = t.getAndAdvance();
                const auto one = juce::String::charToString (c);
                const float advance = juce::GlyphArrangement::getStringWidth (font, one);
                const int pad = 2, w = (int) std::ceil (advance) + 2 * pad + 2;
                if (x + w + 1 > size)
                {
                    y += row + 1;
                    row = 0;
                    x = y < blocked ? 2 + lightSize + 4 : 2;
                }
                if (y + h + 6 > size) // the white area keeps the last rows
                {
                    fits = false;
                    break;
                }
                g.drawSingleLineText (one, x + pad, y + ascent);
                Glyph glyph;
                const float inv = 1.0f / (float) size;
                glyph.u0 = (float) x * inv;
                glyph.v0 = (float) y * inv;
                glyph.u1 = (float) (x + w) * inv;
                glyph.v1 = (float) (y + h) * inv;
                glyph.x = (float) -pad / scale;
                glyph.y = (float) -ascent / scale;
                glyph.w = (float) w / scale;
                glyph.h = (float) h / scale;
                glyph.advance = advance / scale;
                glyphs[(std::size_t) f][(std::uint32_t) c] = glyph;
                x += w + 1;
                row = juce::jmax (row, h);
            }
        }
        if (! fits)
            continue;

        data.assign ((std::size_t) (size * size), 0);
        {
            const juce::Image::BitmapData bits (image, juce::Image::BitmapData::readOnly);
            for (int py = 0; py < size; ++py)
                for (int px = 0; px < size; ++px)
                    data[(std::size_t) (py * size + px)] = bits.getPixelColour (px, py).getAlpha();
        }
        // Round light: a Gaussian that ends at exactly 0.
        auto falloff = [] (double r) { return r >= 1.0 ? 0.0 : (std::exp (-4.5 * r * r) - std::exp (-4.5)) / (1.0 - std::exp (-4.5)); };
        for (int py = 0; py < lightSize; ++py)
            for (int px = 0; px < lightSize; ++px)
            {
                const double dx = (px + 0.5) / lightSize * 2.0 - 1.0, dy = (py + 0.5) / lightSize * 2.0 - 1.0;
                data[(std::size_t) ((py + 2) * size + px + 2)] = (std::uint8_t) std::lround (255.0 * falloff (std::sqrt (dx * dx + dy * dy)));
            }
        const float inv = 1.0f / (float) size;
        light = { 2.5f * inv, 2.5f * inv, (float) (lightSize - 1) * inv, (float) (lightSize - 1) * inv };
        // Profile of a glowing line and the white area, under the light.
        for (int py = 0; py < 3; ++py)
            for (int px = 0; px < profile; ++px)
                data[(std::size_t) ((lightSize + 4 + py) * size + px + 2)] = (std::uint8_t) std::lround (255.0 * falloff (std::abs ((px + 0.5) / profile * 2.0 - 1.0)));
        profileX = 2.5f * inv;
        profileW = (float) (profile - 1) * inv;
        profileY = ((float) lightSize + 5.5f) * inv;
        for (int py = 0; py < 3; ++py)
            for (int px = 0; px < 3; ++px)
                data[(std::size_t) (py * size + px)] = 0;
        const int whiteAt = size - 4;
        for (int py = 0; py < 4; ++py)
            for (int px = 0; px < 4; ++px)
                data[(std::size_t) ((whiteAt + py) * size + whiteAt + px)] = 255;
        white = ((float) whiteAt + 2.0f) * inv;
        static std::atomic<std::uint32_t> counter { 0 }; // every atlas of the process has its own number
        versionNumber = ++counter;
        return;
    }
    jassertfalse; // cannot happen at the scales accepted above
}

const Atlas::Glyph* Atlas::glyph (Font f, juce::juce_wchar c) const
{
    const auto& m = glyphs[(std::size_t) static_cast<int> (f)];
    const auto it = m.find ((std::uint32_t) c);
    return it != m.end() ? &it->second : nullptr;
}

float Atlas::width (Font f, const juce::String& s) const
{
    float w = 0.0f;
    for (auto t = s.getCharPointer(); ! t.isEmpty();)
        if (const auto* g = glyph (f, t.getAndAdvance()))
            w += g->advance;
    return w;
}

} // namespace zygote::eq::render
