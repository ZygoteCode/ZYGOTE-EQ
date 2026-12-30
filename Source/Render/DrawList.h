#pragma once

#include "Render/Atlas.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::eq::render
{
/** Straight (not premultiplied) colour, display values; may exceed 1 for lights that bloom. */
struct Rgba
{
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;

    [[nodiscard]] Rgba alpha (float k) const noexcept { return { r, g, b, a * k }; }
    [[nodiscard]] Rgba bright (float k) const noexcept { return { r * k, g * k, b * k, a }; }
    [[nodiscard]] Rgba mix (Rgba o, float t) const noexcept { return { r + t * (o.r - r), g + t * (o.g - g), b + t * (o.b - b), a + t * (o.a - a) }; }
    [[nodiscard]] static Rgba of (juce::Colour c, float a = 1.0f) noexcept
    {
        return { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), c.getFloatAlpha() * a };
    }
};

/** Premultiplied colour over kColourRange in 16 bits. alpha 0 with colour: light that adds. */
struct Vertex
{
    float x, y, u, v;
    std::uint16_t r, g, b, a;
};

struct Pt
{
    float x = 0.0f, y = 0.0f;
};

/** Triangles for one layer of a frame. Everything the graph shows (lines, fills, lights, text) becomes
    triangles with one texture and one blend mode, colour + (1 - alpha) * destination: a light has alpha 0
    and adds, a paint covers. The same list feeds the graphics card and the software renderer.

    Coordinates are logical pixels; edges are softened over one physical pixel. */
class DrawList
{
public:
    static constexpr float kColourRange = 4.0f;

    explicit DrawList (const Atlas& atlasToUse) : atlas (atlasToUse) {}

    void clear() noexcept
    {
        vertices.clear();
        indices.clear();
    }
    /** Physical pixels per logical pixel. */
    void setScale (float s) noexcept { pixel = 1.0f / (s > 0.0f ? s : 1.0f); }
    [[nodiscard]] float onePixel() const noexcept { return pixel; }

    [[nodiscard]] const std::vector<Vertex>& getVertices() const noexcept { return vertices; }
    [[nodiscard]] const std::vector<std::uint32_t>& getIndices() const noexcept { return indices; }
    [[nodiscard]] const Atlas& getAtlas() const noexcept { return atlas; }

    /** light = true: the colour is added instead of painted. */
    void triangle (Pt a, Pt b, Pt c, Rgba ca, Rgba cb, Rgba cc, bool light = false);
    void rect (float x, float y, float w, float h, Rgba top, Rgba bottom, bool light = false);
    void rect (float x, float y, float w, float h, Rgba c) { rect (x, y, w, h, c, c); }
    void rectSides (float x, float y, float w, float h, Rgba left, Rgba right, bool light = false);
    void roundedRect (float x, float y, float w, float h, float radius, Rgba top, Rgba bottom);
    void roundedFrame (float x, float y, float w, float h, float radius, float thickness, Rgba c);

    /** A line through n points. colours: one per point, or one for all (perPoint = false). */
    void line (const Pt* p, int n, float width, const Rgba* colours, bool perPoint, bool light = false);
    void line (Pt a, Pt b, float width, Rgba c, bool light = false)
    {
        const Pt p[2] { a, b };
        line (p, 2, width, &c, false, light);
    }
    /** A soft band of light (Gaussian profile) around a line. upright: it spreads up and down only, so the teeth of
        a jagged curve do not overlap themselves. */
    void glow (const Pt* p, int n, float radius, const Rgba* colours, bool perPoint, bool upright = false);
    void dashes (const Pt* p, int n, float width, float on, float off, float phase, Rgba c);
    /** Fill between a curve and another one with the same x values. */
    void between (const Pt* p, const float* otherY, int n, const Rgba* atCurve, const Rgba* atOther, bool light = false);

    void disc (Pt c, float radius, Rgba inner, Rgba outer, bool light = false);
    void disc (Pt c, float radius, Rgba colour) { disc (c, radius, colour, colour); }
    void ring (Pt c, float radius, float thickness, Rgba colour, bool light = false) { arc (c, radius, thickness, 0.0f, 6.2831853f, colour, light); }
    /** Angles in radians, 0 = right, clockwise on the screen. */
    void arc (Pt c, float radius, float thickness, float from, float to, Rgba colour, bool light = false);
    /** A ring sector between two radii. */
    void sector (Pt c, float inner, float outer, float from, float to, Rgba colour);
    /** A round light with a Gaussian falloff. */
    void softLight (Pt c, float radius, Rgba colour);

    enum class Align
    {
        Left,
        Centre,
        Right
    };
    /** Text on a baseline; returns its width. */
    float text (Font f, const juce::String& s, float x, float baseline, Rgba colour, Align align = Align::Left);
    [[nodiscard]] float textWidth (Font f, const juce::String& s) const { return atlas.width (f, s); }

private:
    std::uint32_t add (float x, float y, float u, float v, Rgba c, bool light)
    {
        const float k = c.a * (65535.0f / kColourRange);
        auto pack = [] (float value) { return (std::uint16_t) (value < 0.0f ? 0.0f : (value > 65535.0f ? 65535.0f : value + 0.5f)); };
        vertices.push_back ({ x, y, u, v, pack (c.r * k), pack (c.g * k), pack (c.b * k), light ? (std::uint16_t) 0 : pack (k) });
        return (std::uint32_t) vertices.size() - 1;
    }
    std::uint32_t solid (float x, float y, Rgba c, bool light) { return add (x, y, atlas.whiteU(), atlas.whiteV(), c, light); }
    void tri (std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        indices.push_back (a);
        indices.push_back (b);
        indices.push_back (c);
    }
    void quad (std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
    {
        tri (a, b, c);
        tri (a, c, d);
    }
    void normals (const Pt* p, int n, bool keepWidth);
    void convex (const std::vector<Pt>& outline, const Rgba* colours); // filled polygon with a soft edge

    const Atlas& atlas;
    float pixel = 1.0f;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Pt> scratch, normal;
    std::vector<Rgba> tint;
    std::vector<float> reach;
};

} // namespace zygote::eq::render
