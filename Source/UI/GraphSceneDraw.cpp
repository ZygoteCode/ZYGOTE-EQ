#include "UI/GraphScene.h"

#include "Parameters/ValueText.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
using namespace dsp;
using render::DrawList;
using render::Font;
using render::Pt;
using render::Rgba;
using Align = render::DrawList::Align;

namespace
{
    constexpr Rgba kInk { 0.80f, 0.87f, 1.00f, 1.0f }; // cool light: grid and quiet text
    constexpr float kTau = 6.2831853f;

    float smooth (float x) noexcept
    {
        x = std::clamp (x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    /** Colour of a stereo part (curves, letters). */
    Rgba placementColour (StereoMode m, bool colourBlind) noexcept
    {
        switch (m)
        {
            case StereoMode::Mid: return { 1.0f, 0.93f, 0.80f, 1.0f };
            case StereoMode::Side: return colourBlind ? Rgba { 0.45f, 0.75f, 0.95f, 1.0f } : Rgba { 0.86f, 0.55f, 1.0f, 1.0f };
            case StereoMode::Left: return { 0.90f, 0.97f, 1.0f, 1.0f };
            case StereoMode::Right: return colourBlind ? Rgba { 0.95f, 0.65f, 0.15f, 1.0f } : Rgba { 1.0f, 0.55f, 0.50f, 1.0f };
            default: return { 1.0f, 1.0f, 1.0f, 1.0f };
        }
    }
    const char* placementLetter (StereoMode m) noexcept
    {
        switch (m)
        {
            case StereoMode::Mid: return "M";
            case StereoMode::Side: return "S";
            case StereoMode::Left: return "L";
            case StereoMode::Right: return "R";
            default: return "";
        }
    }
} // namespace

void drawShapeIcon (DrawList& list, BandShape shape, float cx, float cy, float w, float h, float thickness, Rgba c)
{
    constexpr int n = 25;
    Pt p[n];
    const float hw = 0.5f * w, hh = 0.5f * h;
    auto curve = [&] (auto&& f) {
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1) * 2.0f - 1.0f;
            p[i] = { cx + hw * t, cy - hh * std::clamp (f (t), -1.0f, 1.0f) };
        }
        list.line (p, n, thickness, &c, false);
    };
    auto step = [] (float t, float width) { return 0.5f + 0.5f * std::tanh (t / width); };
    switch (shape)
    {
        case BandShape::Bell: curve ([] (float t) { return -0.55f + 1.4f * std::exp (-9.0f * t * t); }); break;
        case BandShape::LowShelf: curve ([&] (float t) { return 0.75f - 1.3f * step (t, 0.22f); }); break;
        case BandShape::HighShelf: curve ([&] (float t) { return -0.55f + 1.3f * step (t, 0.22f); }); break;
        case BandShape::LowCut: curve ([] (float t) { return t > 0.0f ? 0.45f : 0.45f - 5.5f * t * t; }); break;
        case BandShape::HighCut: curve ([] (float t) { return t < 0.0f ? 0.45f : 0.45f - 5.5f * t * t; }); break;
        case BandShape::Notch: curve ([] (float t) { return 0.5f - 1.6f * std::exp (-40.0f * t * t); }); break;
        case BandShape::BandPass: curve ([] (float t) { return 0.6f - 7.0f * std::max (0.0f, std::abs (t) - 0.22f) * std::max (0.0f, std::abs (t) - 0.22f) - 0.5f * std::max (0.0f, std::abs (t) - 0.22f); }); break;
        case BandShape::Tilt: curve ([] (float t) { return 0.75f * std::tanh (t / 0.32f); }); break;
        case BandShape::FlatTilt: curve ([] (float t) { return 0.75f * t; }); break;
        case BandShape::AllPass:
        {
            const float r = std::min (hw, hh) * 0.72f;
            list.ring ({ cx, cy }, r, thickness, c);
            list.line ({ cx + r * 0.75f, cy - r * 1.45f }, { cx - r * 0.75f, cy + r * 1.45f }, thickness, c);
            break;
        }
        case BandShape::Count: break;
    }
}

void GraphScene::drawBackground (double dt, const GraphState& s)
{
    auto& d = out->scene;
    d.rect (0.0f, 0.0f, s.width, s.height, { 0.052f, 0.060f, 0.080f, 1.0f }, { 0.018f, 0.021f, 0.030f, 1.0f });
    // Soft lights in the colours of the spectrum, as bright as the music is there.
    static constexpr double kCentre[6] { 40.0, 130.0, 430.0, 1500.0, 4800.0, 13000.0 };
    for (int i = 0; i < 6; ++i)
    {
        float level = 0.0f;
        const auto& l = post.levels();
        if (! l.empty())
        {
            const float x0 = plane.x (kCentre[i] * 0.6), x1 = plane.x (kCentre[i] * 1.65);
            int count = 0;
            for (std::size_t k = 0; k < l.size(); k += 6)
            {
                const float x = plane.left + 2.0f * (float) k;
                if (x < x0 || x > x1)
                    continue;
                level += std::clamp ((l[k] + 70.0f) / 55.0f, 0.0f, 1.0f);
                ++count;
            }
            level = count > 0 ? level / (float) count : 0.0f;
        }
        ease (aurora[(std::size_t) i], level, dt, 0.12);
        const float x = plane.x (kCentre[i]);
        if (x > plane.left - s.height && x < plane.right() + s.height)
            d.softLight ({ x, plane.bottom() + 0.02f * s.height }, 0.62f * s.height, colourAt (kCentre[i]).alpha ((0.030f + 0.115f * aurora[(std::size_t) i]) * smooth (reveal)));
    }
    if (mouseLight > 0.0f)
        d.softLight (light, 190.0f, kInk.alpha (0.045f * mouseLight));
    // The bar above: a little darker, with a line of light under it.
    d.rect (0.0f, 0.0f, s.width, s.plane.top, { 0.0f, 0.0f, 0.0f, 0.34f }, { 0.0f, 0.0f, 0.0f, 0.16f });
    d.rectSides (0.0f, s.plane.top - 1.0f, 0.5f * s.width, 1.0f, kInk.alpha (0.03f), kInk.alpha (0.16f));
    d.rectSides (0.5f * s.width, s.plane.top - 1.0f, 0.5f * s.width, 1.0f, kInk.alpha (0.16f), kInk.alpha (0.03f));
    float x = 16.0f;
    const float y = 0.5f * s.plane.top + 5.5f;
    for (const char* c = "ZYGOTE"; *c != 0; ++c)
        x += d.text (Font::Title, juce::String::charToString ((juce::juce_wchar) *c), x, y, { 0.93f, 0.96f, 1.0f, 0.94f }) + 1.8f;
    x += 5.0f;
    int i = 0;
    for (const char* c = "EQ"; *c != 0; ++c, ++i)
        x += d.text (Font::Title, juce::String::charToString ((juce::juce_wchar) *c), x, y, colourAt (i == 0 ? 2500.0 : 9000.0).bright (1.08f)) + 1.8f;
}

