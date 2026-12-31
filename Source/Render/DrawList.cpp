#include "Render/DrawList.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::render
{
namespace
{
    constexpr float kTau = 6.2831853f;

    int segmentsFor (float radius, float angle, float pixel)
    {
        const float physical = std::max (1.0f, radius / pixel);
        return std::clamp ((int) std::ceil (std::abs (angle) * std::sqrt (physical) * 1.6f), 3, 160);
    }
} // namespace

void DrawList::triangle (Pt a, Pt b, Pt c, Rgba ca, Rgba cb, Rgba cc, bool light)
{
    const auto i = solid (a.x, a.y, ca, light), j = solid (b.x, b.y, cb, light), k = solid (c.x, c.y, cc, light);
    tri (i, j, k);
}

void DrawList::rect (float x, float y, float w, float h, Rgba top, Rgba bottom, bool light)
{
    const auto a = solid (x, y, top, light), b = solid (x + w, y, top, light), c = solid (x + w, y + h, bottom, light), d = solid (x, y + h, bottom, light);
    quad (a, b, c, d);
}

void DrawList::rectSides (float x, float y, float w, float h, Rgba left, Rgba right, bool light)
{
    const auto a = solid (x, y, left, light), b = solid (x + w, y, right, light), c = solid (x + w, y + h, right, light), d = solid (x, y + h, left, light);
    quad (a, b, c, d);
}

void DrawList::convex (const std::vector<Pt>& outline, const Rgba* colours)
{
    // Inner polygon half a pixel inside, outer half a pixel outside with alpha 0.
    const int n = (int) outline.size();
    if (n < 3)
        return;
    Pt centre;
    for (const auto& p : outline)
    {
        centre.x += p.x / (float) n;
        centre.y += p.y / (float) n;
    }
    float cr = 0, cg = 0, cb = 0, ca = 0;
    for (int i = 0; i < n; ++i)
    {
        cr += colours[i].r / (float) n;
        cg += colours[i].g / (float) n;
        cb += colours[i].b / (float) n;
        ca += colours[i].a / (float) n;
    }
    const auto middle = solid (centre.x, centre.y, { cr, cg, cb, ca }, false);
    const auto first = (std::uint32_t) vertices.size();
    for (int i = 0; i < n; ++i)
    {
        const auto& a = outline[(std::size_t) ((i + n - 1) % n)];
        const auto& p = outline[(std::size_t) i];
        const auto& b = outline[(std::size_t) ((i + 1) % n)];
        float nx = b.y - a.y, ny = a.x - b.x; // outward for a clockwise outline on the screen
        const float len = std::max (1.0e-6f, std::sqrt (nx * nx + ny * ny));
        nx *= 0.5f * pixel / len;
        ny *= 0.5f * pixel / len;
        solid (p.x - nx, p.y - ny, colours[i], false);
        solid (p.x + nx, p.y + ny, colours[i].alpha (0.0f), false);
    }
    for (int i = 0; i < n; ++i)
    {
        const auto k = first + (std::uint32_t) (2 * i), next = first + (std::uint32_t) (2 * ((i + 1) % n));
        tri (middle, k, next);
        quad (k, k + 1, next + 1, next);
    }
}

void DrawList::roundedRect (float x, float y, float w, float h, float radius, Rgba top, Rgba bottom)
{
    radius = std::min ({ radius, 0.5f * w, 0.5f * h });
    scratch.clear();
    tint.clear();
    const int steps = std::max (2, segmentsFor (radius, 0.25f * kTau, pixel));
    // Where two corners meet in one point (half circles at the ends) it is one point: two would leave a sliver over its neighbours.
    const auto same = [this] (Pt a, Pt b) { return std::abs (a.x - b.x) + std::abs (a.y - b.y) < 0.01f * pixel; };
    auto corner = [&] (float cx, float cy, float from) {
        for (int i = 0; i <= steps; ++i)
        {
            const float a = from + 0.25f * kTau * (float) i / (float) steps;
            const Pt p { cx + radius * std::cos (a), cy + radius * std::sin (a) };
            if (! scratch.empty() && (same (scratch.back(), p) || same (scratch.front(), p)))
                continue;
            scratch.push_back (p);
            tint.push_back (top.mix (bottom, std::clamp ((p.y - y) / std::max (h, 1.0e-3f), 0.0f, 1.0f)));
        }
    };
    corner (x + w - radius, y + radius, -0.25f * kTau);
    corner (x + w - radius, y + h - radius, 0.0f);
    corner (x + radius, y + h - radius, 0.25f * kTau);
    corner (x + radius, y + radius, 0.5f * kTau);
    const auto outline = scratch;
    convex (outline, tint.data());
}

void DrawList::roundedFrame (float x, float y, float w, float h, float radius, float thickness, Rgba c)
{
    radius = std::min ({ radius, 0.5f * w, 0.5f * h });
    std::vector<Pt> p;
    const int steps = std::max (2, segmentsFor (radius, 0.25f * kTau, pixel));
    auto corner = [&] (float cx, float cy, float from) {
        for (int i = 0; i <= steps; ++i)
        {
            const float a = from + 0.25f * kTau * (float) i / (float) steps;
            const Pt q { cx + radius * std::cos (a), cy + radius * std::sin (a) };
            if (p.empty() || std::abs (p.back().x - q.x) + std::abs (p.back().y - q.y) > 0.01f * pixel)
                p.push_back (q);
        }
    };
    corner (x + w - radius, y + radius, -0.25f * kTau);
    corner (x + w - radius, y + h - radius, 0.0f);
    corner (x + radius, y + h - radius, 0.25f * kTau);
    corner (x + radius, y + radius, 0.5f * kTau);
    p.push_back (p.front());
    line (p.data(), (int) p.size(), thickness, &c, false);
}

void DrawList::normals (const Pt* p, int n, bool keepWidth)
{
    normal.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const Pt& a = p[std::max (0, i - 1)];
        const Pt& b = p[std::min (n - 1, i + 1)];
        float nx = a.y - b.y, ny = b.x - a.x;
        const float len = std::sqrt (nx * nx + ny * ny);
        if (len < 1.0e-6f)
        {
            normal[(std::size_t) i] = { 0.0f, 1.0f };
            continue;
        }
        nx /= len;
        ny /= len;
        // At a bend the ribbon keeps its width across both sides (limited, so a spike does not explode).
        if (keepWidth && i > 0 && i < n - 1)
        {
            const float sx = p[i + 1].x - p[i].x, sy = p[i + 1].y - p[i].y;
            const float sl = std::max (1.0e-6f, std::sqrt (sx * sx + sy * sy));
            const float cosine = std::abs ((-sy / sl) * nx + (sx / sl) * ny);
            const float k = 1.0f / std::max (0.45f, cosine);
            nx *= k;
            ny *= k;
        }
        normal[(std::size_t) i] = { nx, ny };
    }
}

