#include "Render/SoftwareRenderer.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace zygote::eq::render
{
namespace
{
    struct Rgb
    {
        float r, g, b;
    };

    /** Bilinear sample of an rgb image, coordinates in its pixels (centres at .5), clamped at the edges. */
    Rgb sample (const std::vector<float>& rgb, int w, int h, float x, float y) noexcept
    {
        x = std::clamp (x - 0.5f, 0.0f, (float) (w - 1));
        y = std::clamp (y - 0.5f, 0.0f, (float) (h - 1));
        const int x0 = (int) x, y0 = (int) y, x1 = std::min (x0 + 1, w - 1), y1 = std::min (y0 + 1, h - 1);
        const float fx = x - (float) x0, fy = y - (float) y0;
        const float* a = rgb.data() + 3 * (y0 * w + x0);
        const float* b = rgb.data() + 3 * (y0 * w + x1);
        const float* c = rgb.data() + 3 * (y1 * w + x0);
        const float* d = rgb.data() + 3 * (y1 * w + x1);
        const float wa = (1.0f - fx) * (1.0f - fy), wb = fx * (1.0f - fy), wc = (1.0f - fx) * fy, wd = fx * fy;
        return { wa * a[0] + wb * b[0] + wc * c[0] + wd * d[0], wa * a[1] + wb * b[1] + wc * c[1] + wd * d[1],
                 wa * a[2] + wb * b[2] + wc * c[2] + wd * d[2] };
    }

    float smooth (float x, float lo, float hi) noexcept
    {
        const float t = std::clamp ((x - lo) / (hi - lo), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    float shoulder (float c) noexcept { return c <= 0.8f ? c : 0.8f + 0.2f * std::tanh ((c - 0.8f) / 0.2f); }
} // namespace

template <typename Work>
void SoftwareRenderer::rows (int count, Work&& work) const
{
    const int parts = std::clamp (threads, 1, std::max (1, count / 16));
    std::vector<std::thread> helpers;
    for (int i = 1; i < parts; ++i)
        helpers.emplace_back ([&work, i, parts, count] { work (count * i / parts, count * (i + 1) / parts); });
    work (0, count / parts);
    for (auto& t : helpers)
        t.join();
}

void SoftwareRenderer::raster (const DrawList& list, float scale, bool glass, float glassTint)
{
    if (! list.getIndices().empty())
        rows (h, [&] (int top, int bottom) { rasterRows (list, scale, glass, glassTint, top, bottom); });
}

void SoftwareRenderer::rasterRows (const DrawList& list, float scale, bool glass, float glassTint, int top, int bottom)
{
    const auto& atlas = list.getAtlas();
    const int size = atlas.width();
    const auto& texels = atlas.pixels();
    if (texels.empty())
        return;
    auto texel = [&] (float u, float v) {
        const float x = std::clamp (u * (float) size - 0.5f, 0.0f, (float) size - 1.001f), y = std::clamp (v * (float) size - 0.5f, 0.0f, (float) size - 1.001f);
        const int x0 = (int) x, y0 = (int) y;
        const float fx = x - (float) x0, fy = y - (float) y0;
        const std::uint8_t* p = texels.data() + y0 * size + x0;
        const std::uint8_t* q = p + (y0 + 1 < size ? size : 0);
        const int right = x0 + 1 < size ? 1 : 0;
        return ((1.0f - fy) * ((1.0f - fx) * p[0] + fx * p[right]) + fy * ((1.0f - fx) * q[0] + fx * q[right])) * (1.0f / 255.0f);
    };
    const auto& v = list.getVertices();
    const auto& index = list.getIndices();
    const float white = atlas.whiteU();
    constexpr float unpack = DrawList::kColourRange / 65535.0f;
    const Level* blur = glass && levels.size() > 2 ? &levels[2] : nullptr; // as blurred as in GlRenderer
    for (std::size_t t = 0; t + 2 < index.size(); t += 3)
    {
        const Vertex* p[3] { &v[index[t]], &v[index[t + 1]], &v[index[t + 2]] };
        // 28.4 fixed point, top-left rule: triangles that share an edge never cover a pixel twice.
        std::int64_t X[3], Y[3];
        for (int i = 0; i < 3; ++i)
        {
            X[i] = (std::int64_t) std::lround (std::clamp (p[i]->x * scale, -20000.0f, 20000.0f) * 16.0f);
            Y[i] = (std::int64_t) std::lround (std::clamp (p[i]->y * scale, -20000.0f, 20000.0f) * 16.0f);
        }
        std::int64_t area = (X[1] - X[0]) * (Y[2] - Y[0]) - (Y[1] - Y[0]) * (X[2] - X[0]);
        if (area == 0)
            continue;
        if (area < 0)
        {
            std::swap (p[1], p[2]);
            std::swap (X[1], X[2]);
            std::swap (Y[1], Y[2]);
            area = -area;
        }
        const int x0 = std::max (0, (int) (std::min ({ X[0], X[1], X[2] }) >> 4)), x1 = std::min (w - 1, (int) (std::max ({ X[0], X[1], X[2] }) >> 4));
        const int y0 = std::max (top, (int) (std::min ({ Y[0], Y[1], Y[2] }) >> 4)), y1 = std::min (bottom - 1, (int) (std::max ({ Y[0], Y[1], Y[2] }) >> 4));
        if (x0 > x1 || y0 > y1)
            continue;
        std::int64_t dx[3], dy[3], bias[3], row[3];
        for (int i = 0; i < 3; ++i)
        {
            const int a = (i + 1) % 3, b = (i + 2) % 3; // edge opposite to vertex i
            dx[i] = X[b] - X[a];
            dy[i] = Y[b] - Y[a];
            const bool topLeft = dy[i] < 0 || (dy[i] == 0 && dx[i] > 0);
            bias[i] = topLeft ? 0 : -1;
            row[i] = dx[i] * ((std::int64_t) y0 * 16 + 8 - Y[a]) - dy[i] * ((std::int64_t) x0 * 16 + 8 - X[a]);
        }
        const float inv = 1.0f / (float) area;
        const bool flat = p[0]->u == white && p[1]->u == white && p[2]->u == white;
        for (int y = y0; y <= y1; ++y)
        {
            std::int64_t e0 = row[0], e1 = row[1], e2 = row[2];
            float* out = colour.data() + 3 * (y * w + x0);
            for (int x = x0; x <= x1; ++x, out += 3)
            {
                if (e0 + bias[0] >= 0 && e1 + bias[1] >= 0 && e2 + bias[2] >= 0)
                {
                    const float a = (float) e0 * inv, b = (float) e1 * inv, c = 1.0f - a - b;
                    const float k = unpack * (flat ? 1.0f : texel (a * p[0]->u + b * p[1]->u + c * p[2]->u, a * p[0]->v + b * p[1]->v + c * p[2]->v));
                    const float r = (a * p[0]->r + b * p[1]->r + c * p[2]->r) * k, g = (a * p[0]->g + b * p[1]->g + c * p[2]->g) * k,
                                bl = (a * p[0]->b + b * p[1]->b + c * p[2]->b) * k, alpha = (a * p[0]->a + b * p[1]->a + c * p[2]->a) * k;
                    if (blur != nullptr)
                    {
                        const auto s = sample (blur->rgb, blur->w, blur->h, ((float) x + 0.5f) * (float) blur->w / (float) w, ((float) y + 0.5f) * (float) blur->h / (float) h);
                        out[0] += alpha * (s.r * (1.0f - glassTint) - out[0]) + r * glassTint;
                        out[1] += alpha * (s.g * (1.0f - glassTint) - out[1]) + g * glassTint;
                        out[2] += alpha * (s.b * (1.0f - glassTint) - out[2]) + bl * glassTint;
                    }
                    else
                    {
                        const float keep = 1.0f - std::min (alpha, 1.0f);
                        out[0] = r + keep * out[0];
                        out[1] = g + keep * out[1];
                        out[2] = bl + keep * out[2];
                    }
                }
                e0 -= dy[0] * 16;
                e1 -= dy[1] * 16;
                e2 -= dy[2] * 16;
            }
            for (int i = 0; i < 3; ++i)
                row[i] += dx[i] * 16;
        }
    }
}

void SoftwareRenderer::blurScene()
{
    // The pyramid of the GPU version: each level half the size, then added up from the smallest.
    constexpr int kLevels = 5;
    levels.resize (kLevels);
    const std::vector<float>* from = &colour;
    int fw = w, fh = h;
    for (int l = 0; l < kLevels; ++l)
    {
        auto& to = levels[(std::size_t) l];
        to.w = std::max (1, (fw + 1) / 2);
        to.h = std::max (1, (fh + 1) / 2);
        to.rgb.resize ((std::size_t) (3 * to.w * to.h));
        const float sx = (float) fw / (float) to.w, sy = (float) fh / (float) to.h;
        rows (to.h, [&] (int top, int bottom) {
            for (int y = top; y < bottom; ++y)
                for (int x = 0; x < to.w; ++x)
                {
                    const float cx = ((float) x + 0.5f) * sx, cy = ((float) y + 0.5f) * sy;
                    Rgb s {};
                    for (const auto& [ox, oy, k] : { std::tuple { -1.0f, -1.0f, 0.25f }, { 1.0f, -1.0f, 0.25f }, { -1.0f, 1.0f, 0.25f }, { 1.0f, 1.0f, 0.25f } })
                    {
                        const auto t = sample (*from, fw, fh, cx + ox, cy + oy);
                        s.r += k * t.r;
                        s.g += k * t.g;
                        s.b += k * t.b;
                    }
                    if (l == 0)
                    {
                        const float k = 0.35f + 1.1f * smooth (std::max ({ s.r, s.g, s.b }), 0.45f, 1.25f);
                        s = { s.r * k, s.g * k, s.b * k };
                    }
                    float* o = to.rgb.data() + 3 * (y * to.w + x);
                    o[0] = s.r;
                    o[1] = s.g;
                    o[2] = s.b;
                }
        });
        from = &to.rgb;
        fw = to.w;
        fh = to.h;
    }
    for (int l = kLevels - 2; l >= 0; --l)
    {
        auto& to = levels[(std::size_t) l];
        const auto& small = levels[(std::size_t) l + 1];
        const float sx = (float) small.w / (float) to.w, sy = (float) small.h / (float) to.h;
        rows (to.h, [&] (int top, int bottom) {
            for (int y = top; y < bottom; ++y)
                for (int x = 0; x < to.w; ++x)
                {
                    const auto t = sample (small.rgb, small.w, small.h, ((float) x + 0.5f) * sx, ((float) y + 0.5f) * sy);
                    float* o = to.rgb.data() + 3 * (y * to.w + x);
                    o[0] = 0.5f * o[0] + 0.5f * t.r;
                    o[1] = 0.5f * o[1] + 0.5f * t.g;
                    o[2] = 0.5f * o[2] + 0.5f * t.b;
                }
        });
    }
}

void SoftwareRenderer::render (juce::Image& image, float scale, const Frame& frame)
{
    jassert (image.getFormat() == juce::Image::RGB);
    w = image.getWidth();
    h = image.getHeight();
    colour.assign ((std::size_t) (3 * w * h), 0.0f);
    raster (frame.scene, scale, false, 0.0f);
    blurScene();
    const auto& blur = levels[0];
    rows (h, [&] (int top, int bottom) {
        for (int y = top; y < bottom; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto b = sample (blur.rgb, blur.w, blur.h, ((float) x + 0.5f) * (float) blur.w / (float) w, ((float) y + 0.5f) * (float) blur.h / (float) h);
                const float nx = ((float) x + 0.5f) / (float) w * 2.0f - 1.0f, ny = ((float) y + 0.5f) / (float) h * 2.0f - 1.0f;
                const float shade = 1.0f - frame.vignette * smooth (0.5f * (nx * nx + ny * ny), 0.25f, 1.1f);
                float* o = colour.data() + 3 * (y * w + x);
                o[0] = shoulder ((o[0] + frame.bloom * b.r) * shade);
                o[1] = shoulder ((o[1] + frame.bloom * b.g) * shade);
                o[2] = shoulder ((o[2] + frame.bloom * b.b) * shade);
            }
    });
    raster (frame.glass, scale, true, frame.glassTint);
    raster (frame.overlay, scale, false, 0.0f);

    juce::Image::BitmapData bits (image, juce::Image::BitmapData::writeOnly);
    rows (h, [&] (int top, int bottom) {
            for (int y = top; y < bottom; ++y)
            {
                std::uint32_t noise = 0x9e3779b9u * (std::uint32_t) (y + 1); // dither: no steps in the dark gradients
                auto* line = bits.getLinePointer (y);
                for (int x = 0; x < w; ++x)
                {
                    const float* o = colour.data() + 3 * (y * w + x);
                    noise = noise * 1664525u + 1013904223u;
                    const float d = (float) (noise >> 24) / 255.0f - 0.5f;
                    auto byte = [d] (float c) { return (std::uint8_t) std::clamp ((int) (c * 255.0f + d + 0.5f), 0, 255); };
                    reinterpret_cast<juce::PixelRGB*> (line + x * bits.pixelStride)->set (juce::PixelARGB (255, byte (o[0]), byte (o[1]), byte (o[2])));
                }
            }
    });
}

} // namespace zygote::eq::render