void GraphScene::drawGrid (const GraphState& s)
{
    auto& d = out->scene;
    const float shown = smooth (reveal);
    auto lit = [&] (float x, float y) {
        const float dx = x - light.x, dy = y - light.y;
        return mouseLight * std::exp (-(dx * dx + dy * dy) / (150.0f * 150.0f));
    };
    auto gridLine = [&] (Pt a, Pt b, float alpha, float extra) {
        const bool vertical = a.x == b.x;
        const float away = vertical ? std::abs (a.x - light.x) : std::abs (a.y - light.y);
        if (mouseLight <= 0.0f || away > 330.0f)
        {
            d.line (a, b, 1.0f, kInk.alpha (alpha * shown));
            return;
        }
        constexpr int n = 25;
        Pt p[n];
        Rgba c[n];
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) (n - 1);
            p[i] = { a.x + t * (b.x - a.x), a.y + t * (b.y - a.y) };
            c[i] = kInk.alpha ((alpha + extra * lit (p[i].x, p[i].y)) * shown);
        }
        d.line (p, n, 1.0f, c, true);
    };

    // Frequencies.
    const float perOctave = plane.pixelsPerOctave();
    float lastLabel = -1000.0f;
    for (double decade = 1.0; decade < 1.0e5; decade *= 10.0)
        for (int m = 1; m < 10; ++m)
        {
            const double f = decade * m;
            if (f < plane.lowHz * 0.999 || f > plane.highHz * 1.001)
                continue;
            const float x = plane.x (f);
            gridLine ({ x, plane.top }, { x, plane.bottom() }, m == 1 ? 0.105f : 0.042f, 0.17f);
            const bool wanted = m == 1 || m == 2 || m == 5 || (perOctave > 190.0f && (m == 3 || m == 4 || m == 7)) || perOctave > 420.0f;
            if (! wanted || x < plane.left + 16.0f || x > plane.right() - 16.0f || x - lastLabel < 34.0f)
                continue;
            lastLabel = x;
            const auto t = f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 || m % 10 == 0 || std::fmod (f, 1000.0) == 0.0 ? 0 : 1) + "k" : juce::String (juce::roundToInt (f));
            d.text (Font::Tiny, t, x, plane.bottom() + 15.0f, kInk.alpha ((m == 1 ? 0.62f : 0.42f) * shown), Align::Centre);
        }

    // Above half the sample rate there is no sound.
    const double nyquist = 0.5 * sampleRate;
    if (nyquist < plane.highHz * 0.999)
    {
        const float x = plane.x (nyquist);
        d.rectSides (x, plane.top, plane.right() - x, plane.height, { 0.0f, 0.0f, 0.0f, 0.42f }, { 0.0f, 0.0f, 0.0f, 0.55f });
        d.line ({ x, plane.top }, { x, plane.bottom() }, 1.0f, kInk.alpha (0.16f));
    }

    // Gain, and the level scale of the spectrum.
    const float r = plane.rangeDb;
    const float step = r <= 3.5f ? 1.0f : (r <= 7.0f ? 2.0f : (r <= 14.0f ? 3.0f : (r <= 20.0f ? 5.0f : 10.0f)));
    for (float g = -std::floor (r / step + 0.001f) * step; g <= r + 0.01f; g += step)
    {
        const float y = plane.y (g);
        const bool zero = std::abs (g) < 0.01f;
        gridLine ({ plane.left, y }, { plane.right(), y }, zero ? 0.24f : 0.050f, 0.15f);
        const auto t = zero ? juce::String ("0") : (g > 0.0f ? "+" : juce::String::charToString (0x2212)) + juce::String (juce::roundToInt (std::abs (g)));
        d.text (Font::Tiny, t, plane.right() - 7.0f, y - 4.0f, kInk.alpha ((zero ? 0.75f : 0.45f) * shown), Align::Right);
    }
    if (s.options.showPost || s.options.showPre)
        for (float l = -12.0f; l > plane.spectrumTopDb - plane.spectrumSpanDb + 6.0f; l -= plane.spectrumSpanDb > 100.0f ? 24.0f : 12.0f)
        {
            const float y = plane.ySpectrum (l);
            if (y < plane.top + 12.0f || y > plane.bottom() - 6.0f)
                continue;
            d.line ({ plane.left, y }, { plane.left + 5.0f, y }, 1.0f, kInk.alpha (0.28f * shown));
            d.text (Font::Tiny, juce::String::charToString (0x2212) + juce::String (juce::roundToInt (-l)), plane.left + 9.0f, y + 4.0f, kInk.alpha (0.30f * shown));
        }
}