void DrawList::line (const Pt* p, int n, float width, const Rgba* colours, bool perPoint, bool light)
{
    if (n < 2)
        return;
    normals (p, n, true);
    // Thinner than a pixel: one pixel wide and fainter.
    const float fade = std::min (1.0f, width / pixel);
    const float half = 0.5f * std::max (width, pixel);
    const float inner = std::max (0.0f, half - 0.5f * pixel), outer = half + 0.5f * pixel;
    const auto first = (std::uint32_t) vertices.size();
    for (int i = 0; i < n; ++i)
    {
        const auto c = (perPoint ? colours[i] : colours[0]).alpha (fade);
        const auto& m = normal[(std::size_t) i];
        solid (p[i].x + m.x * outer, p[i].y + m.y * outer, c.alpha (0.0f), light);
        solid (p[i].x + m.x * inner, p[i].y + m.y * inner, c, light);
        solid (p[i].x - m.x * inner, p[i].y - m.y * inner, c, light);
        solid (p[i].x - m.x * outer, p[i].y - m.y * outer, c.alpha (0.0f), light);
    }
    for (int i = 0; i < n - 1; ++i)
    {
        const auto k = first + (std::uint32_t) (4 * i);
        quad (k, k + 1, k + 5, k + 4);
        quad (k + 1, k + 2, k + 6, k + 5);
        quad (k + 2, k + 3, k + 7, k + 6);
    }
}

