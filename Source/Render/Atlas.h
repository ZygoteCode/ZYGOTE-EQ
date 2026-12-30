#pragma once

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace zygote::eq::render
{
/** The text sizes of the graph. */
enum class Font : int
{
    Tiny = 0, // axis labels
    Small,    // labels, hints
    Body,     // values
    Strong,   // values of the selected band
    Title,    // titles in the wheel and the help
    Large,    // the big read-out while dragging
    Count
};
inline constexpr int kNumFonts = static_cast<int> (Font::Count);

/** One single-channel texture with everything the draw list samples: a white area (solid shapes), a Gaussian
    profile (glowing lines), a round Gaussian (lights) and the glyphs of every font, drawn at the exact
    physical size, so text stays crisp at any display scale. Built on the message thread. */
class Atlas
{
public:
    /** scale: physical pixels per logical pixel. */
    void build (float scale);
    [[nodiscard]] float builtFor() const noexcept { return scale; }
    [[nodiscard]] std::uint32_t version() const noexcept { return versionNumber; }

    [[nodiscard]] int width() const noexcept { return size; }
    [[nodiscard]] int height() const noexcept { return size; }
    [[nodiscard]] const std::vector<std::uint8_t>& pixels() const noexcept { return data; }

    [[nodiscard]] float whiteU() const noexcept { return white; }
    [[nodiscard]] float whiteV() const noexcept { return white; }
    /** Profile across a glowing line: t = 0 at one edge, 0.5 in the middle, 1 at the other. */
    [[nodiscard]] float profileU (float t) const noexcept { return profileX + t * profileW; }
    [[nodiscard]] float profileV() const noexcept { return profileY; }
    [[nodiscard]] juce::Rectangle<float> lightArea() const noexcept { return light; }

    struct Glyph
    {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f; // texture coordinates
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;     // logical box relative to the pen and the baseline
        float advance = 0.0f;
    };
    [[nodiscard]] const Glyph* glyph (Font f, juce::juce_wchar c) const;
    [[nodiscard]] float width (Font f, const juce::String& s) const;
    [[nodiscard]] static float heightOf (Font f) noexcept;

private:
    float scale = 0.0f;
    std::uint32_t versionNumber = 0;
    int size = 0;
    std::vector<std::uint8_t> data;
    float white = 0.0f, profileX = 0.0f, profileY = 0.0f, profileW = 0.0f;
    juce::Rectangle<float> light;
    std::array<std::unordered_map<std::uint32_t, Glyph>, (std::size_t) kNumFonts> glyphs;
};

} // namespace zygote::eq::render