void GraphScene::drawSpectrum (const GraphState& s)
{
    auto& d = out->scene;
    const auto all = (int) spectrumHz.size();
    if (all < 2)
        return;
    const float bottom = plane.bottom(), width = plane.width / (float) (all - 1);
    int n = all; // up to half the sample rate
    while (n > 2 && spectrumHz[(std::size_t) n - 1] > 0.5 * sampleRate)
        --n;
    const float tilt = s.options.tilt - 3.0f; // the levels are those of bands of constant width in octaves (GraphOptions::lift)
    auto build = [&] (const std::vector<float>& db, std::vector<Pt>& p) {
        p.resize ((std::size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto k = (std::size_t) i;
            const float y = plane.ySpectrum (db[k] + tilt * spectrumOctave[k]);
            p[k] = { plane.left + width * (float) i, std::clamp (y, plane.top, bottom) };
        }
        // Three-point smoothing: single-pixel teeth of the noise go, every real peak stays.
        float before = p[0].y;
        for (int i = 1; i + 1 < n; ++i)
        {
            auto& q = p[(std::size_t) i];
            const float y = q.y;
            q.y = 0.25f * before + 0.5f * y + 0.25f * p[(std::size_t) i + 1].y;
            before = y;
        }
    };
    // The shade depends on the height on the screen, not on the height of the curve: no vertical stripes.
    auto area = [&] (const std::vector<Pt>& p, float topAlpha, float bottomAlpha, float white) {
        tints.resize ((std::size_t) n);
        tints2.resize ((std::size_t) n);
        ys.assign ((std::size_t) n, bottom);
        for (int i = 0; i < n; ++i)
        {
            const auto k = (std::size_t) i;
            const auto c = spectrumColour[k].mix (kInk, white);
            const float height = std::clamp ((bottom - p[k].y) / (0.62f * plane.height), 0.0f, 1.0f);
            tints[k] = c.alpha (bottomAlpha + (topAlpha - bottomAlpha) * height);
            tints2[k] = c.alpha (bottomAlpha);
        }
        d.between (p.data(), ys.data(), n, tints.data(), tints2.data());
    };
    auto stroke = [&] (const std::vector<Pt>& p, float thickness, float alpha, float white, float glow) {
        tints.resize ((std::size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto k = (std::size_t) i;
            tints[k] = spectrumColour[k].mix (kInk, white).alpha (alpha * std::clamp ((bottom - p[k].y) / 8.0f, 0.0f, 1.0f));
        }
        if (glow > 0.0f)
        {
            tints2 = tints;
            for (auto& c : tints2)
                c = c.alpha (glow);
            d.glow (p.data(), n, 9.0f, tints2.data(), true, true);
        }
        d.line (p.data(), n, thickness, tints.data(), true);
    };

    // Another instance, behind everything; where it covers this one, in red.
    if (s.externalHz.size() > 1)
    {
        const Rgba tone { 0.95f, 0.55f, 0.45f, 1.0f }, warn = colourBlind ? Rgba { 1.0f, 0.62f, 0.05f, 1.0f } : Rgba { 1.0f, 0.16f, 0.14f, 1.0f };
        std::vector<float> over;
        pts.clear();
        for (std::size_t i = 0; i < s.externalHz.size(); ++i)
        {
            const float x = plane.x (s.externalHz[i]);
            if (x < plane.left - 40.0f || x > plane.right() + 40.0f)
                continue;
            pts.push_back ({ std::clamp (x, plane.left, plane.right()), std::clamp (plane.ySpectrum (s.externalDb[i] + s.options.lift (s.externalHz[i])), plane.top, bottom) });
            over.push_back (i < s.externalOver.size() ? s.externalOver[i] : 0.0f);
        }
        if (pts.size() > 1)
        {
            const auto m = pts.size();
            ys.assign (m, bottom);
            tints.resize (m);
            tints2.resize (m);
            for (std::size_t i = 0; i < m; ++i)
            {
                tints[i] = tone.mix (warn, over[i]).alpha (0.16f + 0.24f * over[i]);
                tints2[i] = tone.mix (warn, over[i]).alpha (0.02f + 0.10f * over[i]);
            }
            d.between (pts.data(), ys.data(), (int) m, tints.data(), tints2.data());
            for (std::size_t i = 0; i < m; ++i)
            {
                tints[i] = Rgba { 1.0f, 0.62f, 0.50f, 0.55f }.mix (warn.bright (1.25f), over[i]);
                tints2[i] = warn.alpha (0.55f * over[i]);
            }
            if (std::any_of (over.begin(), over.end(), [] (float o) { return o > 0.0f; }))
                d.glow (pts.data(), (int) m, 12.0f, tints2.data(), true);
            d.line (pts.data(), (int) m, 1.4f, tints.data(), true);
        }
    }
    if (s.spectrumKeeps != spectrumKeeps)
    {
        spectrumKeeps = s.spectrumKeeps;
        keptHz = spectrumHz;
        keptDb = post.levels();
    }
    if (s.showKept && keptHz.size() > 1 && keptHz.size() == keptDb.size())
    {
        pts2.clear();
        for (std::size_t i = 0; i < keptHz.size(); ++i)
            if (const float x = plane.x (keptHz[i]); x >= plane.left && x <= plane.right() && keptHz[i] < 0.5 * sampleRate)
                pts2.push_back ({ x, std::clamp (plane.ySpectrum (keptDb[i] + s.options.lift (keptHz[i])), plane.top, bottom) });
        d.dashes (pts2.data(), (int) pts2.size(), 1.2f, 5.0f, 4.0f, 0.0f, Rgba { 1.0f, 0.95f, 0.75f, 0.60f });
    }
    if (s.options.showSidechain)
    {
        build (side.levels(), pts);
        const Rgba c { 0.95f, 0.85f, 0.55f, 0.45f };
        d.line (pts.data(), n, 1.2f, &c, false);
    }
    if (s.options.showPre)
    {
        build (pre.levels(), pts);
        area (pts, 0.105f, 0.020f, 0.92f);
        stroke (pts, 1.0f, 0.24f, 0.90f, 0.0f);
    }
    if (s.options.showPost && ! s.offer.blind)
    {
        build (post.levels(), pts);
        area (pts, 0.36f, 0.040f, 0.16f);
        stroke (pts, 1.35f, 0.80f, 0.42f, 0.17f);
        if (s.options.showPeaks)
        {
            build (post.peaks(), pts2);
            stroke (pts2, 1.0f, 0.34f, 0.55f, 0.0f);
        }
    }
}

void GraphScene::drawBands (const GraphState& s)
{
    auto& d = out->scene;
    const auto n = (int) xs.size();
    if (n < 2)
        return;
    const float zero = plane.y (0.0), shown = smooth (reveal);
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < kNumBands; ++k)
        {
            const auto& v = bands[(std::size_t) k];
            // The selected and the hovered ones on top.
            const float strength = std::max (v.select, std::max (v.hover, v.focus));
            if (! v.present || v.db.size() != (std::size_t) n || (strength > 0.01f) != (pass == 1))
                continue;
            const auto c = colourAt (v.shown.frequency);
            const float alpha = (0.115f + 0.125f * v.select + 0.075f * v.hover) * v.life * (0.35f + 0.65f * v.active) * shown;
            int first = n, last = -1;
            heights.resize ((std::size_t) n);
            for (int i = 0; i < n; ++i)
            {
                const auto j = (std::size_t) i;
                heights[j] = curveY (v.db[j] + (v.delta.empty() ? 0.0f : v.delta[j]));
                if (std::abs (heights[j] - zero) > 0.35f)
                {
                    first = std::min (first, i);
                    last = i;
                }
            }
            first = std::max (0, first - 1);
            last = std::min (n - 1, last + 1);
            if (last > first)
            {
                thin (xs, heights, first, last, 0.10f, 14.0f, keep);
                const auto m = keep.size();
                pts.resize (m);
                ys.assign (m, zero);
                tints.resize (m);
                tints2.resize (m);
                for (std::size_t i = 0; i < m; ++i)
                {
                    const auto j = (std::size_t) keep[i];
                    const float t = std::clamp (std::abs (heights[j] - zero) / 26.0f, 0.0f, 1.0f);
                    pts[i] = { xs[j], heights[j] };
                    tints[i] = c.alpha (alpha * (0.35f + 0.65f * t));
                    tints2[i] = c.alpha (alpha * 0.16f * t);
                }
                d.between (pts.data(), ys.data(), (int) m, tints.data(), tints2.data());
                for (std::size_t i = 0; i < m; ++i)
                {
                    const float t = std::clamp (std::abs (pts[i].y - zero) / 5.0f, 0.0f, 1.0f);
                    tints[i] = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.25f * strength).alpha ((0.26f + 0.52f * strength) * v.life * (0.35f + 0.65f * v.active) * t * edgeFade (pts[i].y) * shown);
                }
                d.line (pts.data(), (int) m, 1.0f + 0.4f * strength, tints.data(), true);
            }

            // Dynamic bands: where the curve can go.
            if (! v.reach.empty() && (strength > 0.01f || v.liveDb != 0.0f))
            {
                const float a = std::max (strength, 0.35f) * v.life * v.active * shown;
                int from = 0, to = n - 1;
                while (from < n - 1 && std::abs (v.reach[(std::size_t) from]) < 0.12f)
                    ++from;
                while (to > from && std::abs (v.reach[(std::size_t) to]) < 0.12f)
                    --to;
                if (to - from < 3)
                    continue;
                for (int i = from; i <= to; ++i)
                    heights[(std::size_t) i] = curveY (v.db[(std::size_t) i] + v.reach[(std::size_t) i]);
                thin (xs, heights, from, to, 0.10f, 8.0f, keep);
                const auto m = keep.size();
                pts2.resize (m);
                ys.resize (m);
                tints.resize (m);
                tints2.resize (m);
                for (std::size_t i = 0; i < m; ++i)
                {
                    const auto j = (std::size_t) keep[i];
                    pts2[i] = { xs[j], heights[j] };
                    ys[i] = curveY (v.db[j]);
                    const float t = std::clamp (std::abs (pts2[i].y - ys[i]) / 18.0f, 0.0f, 1.0f);
                    tints[i] = c.alpha (0.17f * a * t);
                    tints2[i] = c.alpha (0.03f * a * t);
                }
                d.between (pts2.data(), ys.data(), (int) m, tints.data(), tints2.data());
                d.dashes (pts2.data(), (int) m, 1.0f, 4.0f, 4.0f, (float) std::fmod (lastNow * 10.0, 8.0), c.alpha (0.60f * a));
            }
        }

    // A change under consideration in the menu: outlined, not heard yet.
    ease (previewAlpha, s.preview ? 1.0f : 0.0f, 0.016, 0.05);
    if (s.preview && s.previewBand >= 0 && s.previewBand < kNumBands)
    {
        BandDesign design1;
        const auto& b = s.previewSettings;
        designBand (b, b.gainDb * shownParameters.scale, b.q, sampleRate, design1);
        pts2.resize ((std::size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto j = (std::size_t) i;
            const double p = design1.count > 0 ? design1.digitalPower (halfSine[j]) : 1.0;
            pts2[j] = { xs[j], curveY ((float) (10.0 * std::log10 (std::max (p, 1.0e-9)))) };
        }
        d.dashes (pts2.data(), n, 1.4f, 7.0f, 6.0f, (float) std::fmod (-lastNow * 26.0, 13.0), Rgba { 1.0f, 1.0f, 1.0f, 1.0f }.alpha (0.80f * previewAlpha));
        moving = true;
    }
}

void GraphScene::drawPhase (const GraphState& s)
{
    if (s.options.phaseView == 0 || xs.size() < 2)
        return;
    if (s.options.phaseView == 2)
    {
        drawDelay();
        return;
    }
    auto& d = out->scene;
    const bool linear = shownParameters.phase == PhaseMode::Linear, natural = shownParameters.phase == PhaseMode::Natural;
    // -180 .. 180 degrees over the height of the plane.
    pts2.clear();
    const Rgba c { 0.72f, 0.62f, 1.0f, 0.62f };
    double last = 0.0;
    for (std::size_t i = 0; i < xs.size(); ++i)
    {
        const double a = linear ? 0.0 : std::arg (natural ? design.get().analogResponse (hz[i]) : design.get().digitalResponse (hz[i])) * 180.0 / kPi;
        if (! pts2.empty() && std::abs (a - last) > 180.0)
        {
            d.line (pts2.data(), (int) pts2.size(), 1.3f, &c, false);
            pts2.clear();
        }
        last = a;
        pts2.push_back ({ xs[i], plane.middle() - (float) (a / 180.0) * 0.5f * (plane.height - 2.0f * GraphPlane::kEdge) });
    }
    if (pts2.size() > 1)
        d.line (pts2.data(), (int) pts2.size(), 1.3f, &c, false);
    for (int k = -2; k <= 2; ++k)
        if (k != 0)
            d.text (Font::Tiny, juce::String (k * 90) + juce::String::charToString (0xb0), plane.right() - 40.0f,
                    plane.middle() - (float) k * 0.5f * 0.5f * (plane.height - 2.0f * GraphPlane::kEdge) + 4.0f, c.alpha (0.8f), Align::Right);
}

void GraphScene::drawDelay()
{
    // Group delay of what plays, in milliseconds, with the latency: 0 on the middle line, its own scale.
    auto& d = out->scene;
    const bool linear = shownParameters.phase == PhaseMode::Linear, natural = shownParameters.phase == PhaseMode::Natural;
    const double latencyMs = 1000.0 * (linear ? (double) LinearPhaseEngine::latencyFor (sampleRate, shownParameters.linearQuality) : (natural ? (double) LinearPhaseEngine::naturalDelay (sampleRate) : 0.0)) / sampleRate;
    delayMs.resize (xs.size());
    double most = 0.05;
    for (std::size_t i = 0; i < xs.size(); ++i)
    {
        double ms = 0.0;
        if (! linear)
        {
            const double f1 = hz[i] * 0.9995, f2 = std::min (hz[i] * 1.0005, 0.4999 * sampleRate);
            const auto h1 = natural ? design.get().analogResponse (f1) : design.get().digitalResponse (f1), h2 = natural ? design.get().analogResponse (f2) : design.get().digitalResponse (f2);
            if (std::abs (h1) > 1.0e-9 && f2 > f1)
                ms = -1000.0 * std::arg (h2 / h1) / (kTwoPi * (f2 - f1));
        }
        delayMs[i] = (float) (ms + latencyMs);
        if (plane.contains (xs[i], plane.middle()))
            most = std::max (most, (double) std::abs (delayMs[i]));
    }
    double scale = 0.1;
    for (const double step : { 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0 })
        if (scale < most)
            scale = step;
    const Rgba c { 0.52f, 0.92f, 0.72f, 0.70f };
    const float half = 0.5f * (plane.height - 2.0f * GraphPlane::kEdge);
    pts2.resize (xs.size());
    for (std::size_t i = 0; i < xs.size(); ++i)
        pts2[i] = { xs[i], std::clamp (plane.middle() - (float) (delayMs[i] / scale) * half, plane.top, plane.bottom()) };
    d.line (pts2.data(), (int) pts2.size(), 1.3f, &c, false);
    for (const int k : { -2, -1, 1, 2 })
        d.text (Font::Tiny, juce::String (0.5 * k * scale) + " ms", plane.right() - 40.0f, plane.middle() - 0.5f * (float) k * half + 4.0f, c.alpha (0.85f), Align::Right);
}

void GraphScene::drawTotal (const GraphState&)
{
    auto& d = out->scene;
    const auto n = (int) xs.size();
    if (n < 2)
        return;
    const float head = plane.left + smooth (reveal) * (plane.width + 90.0f), zero = plane.y (0.0);
    const float dim = 1.0f - 0.62f * bypassShade;
    const bool pairs = placedUsed[1] || placedUsed[2] || placedUsed[3] || placedUsed[4];
    heights.resize ((std::size_t) n);
    for (int p = kNumStereoModes - 1; p >= 0; --p)
    {
        if (! placedUsed[(std::size_t) p] || (pairs && p == 0))
            continue;
        const auto& now = placedLive[(std::size_t) p];
        const auto& still = placed[(std::size_t) p];
        const auto mode = static_cast<StereoMode> (p);
        const bool secondary = mode == StereoMode::Side || mode == StereoMode::Right;
        auto outline = [&] (const std::vector<float>& db, std::vector<Pt>& to) {
            for (int i = 0; i < n; ++i)
                heights[(std::size_t) i] = curveY (db[(std::size_t) i]);
            thin (xs, heights, 0, n - 1, 0.04f, 7.0f, keep);
            to.resize (keep.size());
            for (std::size_t i = 0; i < keep.size(); ++i)
                to[i] = { xs[(std::size_t) keep[i]], heights[(std::size_t) keep[i]] };
        };
        if (dynamicNow)
        {
            outline (still, pts2);
            const auto c = kInk.alpha (0.36f * dim);
            d.line (pts2.data(), (int) pts2.size(), 1.0f, &c, false);
        }
        outline (now, pts);
        const auto m = pts.size();
        tints.resize (m);
        tints2.resize (m);
        for (std::size_t i = 0; i < m; ++i)
        {
            const float y = pts[i].y, away = std::abs (y - zero);
            const float a = std::clamp ((head - pts[i].x) / 90.0f, 0.0f, 1.0f) * edgeFade (y) * dim;
            // White heat with the colour of the place; further from 0 dB, more colour.
            const float colour = secondary ? 1.0f : 0.30f + 0.30f * std::clamp (away / 90.0f, 0.0f, 1.0f);
            const float works = 0.42f + 0.58f * smooth (away / 46.0f); // where it changes nothing it stays quiet
            const auto place = colourAt (hz[(std::size_t) keep[i]]);
            const auto base = pairs ? placementColour (mode, colourBlind) : Rgba { 1.0f, 1.0f, 1.0f, 1.0f }.mix (place, colour);
            tints[i] = base.bright (0.62f + 0.48f * works).alpha (a * (secondary ? 0.85f : 1.0f));
            tints2[i] = (pairs ? base : place).alpha ((pairs ? (secondary ? 0.16f : 0.22f) : 0.34f) * a * works);
        }
        d.glow (pts.data(), (int) m, 17.0f, tints2.data(), true);
        d.line (pts.data(), (int) m, secondary ? 1.9f : 2.5f, tints.data(), true);
        if (pairs)
        {
            const auto j = m - 1;
            d.text (Font::Tiny, stereoModeName (mode), pts[j].x - 34.0f, std::clamp (pts[j].y + (secondary ? 17.0f : -9.0f), plane.top + 12.0f, plane.bottom() - 6.0f), placementColour (mode, colourBlind).alpha (0.9f * dim), Align::Right);
        }
    }
    if (reveal < 0.985f)
        d.softLight ({ head - 60.0f, curveY (placedLive[0].empty() ? 0.0f : placedLive[0][(std::size_t) std::clamp ((int) ((head - 60.0f - plane.left) / plane.width * (float) n), 0, n - 1)]) },
                     60.0f, kInk.alpha (0.7f * (1.0f - reveal)));
}

void GraphScene::drawNodes (double now, const GraphState& s)
{
    auto& d = out->scene;
    const float shown = smooth (reveal * 1.6f - 0.4f);
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < kNumBands; ++k)
        {
            const auto& v = bands[(std::size_t) k];
            if (! v.present || (std::max (v.select, v.hover) > 0.01f) != (pass == 1))
                continue;
            const auto at = nodeAt (k);
            if (at.x < plane.left - 14.0f || at.x > plane.right() + 14.0f)
                continue;
            const float r = 7.6f * v.size.x * shown;
            if (r < 0.3f)
                continue;
            const float bright = 0.45f + 0.55f * v.active, strength = std::max (v.hover, v.select);
            auto c = colourAt (v.shown.frequency);
            if (s.removing && s.held[(std::size_t) k])
                c = { 1.0f, 0.30f, 0.28f, 1.0f };
            // Light around it, a dark halo that separates it from the curves, the glass, its reflections.
            d.softLight (at, r * (3.6f + 1.4f * strength), c.alpha ((0.24f + 0.24f * strength) * bright * shown));
            d.disc ({ at.x, at.y + 1.0f }, r + 2.4f, { 0.01f, 0.012f, 0.02f, 0.72f * shown }, { 0.01f, 0.012f, 0.02f, 0.10f * shown });
            const auto core = v.active > 0.5f ? c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.30f + 0.20f * strength).bright (1.12f) : Rgba { 0.20f, 0.22f, 0.27f, 1.0f };
            const auto rim = v.active > 0.5f ? c.bright (0.52f) : Rgba { 0.10f, 0.11f, 0.14f, 1.0f };
            d.disc (at, r, core.alpha (shown), rim.alpha (shown));
            d.softLight ({ at.x - 0.30f * r, at.y - 0.36f * r }, 0.72f * r, Rgba { 1.0f, 1.0f, 1.0f, 1.0f }.alpha ((0.30f + 0.35f * v.active) * shown));
            d.ring (at, r, 1.2f, (v.active > 0.5f ? c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.55f) : Rgba { 0.55f, 0.60f, 0.70f, 1.0f }).alpha (0.92f * shown));
            if (v.select > 0.01f)
                d.ring (at, r + 4.6f, 1.5f, c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.35f).alpha (0.95f * v.select * shown));
            // Dynamic bands: a ring that fills with what they do now, and a bead where the band really is. The ring of a
            // spectral band is made of beads: it moves pieces, not the whole.
            if (v.shown.rangeDb != 0.0 && shapeHasGain (v.shown.shape))
            {
                const float ring = r + (v.select > 0.01f ? 8.4f : 4.8f);
                if (zoneFollowsSpectrum (v.shown))
                    for (int b = 0; b < 12; ++b)
                        d.disc ({ at.x + ring * std::cos (kTau * (float) b / 12.0f), at.y + ring * std::sin (kTau * (float) b / 12.0f) }, 1.2f, c.alpha (0.55f * shown));
                else
                    d.arc (at, ring, 2.0f, -0.25f * kTau, 0.75f * kTau, c.alpha (0.20f * shown));
                const auto part = (float) std::clamp (std::abs (v.actionDb / std::max (0.1, std::abs (v.shown.rangeDb * shownParameters.scale))), 0.0, 1.0);
                if (part > 0.004f)
                {
                    const float turn = (v.shown.rangeDb < 0.0 ? -1.0f : 1.0f) * part * kTau;
                    d.arc (at, ring, 2.4f, -0.25f * kTau, -0.25f * kTau + turn, c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.45f).bright (1.2f).alpha (shown));
                    const float y = curveY ((float) pointDb (v) + v.liveDb * (v.shown.shape == BandShape::Bell ? 1.0f : (shapeHasGain (v.shown.shape) && v.shown.shape != BandShape::Tilt && v.shown.shape != BandShape::FlatTilt ? 0.5f : 0.0f)));
                    if (std::abs (y - at.y) > r + 3.0f)
                    {
                        d.line (at, { at.x, y }, 1.2f, c.alpha (0.55f * shown));
                        d.disc ({ at.x, y }, 3.4f, c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.6f).bright (1.2f).alpha (shown));
                    }
                }
            }
            if (v.shown.placement != StereoMode::Stereo)
                d.text (Font::Tiny, placementLetter (v.shown.placement), at.x + r + 5.0f, at.y - r + 2.0f, placementColour (v.shown.placement, colourBlind).alpha (0.95f * shown));
            const auto age = (float) (now - v.bornAt);
            if (age < 0.4f && motion && v.bornAt > startedAt + 0.3)
                d.softLight (at, 46.0f, c.alpha (0.9f * (1.0f - age / 0.4f)));
        }
}