void DrawList::glow (const Pt* p, int n, float radius, const Rgba* colours, bool perPoint, bool upright)
{
    if (n < 2)
        return;
    if (upright)
        normal.assign ((std::size_t) n, { 0.0f, 1.0f });
    else
        normals (p, n, false);
    // On the inside of a bend tighter than the radius a ribbon would fold over itself and burn a star: there it narrows.
    reach.assign ((std::size_t) n, radius);
    if (! upright)
    {
        for (int i = 1; i + 1 < n; ++i)
        {
            const float ax = p[i].x - p[i - 1].x, ay = p[i].y - p[i - 1].y, bx = p[i + 1].x - p[i].x, by = p[i + 1].y - p[i].y;
            const float la = std::sqrt (ax * ax + ay * ay), lb = std::sqrt (bx * bx + by * by);
            if (la < 1.0e-4f || lb < 1.0e-4f)
                continue;
            const float turn = std::abs (std::atan2 (ax * by - ay * bx, ax * bx + ay * by));
            if (turn > 1.0e-4f)
                reach[(std::size_t) i] = std::min (radius, 0.85f * 0.5f * (la + lb) / turn);
        }
        auto spread = [&] (int i, int from) {
            const float dx = p[i].x - p[from].x, dy = p[i].y - p[from].y;
            reach[(std::size_t) i] = std::min (reach[(std::size_t) i], reach[(std::size_t) from] + 0.7f * std::sqrt (dx * dx + dy * dy));
        };
        for (int i = 1; i < n; ++i)
            spread (i, i - 1);
        for (int i = n - 1; --i >= 0;)
            spread (i, i + 1);
    }
    const auto first = (std::uint32_t) vertices.size();
    const float u0 = atlas.profileU (0.0f), u1 = atlas.profileU (1.0f), v = atlas.profileV();
    for (int i = 0; i < n; ++i)
    {
        const auto& c = perPoint ? colours[i] : colours[0];
        const auto& m = normal[(std::size_t) i];
        const float r = std::max (1.5f * pixel, reach[(std::size_t) i]);
        add (p[i].x + m.x * r, p[i].y + m.y * r, u0, v, c, true);
        add (p[i].x - m.x * r, p[i].y - m.y * r, u1, v, c, true);
    }
    for (int i = 0; i < n - 1; ++i)
    {
        const auto k = first + (std::uint32_t) (2 * i);
        quad (k, k + 1, k + 3, k + 2);
    }
}

void DrawList::dashes (const Pt* p, int n, float width, float on, float off, float phase, Rgba c)
{
    const float period = std::max (0.5f, on + off);
    float at = std::fmod (phase, period);
    if (at < 0.0f)
        at += period;
    std::vector<Pt> run;
    for (int i = 0; i + 1 < n; ++i)
    {
        const float dx = p[i + 1].x - p[i].x, dy = p[i + 1].y - p[i].y;
        const float len = std::sqrt (dx * dx + dy * dy);
        float done = 0.0f;
        while (done < len)
        {
            const bool visible = at < on;
            const float left = visible ? on - at : period - at, step = std::min (left, len - done);
            if (visible)
            {
                if (run.empty())
                    run.push_back ({ p[i].x + dx * done / len, p[i].y + dy * done / len });
                run.push_back ({ p[i].x + dx * (done + step) / len, p[i].y + dy * (done + step) / len });
            }
            at += step;
            done += step;
            if (at >= period - 1.0e-4f || (visible && at >= on - 1.0e-4f))
            {
                if (visible && run.size() > 1)
                    line (run.data(), (int) run.size(), width, &c, false);
                if (visible)
                    run.clear();
                if (at >= period - 1.0e-4f)
                    at = 0.0f;
                else
                    at = std::max (at, on);
            }
            if (step <= 0.0f)
                break;
        }
    }
    if (run.size() > 1)
        line (run.data(), (int) run.size(), width, &c, false);
}

void DrawList::between (const Pt* p, const float* otherY, int n, const Rgba* atCurve, const Rgba* atOther, bool light)
{
    if (n < 2)
        return;
    const auto first = (std::uint32_t) vertices.size();
    for (int i = 0; i < n; ++i)
    {
        solid (p[i].x, p[i].y, atCurve[i], light);
        solid (p[i].x, otherY[i], atOther[i], light);
    }
    for (int i = 0; i < n - 1; ++i)
    {
        const auto k = first + (std::uint32_t) (2 * i);
        quad (k, k + 1, k + 3, k + 2);
    }
}

