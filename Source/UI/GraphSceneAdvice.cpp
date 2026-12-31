// The picture of the advice: proposed bands, the card with the choices, two sounds to choose from, the ribbon of a signature.

#include "UI/GraphScene.h"

#include "Parameters/ValueText.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
using namespace dsp;
using render::Font;
using render::Pt;
using render::Rgba;
using Align = render::DrawList::Align;
using Action = GraphOffer::Action;

namespace
{
    constexpr Rgba kInk { 0.80f, 0.87f, 1.00f, 1.0f }, kWhite { 1.0f, 1.0f, 1.0f, 1.0f }, kGold { 1.0f, 0.86f, 0.35f, 1.0f };
    constexpr Rgba kGlassTop { 0.135f, 0.152f, 0.190f, 0.97f }, kGlassBottom { 0.070f, 0.080f, 0.105f, 0.97f };
    constexpr float kTau = 6.2831853f;

    float smooth (float x) noexcept
    {
        x = std::clamp (x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }
} // namespace

void GraphScene::drawSound (const GraphState& s)
{
    // Where the tracks of a signature lie, laid over the spectrum at the same height as the music.
    const auto n = s.soundHz.size();
    if (n < 8 || post.levels().size() != spectrumHz.size())
        return;
    double sum = 0.0;
    int count = 0;
    for (std::size_t i = 0, k = 0; i < spectrumHz.size(); i += 4)
        if (const float f = spectrumHz[i]; f > 250.0f && f < 4000.0f && post.levels()[i] > -100.0f)
        {
            while (k + 1 < n && s.soundHz[k + 1] < f)
                ++k;
            sum += post.levels()[i] - 0.5f * (s.soundLow[k] + s.soundHigh[k]);
            ++count;
        }
    if (count > 10)
    {
        const float wanted = (float) (sum / count);
        soundShift = soundShift < -200.0f ? wanted : soundShift + 0.02f * (wanted - soundShift); // it does not dance with every beat
    }
    if (soundShift < -200.0f)
        return;
    auto& d = out->scene;
    pts.clear();
    pts2.clear();
    ys.clear();
    for (std::size_t i = 0; i < n; ++i)
    {
        const float x = plane.x (s.soundHz[i]), lift = s.options.lift (s.soundHz[i]) + soundShift;
        if (x < plane.left || x > plane.right())
            continue;
        const auto y = [&] (float db) { return std::clamp (plane.ySpectrum (db + lift), plane.top, plane.bottom()); };
        pts.push_back ({ x, y (s.soundHigh[i]) });
        pts2.push_back ({ x, y (s.soundLow[i]) });
        ys.push_back (pts2.back().y);
    }
    if (pts.size() < 2)
        return;
    const std::vector<Rgba> fill (pts.size(), kGold.alpha (0.13f));
    const auto line = kGold.alpha (0.42f);
    d.between (pts.data(), ys.data(), (int) pts.size(), fill.data(), fill.data());
    d.line (pts.data(), (int) pts.size(), 1.1f, &line, false);
    d.line (pts2.data(), (int) pts2.size(), 1.1f, &line, false);
    d.text (Font::Tiny, s.soundName, pts.front().x + 8.0f, pts.front().y - 6.0f, kGold.alpha (0.85f));
}

void GraphScene::drawOffer (double now, double dt, const GraphState& s)
{
    const bool on = s.offer.on;
    if (on)
        shownOffer = s.offer;
    ease (offerAlpha, on ? 1.0f : 0.0f, dt, on ? 0.07 : 0.05);
    if (offerAlpha <= 0.01f)
        return;
    const auto& o = shownOffer;
    const float a = smooth (offerAlpha);
    auto& d = out->overlay;
    auto& g = out->glass;
    const float beat = motion ? 0.5f + 0.5f * (float) std::sin (now * 3.6) : 0.5f;
    if (motion)
        moving = true;

    // The proposed bands: a dashed ring that turns, what it is about next to it.
    constexpr float kRing = 17.5f; // the largest a ring gets: the words do not move with its beat
    const auto pointOf = [this] (dsp::BandSettings b) {
        b.gainDb *= shownParameters.scale;
        return Pt { std::clamp (plane.x (b.frequency), plane.left + 6.0f, plane.right() - 6.0f), std::clamp (plane.y (pointLevelDb (b)), plane.top + 3.0f, plane.bottom() - 3.0f) };
    };
    std::vector<juce::Rectangle<float>> taken { o.box.expanded (6.0f) };
    for (const auto& item : o.items)
    {
        const auto at = pointOf (item.band);
        taken.push_back ({ at.x - kRing, at.y - kRing, 2.0f * kRing, 2.0f * kRing });
    }
    const auto free = [&] (juce::Rectangle<float> r) {
        return r.getY() > plane.top + 26.0f && r.getBottom() < plane.bottom() - 2.0f && std::none_of (taken.begin(), taken.end(), [&r] (const auto& t) { return t.intersects (r); });
    };
    for (std::size_t i = 0; i < o.items.size(); ++i)
    {
        const auto& item = o.items[i];
        const auto at = pointOf (item.band);
        const auto c = colourAt (item.band.frequency);
        const bool hot = (int) i == o.hotItem, heard = item.kept && o.after;
        const float strength = a * (item.kept ? 1.0f : 0.45f), r = 15.0f + (heard ? 1.6f * beat : 0.0f) + (hot ? 2.5f : 0.0f);
        d.softLight (at, r * 1.9f, c.alpha ((heard ? 0.42f : 0.16f) * strength));
        if (! heard)
            d.disc (at, 5.0f, Rgba { 0.03f, 0.04f, 0.055f, 0.85f * strength }, Rgba { 0.03f, 0.04f, 0.055f, 0.85f * strength });
        const float turn = motion ? (float) std::fmod (now * 0.7, kTau) : 0.0f;
        for (int k = 0; k < 8; ++k)
            d.arc (at, r, 1.7f, turn + kTau * (float) k / 8.0f, turn + kTau * ((float) k + 0.58f) / 8.0f, c.mix (kWhite, item.kept ? 0.55f : 0.1f).alpha (strength));
        if (hot)
            d.ring (at, r + 4.0f, 1.2f, kWhite.alpha (0.8f * a));

        const float w = std::max (d.textWidth (Font::Small, item.title), hot ? d.textWidth (Font::Small, item.detail) : 0.0f), h = hot ? 31.0f : 16.0f;
        // Above it, below it, beside it, then further away: the first place that covers no point and no other words.
        juce::Rectangle<float> label;
        const auto fits = [&] (float x, float y) {
            label = { std::clamp (x, plane.left + 6.0f, std::max (plane.left + 6.0f, plane.right() - w - 6.0f)), y, w, h };
            return free (label.expanded (4.0f, 1.0f));
        };
        bool found = false;
        for (const float away : { kRing + 6.0f, kRing + 24.0f, kRing + 42.0f, kRing + 60.0f })
        {
            found = fits (at.x - 0.5f * w, at.y - away - h) || fits (at.x - 0.5f * w, at.y + away) || (away < kRing + 10.0f && (fits (at.x + away, at.y - 0.5f * h) || fits (at.x - away - w, at.y - 0.5f * h)));
            if (found)
                break;
        }
        if (! found)
            (void) fits (at.x - 0.5f * w, at.y - kRing - 6.0f - h);
        taken.push_back (label.expanded (5.0f, 1.0f));
        if (hot)
            g.roundedRect (label.getX() - 9.0f, label.getY() - 5.0f, w + 18.0f, h + 9.0f, 8.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
        else
            g.roundedRect (label.getX() - 6.0f, label.getY() - 2.0f, w + 12.0f, h + 4.0f, 7.0f, Rgba { 0.02f, 0.025f, 0.035f, 0.60f * strength }, Rgba { 0.02f, 0.025f, 0.035f, 0.60f * strength });
        d.text (Font::Small, item.title, label.getCentreX(), label.getY() + 12.4f, c.mix (kWhite, 0.72f).alpha (strength), Align::Centre);
        if (! item.kept)
            d.line ({ label.getCentreX() - 0.5f * d.textWidth (Font::Small, item.title), label.getY() + 8.0f }, { label.getCentreX() + 0.5f * d.textWidth (Font::Small, item.title), label.getY() + 8.0f }, 1.0f, kInk.alpha (0.6f * a));
        if (hot)
            d.text (Font::Small, item.detail, label.getCentreX(), label.getY() + 27.8f, kInk.alpha (0.88f * a), Align::Centre);
    }

    // The card.
    const auto box = o.box.translated (0.0f, (1.0f - a) * -8.0f);
    g.roundedRect (box.getX() - 5.0f, box.getY() - 2.0f, box.getWidth() + 10.0f, box.getHeight() + 10.0f, 16.0f, Rgba { 0.0f, 0.0f, 0.0f, 0.22f * a }, Rgba { 0.0f, 0.0f, 0.0f, 0.36f * a });
    g.roundedRect (box.getX(), box.getY(), box.getWidth(), box.getHeight(), 13.0f, kGlassTop.alpha (a), kGlassBottom.alpha (a));
    d.roundedFrame (box.getX() + 0.5f, box.getY() + 0.5f, box.getWidth() - 1.0f, box.getHeight() - 1.0f, 12.5f, 1.0f, kWhite.alpha (0.18f * a));
    float left = box.getRight();
    for (const auto& b : o.buttons)
        left = std::min (left, b.box.getX());
    const bool beside = ! o.duel && box.getHeight() < 60.0f;
    const float words = beside ? 0.5f * (box.getX() + left) + 2.0f : box.getCentreX();
    const bool one = o.detail.isEmpty();
    d.text (Font::Strong, o.title, words, box.getY() + (o.duel ? 30.0f : (one && beside ? 30.0f : 22.0f)), kWhite.alpha (a), Align::Centre);
    if (! one)
        d.text (Font::Small, o.detail, words, box.getY() + (o.duel ? 49.0f : 39.0f), kInk.alpha (0.82f * a), Align::Centre);

    for (std::size_t i = 0; i < o.buttons.size(); ++i)
    {
        const auto& b = o.buttons[i];
        const auto r = b.box.translated (0.0f, (1.0f - a) * -8.0f);
        const bool hot = on && (int) i == o.hotButton;
        if (b.action == Action::A || b.action == Action::B)
        {
            const auto tone = b.action == Action::A ? colourAt (220.0) : colourAt (3200.0);
            if (b.on)
                d.softLight ({ r.getCentreX(), r.getCentreY() }, 0.75f * r.getWidth(), tone.alpha (0.22f * a));
            g.roundedRect (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 14.0f, Rgba { 0.10f, 0.115f, 0.145f, a }.mix (tone, b.on ? 0.30f : 0.05f), Rgba { 0.06f, 0.07f, 0.09f, a }.mix (tone, b.on ? 0.18f : 0.02f));
            d.roundedFrame (r.getX() + 0.5f, r.getY() + 0.5f, r.getWidth() - 1.0f, r.getHeight() - 1.0f, 13.5f, b.on ? 2.0f : 1.0f, tone.mix (kWhite, 0.4f).alpha ((b.on ? 0.95f : 0.35f) * a));
            d.text (Font::Title, b.label, r.getCentreX(), r.getCentreY() - 2.0f, kWhite.alpha ((b.on ? 1.0f : 0.7f) * a), Align::Centre);
            if (b.on)
            {
                // It is playing: bars that move with the level.
                const float level = std::clamp ((meterDb[2] + 48.0f) / 48.0f, 0.0f, 1.0f);
                for (int k = 0; k < 9; ++k)
                {
                    const float phase = (float) (now * (5.0 + 1.3 * (k % 4)) + k * 1.7), h = 4.0f + 20.0f * level * (motion ? 0.45f + 0.55f * std::abs (std::sin (phase)) : 0.7f), x = r.getCentreX() + 9.0f * ((float) k - 4.0f);
                    d.roundedRect (x - 2.2f, r.getCentreY() + 34.0f - 0.5f * h, 4.4f, h, 2.2f, tone.mix (kWhite, 0.5f).alpha (a), tone.alpha (a));
                }
            }
            else
                d.text (Font::Small, "hover to hear", r.getCentreX(), r.getCentreY() + 36.0f, kInk.alpha (0.6f * a), Align::Centre);
            continue;
        }
        const bool main = b.action == Action::Keep;
        const auto tone = main ? colourAt (1400.0) : (b.on ? kGold : kInk);
        const float fill = main ? (hot ? 0.62f : 0.42f) : (b.on ? 0.26f : (hot ? 0.18f : 0.08f));
        d.roundedRect (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 0.5f * r.getHeight(), tone.alpha (fill * a), tone.alpha (0.8f * fill * a));
        if (b.on || main)
            d.roundedFrame (r.getX() + 0.5f, r.getY() + 0.5f, r.getWidth() - 1.0f, r.getHeight() - 1.0f, 0.5f * r.getHeight() - 0.5f, 1.0f, tone.mix (kWhite, 0.3f).alpha (0.75f * a));
        d.text (Font::Small, b.label, r.getCentreX(), r.getCentreY() + 4.4f, (b.on ? kGold.mix (kWhite, 0.35f) : kWhite).alpha ((hot || b.on || main ? 1.0f : 0.78f) * a), Align::Centre);
    }
    if (o.progress >= 0.0f)
    {
        const float x = box.getX() + 14.0f, w = box.getWidth() - 28.0f, y = box.getBottom() - 6.0f, done = w * std::clamp (o.progress, 0.02f, 1.0f);
        d.roundedRect (x, y, w, 2.4f, 1.2f, kWhite.alpha (0.10f * a), kWhite.alpha (0.10f * a));
        d.roundedRect (x, y, done, 2.4f, 1.2f, kGold.alpha (0.95f * a), kGold.alpha (0.95f * a));
        d.softLight ({ x + done, y + 1.2f }, 14.0f, kGold.alpha (0.7f * a));
    }
}

} // namespace zygote::eq::ui