void GraphScene::drawHandles (const GraphState& s)
{
    auto& d = out->scene;
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto& v = bands[(std::size_t) k];
        if (! v.present || v.handles <= 0.01f)
            continue;
        const auto c = colourAt (v.shown.frequency);
        const auto light1 = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.6f);
        const float a = v.handles * (0.45f + 0.55f * v.active);
        const auto at = nodeAt (k);
        const bool mine = s.hoverBand == k;
        const auto shape = v.shown.shape;

        // Width: the two edges, half the gain (or -3 dB) at each.
        if (shape == BandShape::Bell || shape == BandShape::Notch || shape == BandShape::BandPass)
        {
            const double q = shownParameters.model == GainModel::Proportional && shape == BandShape::Bell ? proportionalQ (v.shown.q, v.shown.gainDb * shownParameters.scale) : v.shown.q;
            const double ratio = edgeRatio (q);
            const float y = std::clamp (plane.y (shape == BandShape::Bell ? 0.5 * v.shown.gainDb * shownParameters.scale : -3.0), plane.top + 8.0f, plane.bottom() - 8.0f);
            const float xl = plane.x (v.shown.frequency / ratio), xr = plane.x (v.shown.frequency * ratio);
            const bool lowHot = mine && s.hoverPart == Part::LowEdge, highHot = mine && s.hoverPart == Part::HighEdge, hot = lowHot || highHot;
            const Pt line[2] { { std::max (xl, plane.left), y }, { std::min (xr, plane.right()), y } };
            d.dashes (line, 2, 1.0f, 3.0f, 4.0f, 0.0f, c.alpha ((hot ? 0.65f : 0.30f) * a));
            auto handle = [&] (float x, bool lit) {
                if (x < plane.left + 2.0f || x > plane.right() - 2.0f)
                    return;
                const float hh = lit ? 10.0f : 7.5f, hw = lit ? 2.6f : 1.9f;
                if (lit)
                    d.softLight ({ x, y }, 26.0f, c.alpha (0.75f * a));
                d.roundedRect (x - hw - 1.5f, y - hh - 1.5f, 2.0f * hw + 3.0f, 2.0f * hh + 3.0f, hw + 1.5f, Rgba { 0.01f, 0.012f, 0.02f, 0.75f }.alpha (a), Rgba { 0.01f, 0.012f, 0.02f, 0.75f }.alpha (a));
                d.roundedRect (x - hw, y - hh, 2.0f * hw, 2.0f * hh, hw, light1.alpha (a), c.alpha (a));
            };
            handle (xl, lowHot);
            handle (xr, highHot);
            if (hot)
                d.text (Font::Small, juce::String (2.0 * std::log2 (ratio), 2) + " oct", 0.5f * (line[0].x + line[1].x), y + (y > at.y ? 18.0f : -10.0f), light1.alpha (a), Align::Centre);
        }

        // Dynamic range: pulled out of the point.
        if (shapeHasGain (shape))
        {
            const bool lit = mine && s.hoverPart == Part::Range, set = v.shown.rangeDb != 0.0;
            const float y = rangeHandleY (plane, v.shown, at.y, shownParameters.scale);
            const float up = y < at.y ? -1.0f : 1.0f, x = at.x;
            const float strength = a * (lit ? 1.0f : (set ? 0.85f : 0.42f));
            if (set)
            {
                const Pt stem[2] { { x, at.y }, { x, y } };
                d.dashes (stem, 2, 1.2f, 3.0f, 3.0f, 0.0f, c.alpha (0.75f * strength));
            }
            if (lit)
                d.softLight ({ x, y }, 24.0f, c.alpha (0.8f * a));
            const float w = lit ? 7.0f : 5.6f, h = lit ? 6.0f : 4.8f;
            const Rgba k0 = Rgba { 0.01f, 0.012f, 0.02f, 0.7f }.alpha (strength), k1 = light1.alpha (strength);
            d.triangle ({ x - w - 2.0f, y - up * (h * 0.5f + 1.2f) }, { x + w + 2.0f, y - up * (h * 0.5f + 1.2f) }, { x, y + up * (h * 0.5f + 2.6f) }, k0, k0, k0);
            const Pt arrow[3] { { x - w, y - up * h * 0.5f }, { x, y + up * h * 0.5f }, { x + w, y - up * h * 0.5f } };
            d.line (arrow, 3, 2.0f, &k1, false);
            if (lit || (set && v.focus > 0.5f && s.held[(std::size_t) k]))
                d.text (Font::Small, set ? "range " + text::decibels (v.shown.rangeDb) : "dynamic", x + 14.0f, y + 4.0f, light1.alpha (a));
        }

        // When it acts, on the spectrum.
        if (v.dynamic && thresholdShown (v.shown))
        {
            if (zoneFollowsSpectrum (v.shown))
                drawSpectralZone (k, a, s);
            else
                drawZone (k, a, s);
        }
    }
}