void DrawList::disc (Pt c, float radius, Rgba innerColour, Rgba outerColour, bool light)
{
    const int n = segmentsFor (radius, kTau, pixel);
    const auto middle = solid (c.x, c.y, innerColour, light);
    const auto first = (std::uint32_t) vertices.size();
    const float ri = std::max (0.0f, radius - 0.5f * pixel), ro = radius + 0.5f * pixel;
    for (int i = 0; i < n; ++i)
    {
        const float a = kTau * (float) i / (float) n, x = std::cos (a), y = std::sin (a);
        solid (c.x + ri * x, c.y + ri * y, outerColour, light);
        solid (c.x + ro * x, c.y + ro * y, outerColour.alpha (0.0f), light);
    }
    for (int i = 0; i < n; ++i)
    {
        const auto k = first + (std::uint32_t) (2 * i), next = first + (std::uint32_t) (2 * ((i + 1) % n));
        tri (middle, k, next);
        quad (k, k + 1, next + 1, next);
    }
}

void DrawList::arc (Pt c, float radius, float thickness, float from, float to, Rgba colour, bool light)
{
    const int n = segmentsFor (radius, to - from, pixel);
    const float fade = std::min (1.0f, thickness / pixel);
    const float half = 0.5f * std::max (thickness, pixel);
    const float r[4] { radius - half - 0.5f * pixel, radius - half + 0.5f * pixel, radius + half - 0.5f * pixel, radius + half + 0.5f * pixel };
    const auto cc = colour.alpha (fade);
    const auto first = (std::uint32_t) vertices.size();
    for (int i = 0; i <= n; ++i)
    {
        const float a = from + (to - from) * (float) i / (float) n, x = std::cos (a), y = std::sin (a);
        solid (c.x + r[0] * x, c.y + r[0] * y, cc.alpha (0.0f), light);
        solid (c.x + r[1] * x, c.y + r[1] * y, cc, light);
        solid (c.x + r[2] * x, c.y + r[2] * y, cc, light);
        solid (c.x + r[3] * x, c.y + r[3] * y, cc.alpha (0.0f), light);
    }
    for (int i = 0; i < n; ++i)
    {
        const auto k = first + (std::uint32_t) (4 * i);
        quad (k, k + 1, k + 5, k + 4);
        quad (k + 1, k + 2, k + 6, k + 5);
        quad (k + 2, k + 3, k + 7, k + 6);
    }
}

void DrawList::sector (Pt c, float innerRadius, float outerRadius, float from, float to, Rgba colour)
{
    arc (c, 0.5f * (innerRadius + outerRadius), outerRadius - innerRadius, from, to, colour);
}

void DrawList::softLight (Pt c, float radius, Rgba colour)
{
    const auto t = atlas.lightArea();
    const auto a = add (c.x - radius, c.y - radius, t.getX(), t.getY(), colour, true), b = add (c.x + radius, c.y - radius, t.getRight(), t.getY(), colour, true),
               d = add (c.x + radius, c.y + radius, t.getRight(), t.getBottom(), colour, true), e = add (c.x - radius, c.y + radius, t.getX(), t.getBottom(), colour, true);
    quad (a, b, d, e);
}

float DrawList::text (Font f, const juce::String& s, float x, float baseline, Rgba colour, Align align)
{
    const float w = atlas.width (f, s);
    if (align == Align::Centre)
        x -= 0.5f * w;
    else if (align == Align::Right)
        x -= w;
    // Whole physical pixels: the glyphs were drawn on that grid.
    auto snap = [this] (float v) { return std::round (v / pixel) * pixel; };
    float pen = snap (x);
    const float base = snap (baseline);
    for (auto t = s.getCharPointer(); ! t.isEmpty();)
    {
        const auto* g = atlas.glyph (f, t.getAndAdvance());
        if (g == nullptr)
            continue;
        const float gx = snap (pen) + g->x, gy = base + g->y;
        const auto a = add (gx, gy, g->u0, g->v0, colour, false), b = add (gx + g->w, gy, g->u1, g->v0, colour, false),
                   c = add (gx + g->w, gy + g->h, g->u1, g->v1, colour, false), d = add (gx, gy + g->h, g->u0, g->v1, colour, false);
        quad (a, b, c, d);
        pen += g->advance;
    }
    return w;
}

} // namespace zygote::eq::render
