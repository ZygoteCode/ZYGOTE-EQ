#include "UI/GraphScene.h"

#include "Parameters/ValueText.h"
#include "UI/Theme.h"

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
    constexpr Rgba kInk { 0.80f, 0.87f, 1.00f, 1.0f }, kWhite { 1.0f, 1.0f, 1.0f, 1.0f };
    constexpr Rgba kGlassTop { 0.135f, 0.152f, 0.190f, 0.97f }, kGlassBottom { 0.070f, 0.080f, 0.105f, 0.97f };
    constexpr float kTau = 6.2831853f;

    float smooth (float x) noexcept
    {
        x = std::clamp (x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    void powerIcon (DrawList& d, float x, float y, float r, float t, Rgba c)
    {
        d.arc ({ x, y + 0.5f }, r, t, -0.25f * kTau + 0.75f, 0.75f * kTau - 0.75f, c);
        d.line ({ x, y - r - 0.8f }, { x, y - 0.5f }, t, c);
    }
    void crossIcon (DrawList& d, float x, float y, float r, float t, Rgba c)
    {
        d.line ({ x - r, y - r }, { x + r, y + r }, t, c);
        d.line ({ x - r, y + r }, { x + r, y - r }, t, c);
    }
    void headphoneIcon (DrawList& d, float x, float y, float r, float t, Rgba c)
    {
        d.arc ({ x, y + 1.0f }, r, t, 0.5f * kTau - 0.25f, kTau + 0.25f, c);
        d.roundedRect (x - r - 1.6f, y + 0.6f, 3.6f, 6.0f, 1.6f, c, c);
        d.roundedRect (x + r - 2.0f, y + 0.6f, 3.6f, 6.0f, 1.6f, c, c);
    }
} // namespace

void GraphScene::drawHud (double dt, const GraphState& s)
{
    const bool wanted = s.hud && ! s.hudItems.empty();
    ease (hudAlpha, wanted ? 1.0f : 0.0f, dt, wanted ? 0.045 : 0.06);
    if (wanted)
    {
        const auto k = motion ? (float) std::exp (-dt / 0.028) : 0.0f;
        const auto b = s.hudBox;
        if (hudAlpha < 0.06f || hudBox.getWidth() < 1.0f)
            hudBox = b;
        // The box glides after the point; its size changes at once, so the items are always inside.
        hudBox = { b.getX() + (hudBox.getX() - b.getX()) * k, b.getY() + (hudBox.getY() - b.getY()) * k, b.getWidth(), b.getHeight() };
        if (std::abs (hudBox.getX() - b.getX()) + std::abs (hudBox.getY() - b.getY()) > 0.15f)
            moving = true;
        else
            hudBox = b;
        hudItems = s.hudItems;
        hudBand = s.focus;
        hudColour = s.focus >= 0 ? colourAt (bands[(std::size_t) s.focus].shown.frequency) : kInk;
    }
    if (hudAlpha <= 0.01f)
        return;
    const float a = smooth (hudAlpha), dy = (1.0f - a) * 7.0f;
    const auto box = hudBox.translated (0.0f, dy);
    const float x = box.getX(), y = box.getY(), w = box.getWidth(), h = box.getHeight();
    out->scene.softLight ({ box.getCentreX(), box.getCentreY() }, 0.62f * w, hudColour.alpha (0.05f * a));
    out->glass.roundedRect (x - 4.0f, y - 2.0f, w + 8.0f, h + 9.0f, 14.0f, Rgba { 0.0f, 0.0f, 0.0f, 0.20f * a }, Rgba { 0.0f, 0.0f, 0.0f, 0.34f * a });
    out->glass.roundedRect (x, y, w, h, 11.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
    auto& d = out->overlay;
    d.roundedFrame (x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, 10.5f, 1.0f, hudColour.mix (kWhite, 0.45f).alpha (0.26f * a));
    d.roundedRect (x + 14.0f, y - 0.5f, w - 28.0f, 2.0f, 1.0f, hudColour.alpha (0.95f * a), hudColour.alpha (0.95f * a));

    for (std::size_t i = 0; i < hudItems.size(); ++i)
    {
        const auto& item = hudItems[i];
        const auto b = item.box.translated (x, y);
        const bool hot = wanted && (int) i == s.hudHot;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        if (hot && item.kind != HudKind::Trace)
            d.roundedRect (b.getX() + 1.0f, b.getY() + 1.0f, b.getWidth() - 2.0f, b.getHeight() - 2.0f, 6.0f, kWhite.alpha (0.13f * a), kWhite.alpha (0.08f * a));
        const auto bright = kWhite.alpha ((hot ? 1.0f : 0.93f) * a), quiet = kInk.alpha ((hot ? 0.95f : 0.66f) * a);
        const float base = cy + 4.6f;
        switch (item.kind)
        {
            case HudKind::Frequency:
            case HudKind::Gain:
            case HudKind::Q:
                d.text (Font::Strong, item.text, cx, base + 0.4f, bright, Align::Centre);
                break;
            case HudKind::Shape:
            {
                const auto shape = item.value >= 0 && item.value < kNumBandShapes ? static_cast<BandShape> (item.value) : BandShape::Bell;
                drawShapeIcon (d, shape, b.getX() + 17.0f, cy, 21.0f, 13.0f, 1.7f, hudColour.mix (kWhite, hot ? 0.75f : 0.45f).alpha (a));
                d.text (Font::Small, item.text, b.getX() + 33.0f, base - 0.4f, bright);
                break;
            }
            case HudKind::Power: powerIcon (d, cx, cy, 5.2f, 1.7f, item.on ? hudColour.mix (kWhite, 0.45f).alpha (a) : kInk.alpha ((hot ? 0.8f : 0.40f) * a)); break;
            case HudKind::Solo:
            {
                // What is heard: the band, what makes it move (an ear to the left), what it changes (a triangle).
                const auto ink = item.on ? Rgba { 1.0f, 0.86f, 0.35f, a } : quiet;
                const auto mode = static_cast<Listening::Mode> (item.value);
                headphoneIcon (d, cx, cy - 1.0f, 5.4f, 1.6f, ink);
                if (mode == Listening::Mode::Trigger)
                    d.disc ({ cx, cy + 2.4f }, 1.9f, ink);
                else if (mode == Listening::Mode::Change)
                    d.triangle ({ cx - 2.6f, cy + 4.4f }, { cx, cy - 0.2f }, { cx + 2.6f, cy + 4.4f }, ink, ink, ink);
                break;
            }
            case HudKind::Trace:
                if (hudBand >= 0)
                    drawTrace (b, hudBand, a);
                break;
            case HudKind::Delete: crossIcon (d, cx, cy, 4.2f, 1.6f, hot ? Rgba { 1.0f, 0.42f, 0.40f, a } : quiet); break;
            case HudKind::Range:
            case HudKind::Spectral:
            case HudKind::Update:
                d.text (Font::Small, item.text, cx, base - 0.4f, item.on ? hudColour.mix (kWhite, 0.45f).alpha (a) : quiet, Align::Centre);
                break;
            case HudKind::Sidechain:
                d.text (Font::Small, item.text, cx, base - 0.4f, item.on ? Rgba { 1.0f, 0.86f, 0.35f, a } : quiet, Align::Centre);
                break;
            default: d.text (Font::Small, item.text, cx, base - 0.4f, item.kind == HudKind::Note ? quiet : kInk.mix (kWhite, 0.5f).alpha ((hot ? 1.0f : 0.80f) * a), Align::Centre); break;
        }
    }
}

void GraphScene::drawTrace (juce::Rectangle<float> box, int band, float a)
{
    // Level (filled), threshold (line), what the band did (from the top, over its range): the last four and a half seconds.
    auto& d = out->overlay;
    const auto& t = traces[(std::size_t) band];
    const auto& v = bands[(std::size_t) band];
    const auto b = box.reduced (4.0f, 2.0f);
    const float x0 = b.getX(), w = b.getWidth(), top = b.getY(), h = b.getHeight(), bottom = b.getBottom();
    d.roundedRect (x0, top, w, h, 4.0f, Rgba { 0.0f, 0.0f, 0.0f, 0.30f * a }, Rgba { 0.0f, 0.0f, 0.0f, 0.42f * a });
    constexpr int n = Trace::kPoints;
    // The scale follows the level: 36 dB, with the loudest moment near the top and room for the start line.
    float high = -200.0f;
    for (int i = 0; i < n; ++i)
        high = std::max (high, t.level[(std::size_t) i]);
    if (high < -100.0f)
        return;
    const float start1 = t.start[(std::size_t) traceAt], ceiling = std::max (high + 3.0f, std::min (start1 + 3.0f, high + 15.0f)), span = 36.0f, range = (float) std::max (0.5, std::abs (v.shown.rangeDb * shownParameters.scale));
    std::vector<Pt> level, start, action;
    std::vector<float> floor, roof;
    const auto y = [&] (float db) { return std::clamp (bottom - h * (db - ceiling + span) / span, top, bottom); };
    for (int i = 0; i < n; ++i)
    {
        const auto k = (std::size_t) ((traceAt + 1 + i) % n);
        const float x = x0 + w * (float) i / (float) (n - 1);
        level.push_back ({ x, y (t.level[k]) });
        floor.push_back (bottom);
        if (t.start[k] > -100.0f)
            start.push_back ({ x, y (t.start[k]) });
        action.push_back ({ x, top + (h - 3.0f) * std::clamp (std::abs (t.action[k]) / range, 0.0f, 1.0f) });
        roof.push_back (top);
    }
    const auto c = hudColour;
    std::vector<Rgba> fill ((std::size_t) n), low ((std::size_t) n), done ((std::size_t) n), none ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const auto k = (std::size_t) i;
        const float age = 0.25f + 0.75f * (float) i / (float) (n - 1);
        fill[k] = c.mix (kInk, 0.55f).alpha (0.34f * age * a);
        low[k] = c.mix (kInk, 0.55f).alpha (0.10f * age * a);
        done[k] = c.alpha (0.62f * age * a);
        none[k] = c.alpha (0.18f * age * a);
    }
    d.between (level.data(), floor.data(), n, fill.data(), low.data());
    d.between (action.data(), roof.data(), n, done.data(), none.data());
    if (start.size() > 1)
    {
        const auto ink = kWhite.alpha (0.55f * a);
        d.dashes (start.data(), (int) start.size(), 1.0f, 3.0f, 3.0f, 0.0f, ink);
    }
    const auto ink = c.mix (kWhite, 0.45f).alpha (0.95f * a);
    d.line (action.data(), n, 1.3f, &ink, false);
    if (std::abs (v.actionDb) > 0.05f)
        d.text (Font::Tiny, text::decibels (v.actionDb), x0 + w - 5.0f, bottom - 4.0f, kWhite.alpha (0.9f * a), Align::Right);
}

void GraphScene::drawWheel (double, double dt, const GraphState& s)
{
    if (s.wheel)
    {
        wheelItems = s.wheelItems;
        wheelAt = s.wheelAt;
        wheelTitle = s.wheelTitle;
        wheelDetail = s.wheelDetail;
    }
    if (motion)
        moving = wheelOpen.step (s.wheel ? 1.0f : 0.0f, dt, s.wheel ? 3.6f : 6.5f, s.wheel ? 0.70f : 1.0f) || moving;
    else
        wheelOpen.x = s.wheel ? 1.0f : 0.0f;
    const float t = wheelOpen.x;
    if (t <= 0.02f)
    {
        wheelHover.clear();
        return;
    }
    const float a = std::clamp (t * 1.2f, 0.0f, 1.0f), k = 0.70f + 0.30f * t;
    const auto c = wheelAt;
    auto& g = out->glass;
    auto& d = out->overlay;
    g.disc (c, (WheelShape::outer + 90.0f) * k, Rgba { 0.0f, 0.0f, 0.0f, 0.66f * a }, Rgba { 0.0f, 0.0f, 0.0f, 0.0f });
    wheelHover.resize (wheelItems.size(), 0.0f);
    const auto tone = s.wheelBand >= 0 && s.wheelBand < kNumBands ? colourAt (bands[(std::size_t) s.wheelBand].shown.frequency) : colourAt (plane.hz (c.x));
    for (std::size_t i = 0; i < wheelItems.size(); ++i)
    {
        const auto& item = wheelItems[i];
        ease (wheelHover[i], s.wheel && (int) i == s.wheelHot ? 1.0f : 0.0f, dt, 0.035);
        const float hot = wheelHover[i];
        const float r0 = (item.ring == 0 ? WheelShape::inner : WheelShape::outerFrom) * k, r1 = (item.ring == 0 ? WheelShape::middle : WheelShape::outer) * k + 5.0f * hot;
        const float gap = 1.5f / (0.5f * (r0 + r1));
        const auto body = item.on ? Rgba { 0.16f, 0.18f, 0.22f, 1.0f }.mix (tone, 0.34f) : Rgba { 0.115f, 0.130f, 0.165f, 1.0f };
        g.sector (c, r0, r1, item.from + gap, item.to - gap, body.mix (tone, 0.62f * hot).alpha ((item.enabled ? 0.965f : 0.80f) * a));
        if (item.on || hot > 0.02f)
            d.arc (c, r1 - 1.4f, 2.4f, item.from + gap, item.to - gap, tone.mix (kWhite, 0.35f).alpha (std::max (hot, item.on ? 0.85f : 0.0f) * a));
        const float mid = 0.5f * (item.from + item.to), r = 0.5f * (r0 + r1);
        const float x = c.x + r * std::cos (mid), y = c.y + r * std::sin (mid);
        const auto ink = kWhite.alpha ((item.enabled ? 0.82f + 0.18f * std::max (hot, item.on ? 1.0f : 0.0f) : 0.28f) * a);
        if (item.action == WheelAction::Shape)
        {
            const float w = 27.0f + 4.0f * hot;
            drawShapeIcon (d, static_cast<BandShape> (item.value), x, y, w * k, 0.62f * w * k, 1.9f, ink.mix (tone.alpha (ink.a), 0.0f));
        }
        else
            d.text (Font::Small, item.label, x, y + 4.4f, ink, Align::Centre);
    }
    g.disc (c, WheelShape::hole * k, Rgba { 0.075f, 0.085f, 0.110f, 0.985f * a });
    d.ring (c, WheelShape::hole * k, 1.0f, tone.mix (kWhite, 0.3f).alpha (0.38f * a));
    d.text (Font::Strong, wheelTitle, c.x, c.y + 5.0f, kWhite.alpha (a), Align::Centre);
    if (wheelDetail.isNotEmpty())
    {
        const float w = d.textWidth (Font::Small, wheelDetail) + 26.0f, y = c.y + WheelShape::outer * k + 34.0f > s.height - 8.0f ? c.y - WheelShape::outer * k - 38.0f : c.y + WheelShape::outer * k + 14.0f;
        const float x = std::clamp (c.x - 0.5f * w, 6.0f, s.width - w - 6.0f);
        g.roundedRect (x, y, w, 24.0f, 12.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
        d.text (Font::Small, wheelDetail, x + 0.5f * w, y + 16.0f, kInk.mix (kWhite, 0.4f).alpha (a), Align::Centre);
    }
}

void GraphScene::drawMeters (double, double dt, const GraphState& s)
{
    if (s.meter.isEmpty())
        return;
    if (s.meterResets != meterResets)
    {
        meterResets = s.meterResets;
        peakDb = -120.0f;
    }
    auto& d = out->scene;
    const auto m = s.meter;
    d.rectSides (m.getX() - 10.0f, m.getY(), 10.0f, m.getHeight(), { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.30f });
    d.rect (m.getX(), m.getY(), m.getWidth(), m.getHeight(), { 0.0f, 0.0f, 0.0f, 0.30f });
    const float top = m.getY() + 30.0f, bottom = m.getBottom() - 34.0f, span = bottom - top;
    constexpr float kTop = 6.0f, kLow = -60.0f;
    // A little more room for the loud part.
    auto y = [&] (float db) {
        const float t = std::clamp ((db - kLow) / (kTop - kLow), 0.0f, 1.0f);
        return bottom - span * t * (0.55f + 0.45f * t);
    };
    const auto low = Rgba::of (colours::meterLow), mid = Rgba::of (colours::meterMid), high = Rgba::of (colours::meterHigh);
    auto tone = [&] (float db) { return db > -1.0f ? high : (db > -9.0f ? mid.mix (high, smooth ((db + 9.0f) / 8.0f)) : low.mix (mid, smooth ((db + 24.0f) / 15.0f))); };
    auto bar = [&] (float x, float w, int channel, bool output) {
        const float level = meterDb[(std::size_t) channel], hold = meterHold[(std::size_t) channel];
        d.roundedRect (x, top - 1.0f, w, span + 2.0f, 1.5f, kWhite.alpha (0.045f), kWhite.alpha (0.045f));
        const float a = output ? 0.95f : 0.42f;
        float from = kLow;
        while (from < level)
        {
            const float to = std::min (level, from + 6.0f), y0 = y (to), y1 = y (from);
            d.rect (x, y0, w, y1 - y0, tone (to).alpha (a), tone (from).alpha (a));
            from = to;
        }
        if (output && level > kLow + 2.0f)
            d.softLight ({ x + 0.5f * w, y (level) }, 13.0f, tone (level).alpha (0.55f));
        if (hold > kLow)
            d.rect (x, y (hold) - 1.0f, w, 1.6f, tone (hold).mix (kWhite, 0.3f).alpha (output ? 1.0f : 0.6f));
    };
    // Input at the left, the scale, output at the right; the half under the hand is lit: each one sets its own gain.
    const float right = m.getRight() - 7.0f, left = m.getX() + 6.0f;
    ease (inputHover, s.hoverPart == Part::MeterIn ? 1.0f : 0.0f, dt, 0.05);
    ease (outputHover, s.hoverPart == Part::Meter ? 1.0f : 0.0f, dt, 0.05);
    if (inputHover > 0.01f)
        d.roundedRect (left - 3.0f, top - 5.0f, 15.0f, span + 10.0f, 4.0f, kWhite.alpha (0.10f * inputHover), kWhite.alpha (0.05f * inputHover));
    if (outputHover > 0.01f)
        d.roundedRect (right - 20.0f, top - 5.0f, 23.0f, span + 10.0f, 4.0f, kWhite.alpha (0.10f * outputHover), kWhite.alpha (0.05f * outputHover));
    bar (right - 8.0f, 8.0f, 3, true);
    bar (right - 17.0f, 8.0f, 2, true);
    bar (left, 4.0f, 0, false);
    bar (left + 5.0f, 4.0f, 1, false);
    for (const int db : { 0, -6, -12, -24, -36, -48 })
        d.text (Font::Tiny, db == 0 ? juce::String ("0") : juce::String::charToString (0x2212) + juce::String (-db), right - 20.0f, y ((float) db) + 4.0f, kInk.alpha (db == 0 ? 0.55f : 0.34f), Align::Right);
    if (std::abs (settings.inputGainDb) > 0.04)
        d.text (Font::Tiny, juce::String (settings.inputGainDb > 0.0 ? "+" : juce::String::charToString (0x2212)) + juce::String (std::abs (settings.inputGainDb), 1), left + 4.5f, m.getY() + 19.0f, kInk.alpha (0.90f), Align::Centre);
    const bool over = peakDb > 0.0f;
    const auto peakText = peakDb > -100.0f ? (peakDb < 0.0f ? juce::String::charToString (0x2212) : juce::String()) + juce::String (std::abs (peakDb), 1) : juce::String::charToString (0x2212) + juce::String::charToString (0x221e);
    d.text (Font::Small, peakText, right - 9.0f, m.getY() + 19.0f, over ? high.bright (1.15f) : kWhite.alpha (0.80f), Align::Centre);
    if (over)
        d.softLight ({ right - 9.0f, m.getY() + 15.0f }, 30.0f, high.alpha (0.45f));
    d.text (Font::Small, loudness > -70.0f ? juce::String::charToString (0x2212) + juce::String (std::abs (loudness), 1) : juce::String ("--"), right - 13.0f, m.getBottom() - 16.0f, kWhite.alpha (0.80f), Align::Centre);
    d.text (Font::Tiny, "LUFS", right - 13.0f, m.getBottom() - 4.0f, kInk.alpha (0.42f), Align::Centre);

    // With the mouse on it: every reading.
    ease (meterAlpha, (s.hoverPart == Part::Meter || s.hoverPart == Part::MeterIn) && ! s.help && ! s.wheel ? 1.0f : 0.0f, dt, 0.05);
    if (meterAlpha <= 0.01f)
        return;
    const auto& r = processor.getMeters();
    auto lufs = [] (const std::atomic<float>& v, float gain) {
        const float x = v.load (std::memory_order_relaxed) + gain;
        return v.load (std::memory_order_relaxed) > -70.0f ? (x < 0.0f ? juce::String::charToString (0x2212) : juce::String ("+")) + juce::String (std::abs (x), 1) : juce::String ("--");
    };
    const float gainIn = (float) settings.inputGainDb; // like the bar beside it: what goes into the curve
    const juce::String minus = juce::String::charToString (0x2212);
    struct Line
    {
        juce::String name, in, out;
    };
    const Line lines[] { { "LUFS", "in", "out" }, { "momentary", lufs (r.inMomentary, gainIn), lufs (r.outMomentary, 0.0f) }, { "short term", lufs (r.inShortTerm, gainIn), lufs (r.outShortTerm, 0.0f) },
                         { "integrated", lufs (r.inIntegrated, gainIn), lufs (r.outIntegrated, 0.0f) }, { "true peak", {}, peakDb > -100.0f ? (peakDb < 0.0f ? minus : juce::String ("+")) + juce::String (std::abs (peakDb), 1) + " dB" : juce::String ("--") },
                         { "gain", text::decibels (settings.inputGainDb), text::decibels (settings.outputGainDb) }, { "auto gain", {}, live.gainComp == GainCompMode::Off ? juce::String ("off") : text::decibels (r.gainCompDb.load (std::memory_order_relaxed)) } };
    constexpr float kWidth = 196.0f, kRow = 19.0f;
    const float h = kRow * (float) std::size (lines) + 14.0f, x = m.getX() - kWidth - 10.0f, y0 = std::clamp (s.mouse.y - 0.5f * h, m.getY() + 6.0f, m.getBottom() - h - 6.0f), a = smooth (meterAlpha);
    out->glass.roundedRect (x, y0, kWidth, h, 11.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
    auto& o = out->overlay;
    o.roundedFrame (x + 0.5f, y0 + 0.5f, kWidth - 1.0f, h - 1.0f, 10.5f, 1.0f, kWhite.alpha (0.14f * a));
    for (std::size_t i = 0; i < std::size (lines); ++i)
    {
        const float base = y0 + 20.0f + kRow * (float) i;
        const bool head = i == 0;
        o.text (Font::Small, lines[i].name, x + 13.0f, base, kInk.alpha ((head ? 0.45f : 0.75f) * a));
        o.text (Font::Small, lines[i].in, x + 134.0f, base, (head ? kInk.alpha (0.45f) : kWhite.alpha (0.72f)).alpha (a), Align::Right);
        o.text (Font::Small, lines[i].out, x + kWidth - 13.0f, base, (head ? kInk.alpha (0.45f) : kWhite.alpha (0.96f)).alpha (a), Align::Right);
    }
}

void GraphScene::drawPiano (const GraphState& s)
{
    auto& d = out->scene;
    const float top = plane.bottom() + 22.0f, h = 22.0f, key = plane.pixelsPerOctave() / 12.0f, shown = smooth (reveal);
    static constexpr bool black[12] { false, true, false, true, false, false, true, false, true, false, true, false };
    // The keys that hold a point, and the one under the mouse.
    std::array<Rgba, 144> lit {};
    for (auto& c : lit)
        c.a = 0.0f;
    auto noteOf = [] (double f) { return juce::roundToInt (69.0 + 12.0 * std::log2 (f / 440.0)); };
    for (const auto& v : bands)
        if (v.present && v.active > 0.3f)
            if (const int note = noteOf (v.shown.frequency); note >= 0 && note < 144)
                lit[(std::size_t) note] = colourAt (v.shown.frequency).alpha (v.life);
    const int hover = s.mouseInside && s.mouse.x >= plane.left && s.mouse.x <= plane.right() ? noteOf (plane.hz (s.mouse.x)) : -1;
    d.rect (plane.left, top, plane.width, h, { 0.84f, 0.88f, 0.95f, 0.72f * shown }, { 0.68f, 0.72f, 0.80f, 0.72f * shown });
    for (int pass = 0; pass < 2; ++pass)
        for (int note = 0; note < 144; ++note)
        {
            const bool dark = black[note % 12];
            if (dark != (pass == 1))
                continue;
            const double f = 440.0 * std::exp2 ((note - 69) / 12.0);
            const float x = plane.x (f);
            // White keys reach the middle of the black ones next to them.
            float l = x - 0.5f * key, r = x + 0.5f * key;
            if (! dark)
            {
                l -= note > 0 && black[(note + 11) % 12] ? 0.5f * key : 0.0f;
                r += black[(note + 1) % 12] ? 0.5f * key : 0.0f;
            }
            if (r < plane.left || l > plane.right())
                continue;
            l = std::max (l, plane.left);
            r = std::min (r, plane.right());
            const float height = dark ? 0.62f * h : h;
            if (dark)
                d.rect (l, top, r - l, height, { 0.05f, 0.055f, 0.07f, 0.97f * shown }, { 0.10f, 0.11f, 0.14f, 0.97f * shown });
            else
                d.line ({ l, top }, { l, top + h }, 1.0f, { 0.08f, 0.09f, 0.11f, 0.85f * shown });
            if (lit[(std::size_t) note].a > 0.0f || note == hover)
            {
                const auto c = lit[(std::size_t) note].a > 0.0f ? lit[(std::size_t) note] : colourAt (f).alpha (0.65f);
                d.rect (l + 0.5f, top, r - l - 0.5f, height, c.alpha (0.55f), c.alpha (0.95f));
                d.softLight ({ x, top + 0.6f * height }, 20.0f, c.alpha (0.5f));
            }
            if (note % 12 == 0 && plane.pixelsPerOctave() > 44.0f && r - l > 4.0f && ! dark)
                d.text (Font::Tiny, "C" + juce::String (note / 12 - 1), 0.5f * (l + r) + 1.0f, top + h - 3.0f, { 0.05f, 0.06f, 0.09f, 0.85f * shown }, Align::Centre);
        }
}

void GraphScene::drawTexts (double now, double dt, const GraphState& s)
{
    auto& d = out->overlay;
    auto& g = out->glass;
    auto pill = [&] (const juce::String& t, float x, float y, Rgba ink, float a, Align align = Align::Centre, Font f = Font::Small) {
        const float w = d.textWidth (f, t) + 18.0f, h = 21.0f;
        const float left = align == Align::Centre ? x - 0.5f * w : (align == Align::Right ? x - w : x);
        g.roundedRect (left, y, w, h, 0.5f * h, kGlassTop.alpha (a), kGlassBottom.alpha (a));
        d.text (f, t, left + 0.5f * w, y + 14.8f, ink.alpha (a), Align::Centre);
        return juce::Rectangle<float> (left, y, w, h);
    };

    // Flags on the two scales: where the mouse, or the point it holds, is.
    const bool free = s.mouseInside && plane.contains (s.mouse.x, s.mouse.y) && ! s.offer.duel && s.hoverPart != Part::Card && ! s.wheel && s.hoverPart != Part::Hud && ! s.help;
    ease (flagAlpha, free ? 1.0f : 0.0f, dt, 0.05);
    if (flagAlpha > 0.01f && plane.contains (light.x, light.y))
    {
        float x = s.mouse.x, y = s.mouse.y;
        double f = plane.hz (x), db = plane.db (y);
        const bool onNode = s.hoverPart == Part::Node && s.hoverBand >= 0 && bands[(std::size_t) std::max (0, s.hoverBand)].present;
        if (onNode)
        {
            const auto& v = bands[(std::size_t) s.hoverBand];
            const auto at = nodeAt (s.hoverBand);
            f = v.shown.frequency;
            db = pointDb (v);
            x = at.x;
            y = at.y;
        }
        else if (s.ghost)
        {
            f = ghostBand.frequency;
            db = drawnCurveDb (f);
            x = plane.x (f);
            y = curveY ((float) db);
        }
        const auto c = colourAt (f).mix (kWhite, 0.55f);
        out->scene.line ({ x, y }, { x, plane.bottom() }, 1.0f, c.alpha (0.20f * flagAlpha));
        out->scene.line ({ x, y }, { plane.right(), y }, 1.0f, c.alpha (0.13f * flagAlpha));
        const auto t = text::hertz (f) + "   " + text::note (f, false);
        const float half = 0.5f * (d.textWidth (Font::Small, t) + 18.0f);
        pill (t, std::clamp (x, plane.left + half + 2.0f, plane.right() - half - 2.0f), plane.bottom() + 0.5f, c, flagAlpha);
        pill (text::decibels (db), plane.right() - 2.0f, std::clamp (y - 10.5f, plane.top, plane.bottom() - 22.0f), c, flagAlpha, Align::Right);
    }

    // A short message.
    const bool notice = s.notice.isNotEmpty() && now < s.noticeUntil;
    if (notice)
    {
        noticeText = s.notice;
        moving = true;
    }
    ease (noticeAlpha, notice ? 1.0f : 0.0f, dt, 0.07);
    if (noticeAlpha > 0.01f)
    {
        const float a = smooth (noticeAlpha), w = d.textWidth (Font::Strong, noticeText) + 34.0f, x = plane.left + 0.5f * plane.width, y = plane.top + 16.0f - 8.0f * (1.0f - a);
        g.roundedRect (x - 0.5f * w, y, w, 30.0f, 15.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
        d.roundedFrame (x - 0.5f * w, y, w, 30.0f, 15.0f, 1.0f, kWhite.alpha (0.16f * a));
        d.text (Font::Strong, noticeText, x, y + 20.0f, kWhite.alpha (a), Align::Centre);
    }

    // What is being heard instead of the mix.
    if (listenShade > 0.01f && s.listening.mode != Listening::Mode::Off)
    {
        const auto& l = s.listening;
        juce::String t = l.mode == Listening::Mode::Delta ? juce::String ("listening to what the equalizer changes") : "listening around " + text::hertz (l.frequency);
        double f = l.frequency, q = l.q;
        const bool one = l.band >= 0 && (l.mode == Listening::Mode::Band || l.mode == Listening::Mode::Trigger || l.mode == Listening::Mode::Change);
        if (one)
        {
            const auto& b = bands[(std::size_t) l.band].shown;
            const auto place = text::hertz (b.frequency);
            t = l.mode == Listening::Mode::Band ? "listening to the band at " + place
                                                : (l.mode == Listening::Mode::Trigger ? "listening to what moves the band at " + place : "listening to what the band at " + place + " changes");
            f = b.frequency;
            q = b.q;
            if (l.mode == Listening::Mode::Trigger && detectsElsewhere (b))
            {
                f = detectionHz (b);
                q = qFromEdgeRatio (std::sqrt (std::max (1.05, b.detectHighHz / b.detectLowHz)));
            }
        }
        if (l.mode != Listening::Mode::Delta && l.mode != Listening::Mode::Change)
        {
            const double r = edgeRatio (std::max (0.3, q));
            const float x0 = std::max (plane.left, plane.x (f / r)), x1 = std::min (plane.right(), plane.x (f * r));
            const Rgba dark { 0.0f, 0.0f, 0.0f, 0.46f * listenShade };
            out->scene.rect (plane.left, plane.top, std::max (0.0f, x0 - 30.0f - plane.left), plane.height, dark, dark);
            out->scene.rectSides (std::max (plane.left, x0 - 30.0f), plane.top, x0 - std::max (plane.left, x0 - 30.0f), plane.height, dark, dark.alpha (0.0f));
            out->scene.rectSides (x1, plane.top, std::min (plane.right(), x1 + 30.0f) - x1, plane.height, dark.alpha (0.0f), dark);
            out->scene.rect (std::min (plane.right(), x1 + 30.0f), plane.top, std::max (0.0f, plane.right() - x1 - 30.0f), plane.height, dark, dark);
        }
        pill (t, plane.left + 0.5f * plane.width, plane.top + 14.0f, Rgba { 1.0f, 0.86f, 0.35f, 1.0f }, listenShade);
    }
    else if (bypassShade > 0.01f)
        pill ("bypassed: the sound passes untouched", plane.left + 0.5f * plane.width, plane.top + 14.0f, kInk, bypassShade);
    if (s.learning.isNotEmpty())
        pill (s.learning, plane.left + 0.5f * plane.width, plane.top + 42.0f, Rgba { 0.55f, 0.90f, 1.0f, 1.0f }, 1.0f);
    if (s.externalName.isNotEmpty() && s.externalHz.size() > 1)
        out->scene.text (Font::Tiny, s.externalName, plane.left + 40.0f, plane.top + 16.0f, { 1.0f, 0.70f, 0.58f, 0.85f });

    if (s.options.hints && s.hint.isNotEmpty() && ! s.help)
        out->scene.text (Font::Small, s.hint, plane.left + 0.5f * plane.width, s.hintY, kInk.alpha (0.58f * smooth (reveal) * (1.0f - noticeAlpha) * (1.0f - listenShade) * (1.0f - bypassShade)), Align::Centre);

    if (s.rubberOn)
    {
        const auto r = s.rubber;
        g.roundedRect (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 4.0f, { 0.35f, 0.55f, 0.75f, 0.20f }, { 0.35f, 0.55f, 0.75f, 0.20f });
        d.roundedFrame (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 4.0f, 1.0f, kInk.alpha (0.75f));
    }
}

void GraphScene::drawHelp (double dt, const GraphState& s)
{
    ease (helpAlpha, s.help ? 1.0f : 0.0f, dt, 0.06);
    if (helpAlpha <= 0.01f)
        return;
    struct Line
    {
        const char* what;
        const char* does;
    };
    struct Block
    {
        const char* title;
        std::initializer_list<Line> lines;
    };
    static const Block left[] {
        { "CREATE",
          { { "Double-click the graph", "a new band; its shape follows the place" },
            { "Pull the curve", "a new bell that follows the hand" },
            { "Alt + pull the curve", "a bell that moves with the music" },
            { "Pull a peak of the spectrum", "a cut as wide as that peak" },
            { "D, then draw", "a curve by hand: the bands follow it" } } },
        { "SHAPE",
          { { "Drag a point", "frequency and gain (cuts: resonance)" },
            { "Wheel", "width of a band, slope of a cut" },
            { "Ctrl + wheel", "gain" },
            { "Side handles", "width" },
            { "Shift, Alt while dragging", "fine steps, one direction only" },
            { "Right-click", "a round menu: shape, placement and more" },
            { "Double-click a point or a value", "type it: 2k, A4, +3.5" } } },
        { "SELECT",
          { { "Click, Ctrl + click, drag a box", "one, more, all inside the box" },
            { "Ctrl + A, C, X, V, D", "all, copy, cut, paste, duplicate" },
            { "Alt + click", "switch a band off and on" },
            { "Delete, or drop it outside", "remove" },
            { "Enter, Esc on a proposal", "keep it, drop it" } } },
    };
    static const Block right[] {
        { "MOVE WITH THE MUSIC",
          { { "Arrow handle, Alt + wheel", "how far a band moves" },
            { "Ctrl + Alt + wheel", "fixed gain turns into dynamic range" },
            { "Solid line on the spectrum", "where it starts to act" },
            { "Dashed line", "where its whole range is in use" },
            { "Sides of the zone", "what it listens to" },
            { "Right-click, Spectral", "only what stands out moves" } } },
        { "LISTEN",
          { { "Alt + hold on the empty graph", "only what is around the mouse" },
            { "Middle button on a point", "only what that band acts on" },
            { "Headphones, again and again", "the band, what moves it, what it changes" },
            { "Drop finished tracks on it", "it learns the sound you like" } } },
        { "VIEW",
          { { "Wheel on the frequency scale", "zoom; drag it to move" },
            { "Wheel on the gain scale", "from 3 to 30 dB" },
            { "Wheel on the meters", "input gain, output gain" },
            { "Double-click a scale", "the whole view again" },
            { "Ctrl + Z, Ctrl + Y", "undo, redo" },
            { "Wheel on the spectrum", "zoom, when no band is chosen" },
            { "H, or ?", "this page" } } },
    };
    auto& g = out->glass;
    auto& d = out->overlay;
    const float a = smooth (helpAlpha);
    g.rect (0.0f, 0.0f, s.width, s.height, Rgba { 0.015f, 0.018f, 0.028f, 0.88f * a });
    const float column = std::min (450.0f, 0.46f * s.width), gap = 36.0f, x0 = 0.5f * s.width - column - 0.5f * gap, x1 = 0.5f * s.width + 0.5f * gap;
    // As tall as it needs, closer together in a small window.
    const auto rows = [] (const Block* blocks, std::size_t count) {
        std::size_t n = 0;
        for (std::size_t b = 0; b < count; ++b)
            n += blocks[b].lines.size();
        return (float) n;
    };
    const float most = std::max (rows (left, std::size (left)), rows (right, std::size (right)));
    const float row = std::clamp ((s.height - 74.0f - 24.0f - 3.0f * 34.0f) / (most + 1.0f), 15.0f, 22.0f), gap2 = 0.9f * row, whole = 3.0f * (29.0f + gap2) + most * row;
    const float first = std::max (66.0f, 0.5f * (s.height - whole) + 26.0f);
    auto draw = [&] (const Block* blocks, std::size_t count, float x) {
        float y = first + (1.0f - a) * 14.0f;
        for (std::size_t b = 0; b < count; ++b)
        {
            const bool second = x > x1 - 1.0f;
            const auto tone = colourAt (b == 0 ? (second ? 2500.0 : 60.0) : (b == 1 ? (second ? 7000.0 : 400.0) : (second ? 14000.0 : 1100.0)));
            d.text (Font::Strong, blocks[b].title, x, y, tone.mix (kWhite, 0.25f).alpha (a));
            y += 9.0f;
            d.rectSides (x, y, column, 1.0f, tone.alpha (0.7f * a), tone.alpha (0.0f));
            y += 20.0f;
            for (const auto& l : blocks[b].lines)
            {
                d.text (Font::Body, l.what, x, y, kWhite.alpha (0.95f * a));
                d.text (Font::Body, l.does, x + 0.475f * column, y, kInk.alpha (0.72f * a));
                y += row;
            }
            y += gap2;
        }
    };
    if (first > 90.0f)
        d.text (Font::Title, "Everything happens on the graph", 0.5f * s.width, first - 32.0f, kWhite.alpha (a), Align::Centre);
    draw (left, std::size (left), x0);
    draw (right, std::size (right), x1);
}

} // namespace zygote::eq::ui