void GraphScene::drawZone (int k, float a, const GraphState& s)
{
    auto& d = out->scene;
    const auto& v = bands[(std::size_t) k];
    const auto& b = v.shown;
    const auto c = colourAt (detectionHz (b)), light1 = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.6f);
    const auto span = thresholdSpan (plane, b);
    const float x0 = std::max (span.getStart(), plane.left), x1 = std::min (span.getEnd(), plane.right()), lift = s.options.lift (detectionHz (b));
    if (x1 - x0 < 1.0f)
        return;
    const bool mine = s.hoverBand == k, startLit = mine && s.hoverPart == Part::Threshold, fullLit = mine && s.hoverPart == Part::Full;
    const float start = b.detection == BandDetection::Fixed ? (float) b.thresholdDb : v.thresholdDb, above = (float) fullAbove (b, shownParameters.scale);
    const auto y = [&] (float db) { return std::clamp (plane.ySpectrum (db + lift), plane.top + 2.0f, plane.bottom() - 2.0f); };
    const bool known = start > -100.0f;
    const float yStart = y (start), yFull = y (start + above), centre = 0.5f * (x0 + x1);

    if (! b.classic)
    {
        // Where the level has been over the last seconds: the wider, the longer it stayed.
        float most = 0.0f;
        for (const float h : v.heat)
            most = std::max (most, h);
        if (most > 0.02f)
        {
            auto width = [&] (int bin) {
                const float h = v.heat[(std::size_t) std::clamp (bin, 0, kHeatBins - 1)], l = v.heat[(std::size_t) std::max (0, bin - 1)], r = v.heat[(std::size_t) std::min (kHeatBins - 1, bin + 1)];
                return 0.46f * (x1 - x0) * std::sqrt ((0.25f * l + 0.5f * h + 0.25f * r) / most);
            };
            const auto soft = c.alpha (0.17f * a);
            for (int i = 0; i + 1 < kHeatBins; ++i)
            {
                const float w0 = width (i), w1 = width (i + 1);
                if (w0 < 0.5f && w1 < 0.5f)
                    continue;
                const float ya = plane.ySpectrum (-107.25f + 1.5f * (float) i + lift), yb = plane.ySpectrum (-105.75f + 1.5f * (float) i + lift);
                if (yb > plane.bottom() || ya < plane.top)
                    continue;
                d.triangle ({ centre - w0, ya }, { centre + w0, ya }, { centre - w1, yb }, soft, soft, soft);
                d.triangle ({ centre + w0, ya }, { centre + w1, yb }, { centre - w1, yb }, soft, soft, soft);
            }
        }
        if (known)
        {
            // The deeper the colour, the more of the range is in use.
            d.rect (x0, yFull, x1 - x0, yStart - yFull, c.alpha (0.26f * a), c.alpha (0.05f * a));
            if (v.levelDb > start)
            {
                const float top = y (std::min (v.levelDb, start + above)), part = std::clamp ((yStart - top) / std::max (1.0f, yStart - yFull), 0.0f, 1.0f);
                d.rect (x0, top, x1 - x0, yStart - top, c.alpha ((0.12f + 0.40f * part) * a), c.alpha (0.10f * a), true);
            }
        }
    }
    if (v.levelDb > -100.0f)
    {
        const float at = std::clamp (plane.ySpectrum (v.levelDb + lift), plane.top, plane.bottom());
        d.rect (x0, at, x1 - x0, std::max (0.0f, plane.bottom() - at), c.alpha ((b.classic ? 0.10f : 0.07f) * a), c.alpha (0.0f));
        if (! b.classic)
        {
            const Pt line[2] { { x0, at }, { x1, at } };
            const auto g = c.alpha ((v.levelDb > start && known ? 0.75f : 0.30f) * a);
            d.glow (line, 2, 8.0f, &g, false);
        }
        d.line ({ x0, at }, { x1, at }, b.classic ? 1.4f : 1.8f, b.classic ? c.alpha (0.55f * a) : c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.35f).bright (1.2f).alpha (0.85f * a));
    }
    if (! known)
        return;
    auto level = [&] (float at, bool lit, bool dashed, const juce::String& t) {
        const Pt line[2] { { x0, at }, { x1, at } };
        if (lit)
        {
            const auto g = c.alpha (0.8f * a);
            d.glow (line, 2, 12.0f, &g, false);
        }
        if (dashed)
            d.dashes (line, 2, lit ? 2.2f : 1.4f, 5.0f, 4.0f, 0.0f, light1.alpha ((lit ? 1.0f : 0.80f) * a));
        else
            d.line (line[0], line[1], lit ? 2.4f : 1.7f, light1.alpha (a));
        const bool right = x1 + 80.0f < plane.right();
        d.text (Font::Tiny, t, right ? x1 + 8.0f : x0 - 8.0f, at + 4.0f, light1.alpha ((lit ? 1.0f : 0.85f) * a), right ? Align::Left : Align::Right);
    };
    if (b.classic)
        level (yStart, startLit, false, (b.detection == BandDetection::Fixed ? juce::String ("threshold ") : juce::String (b.detection == BandDetection::Auto ? "auto " : "relative ")) + text::decibels (start, 0));
    else
    {
        juce::String t = text::decibels (start, startLit ? 1 : 0);
        if (b.detection == BandDetection::Auto)
            t = b.offsetDb == 0.0 ? juce::String ("auto") : "auto " + text::decibels (b.offsetDb);
        else if (b.detection == BandDetection::Relative)
            t = "relative " + text::decibels (b.thresholdDb);
        if (startLit && b.detection != BandDetection::Fixed)
            t << "  (" << text::decibels (start) << ")";
        level (yStart, startLit, false, t);
        if (yStart - yFull > 9.0f || fullLit)
            level (yFull, fullLit, true, text::ratio (b.steepness));
        // The sides: what it listens to.
        const float middle = 0.5f * (yStart + yFull);
        for (const bool high : { false, true })
        {
            const float x = high ? span.getEnd() : span.getStart();
            if (x < plane.left + 3.0f || x > plane.right() - 3.0f)
                continue;
            const bool lit = mine && s.hoverPart == (high ? Part::DetectHigh : Part::DetectLow);
            const float strength = a * (lit ? 1.0f : (b.freeDetection ? 0.85f : 0.45f)), h = lit ? 9.0f : 6.5f, w = lit ? 2.4f : 1.7f;
            if (b.freeDetection || lit)
                d.line ({ x, yFull }, { x, yStart }, 1.0f, light1.alpha (0.6f * strength));
            if (lit)
                d.softLight ({ x, middle }, 22.0f, c.alpha (0.8f * a));
            d.roundedRect (x - w - 1.5f, middle - h - 1.5f, 2.0f * w + 3.0f, 2.0f * h + 3.0f, w + 1.5f, Rgba { 0.01f, 0.012f, 0.02f, 0.7f }.alpha (strength), Rgba { 0.01f, 0.012f, 0.02f, 0.7f }.alpha (strength));
            d.roundedRect (x - w, middle - h, 2.0f * w, 2.0f * h, w, light1.alpha (strength), c.alpha (strength));
            if (lit)
                d.text (Font::Small, text::hertz (high ? detectionRegion (b).getEnd() : detectionRegion (b).getStart()), x, yStart + 16.0f, light1.alpha (a), Align::Centre);
        }
        if (detectsElsewhere (b))
        {
            // A thread from the zone to the band it moves.
            const auto at = nodeAt (k);
            const Pt thread[2] { { std::clamp (at.x, x0, x1), std::abs (at.y - yFull) < std::abs (at.y - yStart) ? yFull : yStart }, at };
            d.dashes (thread, 2, 1.0f, 2.0f, 5.0f, (float) std::fmod (lastNow * 9.0, 7.0), c.alpha (0.55f * a));
        }
    }
}

void GraphScene::drawSpectralZone (int k, float a, const GraphState& s)
{
    // What the detector sees: the level of every twelfth of an octave, and the line above which each one starts to move.
    constexpr auto relaxed = std::memory_order_relaxed;
    auto& d = out->scene;
    const auto& v = bands[(std::size_t) k];
    const auto& m = processor.getMeters();
    const int lo = m.watchedLow.load (relaxed), hi = std::min (m.watchedHigh.load (relaxed), grid != nullptr ? grid->count : 0);
    if (hi - lo < 2 || s.focus != k)
        return;
    const auto c = colourAt (v.shown.frequency), light1 = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.6f);
    const float above = (float) fullAbove (v.shown, shownParameters.scale);
    const bool fresh = rowBand != k;
    rowBand = k;
    std::vector<Pt> level, start, full;
    std::vector<float> floor;
    for (int i = lo; i < hi; ++i)
    {
        const auto j = (std::size_t) i;
        const float wantedLevel = m.watchedLevelDb[j].load (relaxed), wantedStart = m.watchedThresholdDb[j].load (relaxed);
        const bool jump = fresh || rowLevel[j] < -115.0f || ! motion;
        rowLevel[j] = jump ? wantedLevel : rowLevel[j] + 0.45f * (wantedLevel - rowLevel[j]);
        rowStart[j] = jump ? wantedStart : rowStart[j] + 0.18f * (wantedStart - rowStart[j]);
        const float x = plane.x (grid->hz[j]), lift = s.options.lift (grid->hz[j]);
        if (x < plane.left || x > plane.right())
            continue;
        const auto y = [&] (float db) { return std::clamp (plane.ySpectrum (db + lift), plane.top + 1.0f, plane.bottom() - 1.0f); };
        level.push_back ({ x, y (rowLevel[j]) });
        start.push_back ({ x, y (rowStart[j]) });
        full.push_back ({ x, y (rowStart[j] + above) });
        floor.push_back (y (rowStart[j]));
    }
    const auto n = level.size();
    if (n < 2)
        return;
    // What stands out is lit.
    std::vector<Pt> peak = level;
    std::vector<Rgba> bright (n), base (n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const float over = std::max (0.0f, floor[i] - level[i].y);
        peak[i].y = std::min (level[i].y, floor[i]);
        bright[i] = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.25f).alpha (std::clamp (over / 14.0f, 0.0f, 0.75f) * a);
        base[i] = c.alpha (std::clamp (over / 14.0f, 0.0f, 0.35f) * a);
    }
    d.between (peak.data(), floor.data(), (int) n, bright.data(), base.data(), true);
    const auto quiet = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.35f).alpha (0.55f * a);
    d.line (level.data(), (int) n, 1.2f, &quiet, false);
    const bool startLit = s.hoverBand == k && s.hoverPart == Part::Threshold, fullLit = s.hoverBand == k && s.hoverPart == Part::Full;
    if (startLit || fullLit)
    {
        const auto g = c.alpha (0.7f * a);
        d.glow (startLit ? start.data() : full.data(), (int) n, 10.0f, &g, false);
    }
    const auto ink = light1.alpha (a);
    d.line (start.data(), (int) n, startLit ? 2.3f : 1.6f, &ink, false);
    d.dashes (full.data(), (int) n, fullLit ? 2.0f : 1.2f, 5.0f, 4.0f, 0.0f, light1.alpha ((fullLit ? 1.0f : 0.65f) * a));
    const auto& b = v.shown;
    const bool right = start.back().x + 80.0f < plane.right();
    const auto end = right ? start.back() : start.front(), top = right ? full.back() : full.front();
    const float x = end.x + (right ? 8.0f : -8.0f);
    const auto align = right ? Align::Left : Align::Right;
    const auto t = b.detection == BandDetection::Auto ? (b.offsetDb == 0.0 ? juce::String ("auto") : "auto " + text::decibels (b.offsetDb))
                                                      : (b.detection == BandDetection::Relative ? "relative " : "") + text::decibels (b.thresholdDb);
    d.text (Font::Tiny, t, x, end.y + 4.0f, light1.alpha (0.9f * a), align);
    if (std::abs (top.y - end.y) > 11.0f)
        d.text (Font::Tiny, text::ratio (b.steepness), x, top.y + 4.0f, light1.alpha (0.9f * a), align);
}

void GraphScene::drawGhost (double now, const GraphState& s)
{
    auto& d = out->scene;
    ease (ghostAlpha, s.ghost ? 1.0f : 0.0f, 0.016, 0.045);
    if (s.ghost)
        ghostBand = s.ghostBand;
    if (ghostAlpha <= 0.01f)
        return;
    const float x = plane.x (ghostBand.frequency), y = curveY ((float) drawnCurveDb (ghostBand.frequency));
    const auto c = colourAt (ghostBand.frequency);
    const float beat = motion ? 0.5f + 0.5f * (float) std::sin (now * 5.0) : 0.5f;
    d.softLight ({ x, y }, 34.0f, c.alpha (0.55f * ghostAlpha));
    d.disc ({ x, y }, 8.0f, { 0.03f, 0.04f, 0.055f, 0.85f * ghostAlpha }, { 0.03f, 0.04f, 0.055f, 0.85f * ghostAlpha });
    d.ring ({ x, y }, 8.0f + 1.2f * beat, 1.5f, c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.45f).alpha (0.95f * ghostAlpha));
    const auto plus = Rgba { 1.0f, 1.0f, 1.0f, 0.95f * ghostAlpha };
    d.line ({ x - 3.8f, y }, { x + 3.8f, y }, 1.6f, plus);
    d.line ({ x, y - 3.8f }, { x, y + 3.8f }, 1.6f, plus);
    if (s.ghost && motion)
        moving = true;
}

void GraphScene::drawMarks (double now, const GraphState& s)
{
    auto& d = out->scene;
    markHover.resize (s.marks.size(), 0.0f);
    for (std::size_t i = 0; i < s.marks.size(); ++i)
    {
        const auto& m = s.marks[i];
        ease (markHover[i], (int) i == s.markHot ? 1.0f : 0.0f, 0.016, 0.05);
        const float hot = markHover[i], x = plane.x (m.hz);
        if (x < plane.left || x > plane.right())
            continue;
        const float y = std::clamp (plane.ySpectrum (m.levelDb + s.options.lift (m.hz)), plane.top + 10.0f, plane.bottom() - 4.0f);
        const auto c = colourAt (m.hz);
        const Rgba white { 1.0f, 1.0f, 1.0f, 1.0f };
        if (m.kind == GraphMark::Kind::Peak)
        {
            d.softLight ({ x, y }, 14.0f + 16.0f * hot, c.alpha (0.35f + 0.5f * hot));
            d.disc ({ x, y }, 2.6f + 2.4f * hot, c.mix (white, 0.6f));
            if (hot > 0.02f)
            {
                d.ring ({ x, y }, 9.0f, 1.3f, white.alpha (0.85f * hot));
                d.text (Font::Small, text::hertz (m.hz) + "  " + text::note (m.hz), x, y - 16.0f, white.alpha (0.92f * hot), Align::Centre);
            }
            continue;
        }
        const bool resonance = m.kind == GraphMark::Kind::Resonance;
        const Rgba tone = resonance ? (colourBlind ? Rgba { 0.95f, 0.65f, 0.10f, 1.0f } : Rgba { 1.0f, 0.62f, 0.30f, 1.0f }) : (colourBlind ? Rgba { 0.35f, 0.70f, 0.95f, 1.0f } : Rgba { 1.0f, 0.42f, 0.45f, 1.0f });
        const float beat = motion ? 0.5f + 0.5f * (float) std::sin (now * 3.0 + (double) i) : 0.5f, strength = 0.35f + 0.65f * (float) m.strength;
        if (m.highHz > m.lowHz && m.lowHz > 0.0)
        {
            const float x0 = std::max (plane.left, plane.x (m.lowHz)), x1 = std::min (plane.right(), plane.x (m.highHz)), mid = 0.5f * (x0 + x1);
            d.rectSides (x0, plane.top, mid - x0, plane.height, tone.alpha (0.0f), tone.alpha (0.05f + 0.07f * hot));
            d.rectSides (mid, plane.top, x1 - mid, plane.height, tone.alpha (0.05f + 0.07f * hot), tone.alpha (0.0f));
        }
        const float top = markY (plane, m.kind);
        d.line ({ x, top + 8.0f }, { x, y }, 1.0f + 0.6f * hot, tone.alpha ((0.30f + 0.35f * hot) * strength));
        d.softLight ({ x, y }, 20.0f + 10.0f * beat, tone.alpha ((0.40f + 0.4f * hot) * strength));
        d.softLight ({ x, top }, 18.0f + 14.0f * hot, tone.alpha (0.45f + 0.4f * hot));
        const float r = 5.0f + 1.6f * hot;
        const Rgba body = tone.mix (white, 0.25f + 0.35f * hot);
        d.triangle ({ x - r, top }, { x, top - r }, { x + r, top }, body, body, body);
        d.triangle ({ x - r, top }, { x + r, top }, { x, top + r }, body, body, body);
        if (hot > 0.02f)
        {
            const bool right = x > plane.left + 0.72f * plane.width;
            const float tx = right ? x - 14.0f : x + 14.0f;
            d.text (Font::Strong, m.title, tx, top + 1.0f, white.alpha (hot), right ? Align::Right : Align::Left);
            d.text (Font::Small, m.detail, tx, top + 17.0f, kInk.alpha (0.85f * hot), right ? Align::Right : Align::Left);
        }
    }
    // A wanted curve (match).
    if (s.overlayHz.size() > 1)
    {
        pts2.clear();
        for (std::size_t i = 0; i < s.overlayHz.size(); ++i)
            if (const float x = plane.x (s.overlayHz[i]); x >= plane.left && x <= plane.right())
                pts2.push_back ({ x, curveY (s.overlayDb[i]) });
        const Rgba c = (colourBlind ? Rgba { 0.95f, 0.75f, 0.20f, 1.0f } : Rgba { 1.0f, 0.78f, 0.36f, 1.0f });
        if (pts2.size() > 1)
        {
            const auto g = c.alpha (0.25f);
            d.glow (pts2.data(), (int) pts2.size(), 10.0f, &g, false);
            d.dashes (pts2.data(), (int) pts2.size(), 1.8f, 6.0f, 5.0f, (float) std::fmod (-now * 14.0, 11.0), c.alpha (0.95f));
            moving = moving || motion;
        }
        // The region it may change: two sides to drag, darker outside.
        if (s.matchHighHz > s.matchLowHz)
            for (const bool high : { false, true })
            {
                const float x = std::clamp (plane.x (high ? s.matchHighHz : s.matchLowHz), plane.left, plane.right());
                const bool lit = s.hoverPart == (high ? Part::MatchHigh : Part::MatchLow);
                const Rgba dark { 0.0f, 0.0f, 0.0f, 0.24f };
                if (high)
                    d.rectSides (x, plane.top, plane.right() - x, plane.height, dark, dark);
                else
                    d.rectSides (plane.left, plane.top, x - plane.left, plane.height, dark, dark);
                const Pt edge[2] { { x, plane.top }, { x, plane.bottom() } };
                d.dashes (edge, 2, lit ? 1.8f : 1.1f, 4.0f, 5.0f, 0.0f, c.alpha (lit ? 0.95f : 0.45f));
                const float y = plane.middle();
                d.roundedRect (x - (lit ? 3.2f : 2.4f), y - 13.0f, lit ? 6.4f : 4.8f, 26.0f, 2.4f, c.alpha (lit ? 1.0f : 0.75f), c.alpha (lit ? 0.8f : 0.5f));
                if (lit)
                    d.text (Font::Small, text::hertz (high ? s.matchHighHz : s.matchLowHz), x + (high ? -9.0f : 9.0f), y - 20.0f, c, high ? Align::Right : Align::Left);
            }
    }
}

void GraphScene::drawSketch (const GraphState& s)
{
    if (s.sketch.size() < 2)
        return;
    auto& d = out->scene;
    tints.resize (s.sketch.size());
    tints2.resize (s.sketch.size());
    for (std::size_t i = 0; i < s.sketch.size(); ++i)
    {
        const auto c = colourAt (plane.hz (s.sketch[i].x));
        tints[i] = c.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.55f).bright (1.25f);
        tints2[i] = c.alpha (0.55f);
    }
    d.glow (s.sketch.data(), (int) s.sketch.size(), 20.0f, tints2.data(), true);
    d.line (s.sketch.data(), (int) s.sketch.size(), 2.8f, tints.data(), true);
    d.softLight (s.sketch.back(), 40.0f, { 1.0f, 1.0f, 1.0f, 0.6f });
}

void GraphScene::drawEffects (double dt)
{
    auto& d = out->scene;
    for (auto& w : waves)
    {
        w.age += (float) dt;
        const float t = w.age / 0.62f;
        if (t >= 1.0f)
            continue;
        const float r = 8.0f + 92.0f * w.size * (1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t)), a = (1.0f - t) * (1.0f - t);
        d.ring ({ w.x, w.y }, r, 1.0f + 3.5f * (1.0f - t), w.colour.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.35f).alpha (0.75f * a), true);
        d.softLight ({ w.x, w.y }, r * 1.25f, w.colour.alpha (0.30f * a));
    }
    std::erase_if (waves, [] (const Wave& w) { return w.age >= 0.62f; });
    for (auto& p : sparks)
    {
        p.age += (float) dt;
        const auto drag = (float) std::exp (-2.6 * dt);
        p.vx *= drag;
        p.vy = p.vy * drag + (float) (260.0 * dt);
        const Pt from { p.x, p.y };
        p.x += p.vx * (float) dt;
        p.y += p.vy * (float) dt;
        const float a = std::clamp (1.0f - p.age / p.life, 0.0f, 1.0f);
        if (a <= 0.0f)
            continue;
        const auto c = p.colour.mix ({ 1.0f, 1.0f, 1.0f, 1.0f }, 0.4f * a).alpha (a);
        d.line ({ from.x - 0.02f * p.vx, from.y - 0.02f * p.vy }, { p.x, p.y }, p.size, c, true);
        d.softLight ({ p.x, p.y }, 4.0f * p.size, c.alpha (0.5f));
    }
    std::erase_if (sparks, [] (const Spark& p) { return p.age >= p.life; });
    if (! waves.empty() || ! sparks.empty())
        moving = true;
}

} // namespace zygote::eq::ui
