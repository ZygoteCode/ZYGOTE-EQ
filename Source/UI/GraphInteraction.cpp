#include "UI/GraphInteraction.h"

#include "Parameters/ValueText.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
using namespace dsp;
using params::Field;
using render::Font;

namespace
{
    constexpr float kNodeReach = 14.0f, kHandleReach = 10.0f, kCurveReach = 8.0f, kDeadZone = 3.0f, kOutside = 60.0f;
    constexpr double kGestureSeconds = 0.45; // wheel steps closer than this are one undo step
    constexpr float kRanges[] { 3.0f, 6.0f, 12.0f, 18.0f, 30.0f };

    float distance (render::Pt a, render::Pt b) noexcept { return std::hypot (a.x - b.x, a.y - b.y); }
    /** Two neighbouring points of the graph move this many dB of gain per dB of height: a shelf shows half its gain. */
    double heightShare (BandShape s) noexcept { return s == BandShape::LowShelf || s == BandShape::HighShelf ? 0.5 : 1.0; }
    bool isValue (HudKind k) noexcept
    {
        return k == HudKind::Frequency || k == HudKind::Gain || k == HudKind::Q || k == HudKind::Range || k == HudKind::Threshold || k == HudKind::Attack || k == HudKind::Release
               || k == HudKind::Ratio || k == HudKind::Speed;
    }
    Field fieldOf (HudKind k) noexcept
    {
        switch (k)
        {
            case HudKind::Frequency:
            case HudKind::Note: return Field::Frequency;
            case HudKind::Gain: return Field::Gain;
            case HudKind::Q: return Field::Q;
            case HudKind::Shape: return Field::Shape;
            case HudKind::Slope: return Field::Slope;
            case HudKind::Placement: return Field::Placement;
            case HudKind::Range: return Field::Range;
            case HudKind::Power: return Field::On;
            case HudKind::Delete: return Field::Used;
            case HudKind::Detection: return Field::Detection;
            case HudKind::Threshold: return Field::Threshold;
            case HudKind::Attack: return Field::Attack;
            case HudKind::Release: return Field::Release;
            case HudKind::Sidechain: return Field::Sidechain;
            case HudKind::Ratio: return Field::Steepness;
            case HudKind::Times: return Field::AutoTime;
            case HudKind::Speed: return Field::Speed;
            case HudKind::Spectral: return Field::Spectral;
            case HudKind::Update: return Field::Classic;
            case HudKind::Swap:
            case HudKind::Trace:
            case HudKind::Solo: break;
        }
        return Field::Count;
    }
    const char* describe (BandShape s) noexcept
    {
        switch (s)
        {
            case BandShape::Bell: return "lifts or lowers around a frequency";
            case BandShape::LowShelf: return "lifts or lowers everything below";
            case BandShape::HighShelf: return "lifts or lowers everything above";
            case BandShape::LowCut: return "removes the lows";
            case BandShape::HighCut: return "removes the highs";
            case BandShape::Notch: return "removes one frequency";
            case BandShape::BandPass: return "leaves only what is around a frequency";
            case BandShape::Tilt: return "lows down and highs up, or the opposite";
            case BandShape::FlatTilt: return "a straight slope over the whole spectrum";
            case BandShape::AllPass: return "turns the phase, leaves the level";
            case BandShape::Count: break;
        }
        return "";
    }
    /** The settings of a band that takes another shape: what does not fit the new one starts from its usual value. */
    BandSettings reshaped (BandSettings b, BandShape shape) noexcept
    {
        if (b.shape == shape)
            return b;
        const bool wasCut = shapeIsCut (b.shape), cut = shapeIsCut (shape);
        const bool wasShelf = b.shape == BandShape::LowShelf || b.shape == BandShape::HighShelf || b.shape == BandShape::Tilt || b.shape == BandShape::FlatTilt;
        const bool shelf = shape == BandShape::LowShelf || shape == BandShape::HighShelf || shape == BandShape::Tilt || shape == BandShape::FlatTilt;
        if ((cut && ! wasCut) || (shelf && ! wasShelf))
            b.q = std::sqrt (0.5);
        else if (! cut && ! shelf && (wasCut || wasShelf))
            b.q = shape == BandShape::Notch ? 8.0 : 1.0;
        else if (shape == BandShape::Notch)
            b.q = std::max (b.q, 4.0);
        if (cut && ! wasCut)
            b.slope = std::max (b.slope, 24);
        else if (! cut && wasCut)
            b.slope = 12;
        b.shape = shape;
        b.slope = effectiveSlope (shape, b.slope);
        b.q = std::clamp (b.q, kMinBandQ, maxQFor (shape));
        return b;
    }
} // namespace

GraphInteraction::GraphInteraction (ZygoteEqProcessor& p) : processor (p), model (p.getBandModel())
{
    clock = [] { return juce::Time::getMillisecondCounterHiRes() * 0.001; };
    measure = [] (Font, const juce::String& t) { return 7.0f * (float) t.length(); };
    now = model.read();
    design = makeDesign (now, designRate = processor.getCurrentSampleRate());
    updateHint();
}

GraphInteraction::~GraphInteraction()
{
    finish ({});
    if (listenByMouse || s.listening.mode != Listening::Mode::Off)
        processor.setListening ({});
    processor.setWatchedBand (-1);
    processor.getAdvice().cancel();
    processor.clearPreview();
}

void GraphInteraction::changed()
{
    ++s.version;
    if (onChange)
        onChange();
}

void GraphInteraction::setLayout (float width, float height, float topBar, float bottomBar)
{
    const float meter = width >= 760.0f ? 62.0f : 54.0f, axis = 23.0f + (s.options.piano ? 25.0f : 0.0f), left = std::min (sidePanel, 0.6f * width);
    s.width = width;
    s.height = height;
    s.meter = { width - meter, topBar, meter, height - topBar - bottomBar };
    s.plane.left = left;
    s.plane.top = topBar;
    s.plane.width = width - meter - left;
    s.plane.height = std::max (60.0f, height - topBar - bottomBar - axis);
    s.hintY = topBar + 19.0f;
    placeOffer();
    placeHud();
    changed();
}

void GraphInteraction::setSidePanel (float width)
{
    sidePanel = width;
    setLayout (s.width, s.height, s.plane.top, s.height - s.meter.getBottom());
}

// ---- where things are ---------------------------------------------------------------------------

GraphInteraction::Pt GraphInteraction::nodeAt (int band) const noexcept
{
    auto b = now.bands[(std::size_t) band];
    b.gainDb *= now.scale;
    return { s.plane.x (b.frequency), std::clamp (s.plane.y (pointLevelDb (b)), s.plane.top + 3.0f, s.plane.bottom() - 3.0f) };
}

double GraphInteraction::effectiveQ (int band) const noexcept
{
    const auto& b = now.bands[(std::size_t) band];
    return now.model == GainModel::Proportional && b.shape == BandShape::Bell ? proportionalQ (b.q, b.gainDb * now.scale) : b.q;
}

GraphInteraction::Pt GraphInteraction::edgeAt (int band, bool high) const noexcept
{
    const auto& b = now.bands[(std::size_t) band];
    const double r = edgeRatio (effectiveQ (band));
    const double level = b.shape == BandShape::Bell ? 0.5 * b.gainDb * now.scale : -3.0;
    return { s.plane.x (high ? b.frequency * r : b.frequency / r), std::clamp (s.plane.y (level), s.plane.top + 8.0f, s.plane.bottom() - 8.0f) };
}

GraphInteraction::Pt GraphInteraction::offerAt (int item) const noexcept
{
    auto b = s.offer.items[(std::size_t) item].band;
    b.gainDb *= now.scale;
    return { std::clamp (s.plane.x (b.frequency), s.plane.left + 6.0f, s.plane.right() - 6.0f), std::clamp (s.plane.y (pointLevelDb (b)), s.plane.top + 3.0f, s.plane.bottom() - 3.0f) };
}

GraphInteraction::Pt GraphInteraction::rangeAt (int band) const noexcept
{
    const auto at = nodeAt (band);
    return { at.x, rangeHandleY (s.plane, now.bands[(std::size_t) band], at.y, now.scale) };
}

double GraphInteraction::curveNear (Pt p) const noexcept
{
    const double f = s.plane.hz (p.x);
    if (f > 0.5 * designRate)
        return 1.0e6;
    const bool analog = isFirPhase (now.phase), offered = s.offer.on && processor.isPreviewing();
    const auto& still = offered ? heard : design;
    const auto played = offered ? processor.heardParameters() : now;
    // The bright line moves with the dynamic bands.
    const auto moves = [&] (StereoMode m) {
        double db = 0.0;
        for (int k = 0; k < kNumBands; ++k)
            if (const auto& b = played.bands[(std::size_t) k]; b.dynamic() && (b.placement == StereoMode::Stereo || b.placement == m))
                if (const double g = playedGain (b, processor.getMeters().bandGainDb[(std::size_t) k].load (std::memory_order_relaxed), played.scale); g != 0.0)
                {
                    BandDesign d;
                    designBand (b, g, std::clamp (b.q, kMinBandQ, maxQFor (b.shape)), designRate, d);
                    const double sine = std::sin (kPi * f / designRate);
                    db += 10.0 * std::log10 (std::max (d.digitalPower (sine * sine), 1.0e-12));
                }
        return db;
    };
    double best = 1.0e6;
    bool pairs = false;
    // The bright line, or the thin one it moves away from: whichever is under the hand.
    const auto take = [&] (double rest, double moved) {
        for (const double db : { rest + moved, rest })
            if (best > 1.0e5 || std::abs (s.plane.y (db) - p.y) < std::abs (s.plane.y (best) - p.y))
                best = db;
    };
    // (A band that only moves has no part in the curve at rest.)
    const auto used = [&] (StereoMode m) { return still.uses (m) || std::any_of (played.bands.begin(), played.bands.end(), [m] (const auto& b) { return b.dynamic() && b.placement == m; }); };
    for (const auto [a, b] : { std::pair { StereoMode::Mid, StereoMode::Side }, std::pair { StereoMode::Left, StereoMode::Right } })
        if (used (a) || used (b))
        {
            pairs = true;
            for (const auto m : { a, b })
                take (still.magnitudeDb (f, m, analog), moves (m));
        }
    if (! pairs)
        take (still.magnitudeDb (f, StereoMode::Stereo, analog), moves (StereoMode::Stereo));
    return best;
}

BandSettings GraphInteraction::bandFor (Pt p) const noexcept
{
    BandSettings b;
    b.used = true;
    b.frequency = std::clamp (s.plane.hz (p.x), kMinBandHz, kMaxBandHz);
    double db = s.plane.db (std::clamp (p.y, s.plane.top, s.plane.bottom())) / std::max (0.05, now.scale);
    if (std::abs (db) < 0.02 * s.plane.rangeDb)
        db = 0.0;
    const float t = (p.x - s.plane.left) / std::max (1.0f, s.plane.width);
    const bool low = b.frequency < 45.0 || (t < 0.08f && b.frequency < 200.0), high = b.frequency > 11000.0 || (t > 0.93f && b.frequency > 4000.0);
    if (low || high)
    {
        b.q = std::sqrt (0.5);
        if (db < -0.12 * s.plane.rangeDb)
        {
            b.shape = low ? BandShape::LowCut : BandShape::HighCut;
            b.slope = 24;
            db = 0.0;
        }
        else
            b.shape = low ? BandShape::LowShelf : BandShape::HighShelf;
    }
    b.gainDb = std::clamp (db / heightShare (b.shape), -kMaxBandGainDb, kMaxBandGainDb);
    return b;
}

bool GraphInteraction::belongsToBand (Part part) noexcept
{
    return part == Part::Node || part == Part::LowEdge || part == Part::HighEdge || part == Part::Range || part == Part::Threshold || part == Part::Full || part == Part::DetectLow
           || part == Part::DetectHigh;
}

bool GraphInteraction::dragsBand() const noexcept
{
    return drag == Drag::Bands || drag == Drag::LowEdge || drag == Drag::HighEdge || drag == Drag::Range || drag == Drag::Threshold || drag == Drag::Full || drag == Drag::DetectLow
           || drag == Drag::DetectHigh;
}

Part GraphInteraction::zoneAt (int band, Pt p) const
{
    constexpr auto relaxed = std::memory_order_relaxed;
    const auto& b = now.bands[(std::size_t) band];
    const auto& m = processor.getMeters();
    double acts = b.detection == BandDetection::Fixed ? b.thresholdDb : (double) m.bandThresholdDb[(std::size_t) band].load (relaxed), hz = detectionHz (b);
    const auto span = thresholdSpan (s.plane, b);
    if (zoneFollowsSpectrum (b))
    {
        // Every channel has its own threshold: the one under the mouse.
        hz = s.plane.hz (p.x);
        const double channel = std::log2 (hz / SpectralGrid::kLowHz) * SpectralGrid::kPerOctave;
        const int low = m.watchedLow.load (relaxed), high = m.watchedHigh.load (relaxed), at = (int) std::floor (channel);
        if (m.shownBand.load (relaxed) != band || at < low || at + 1 >= high)
            return Part::None;
        const float a = m.watchedThresholdDb[(std::size_t) at].load (relaxed), c = m.watchedThresholdDb[(std::size_t) at + 1].load (relaxed);
        acts = a + (channel - at) * (c - a);
    }
    else if (p.x < span.getStart() - 8.0f || p.x > span.getEnd() + 8.0f)
        return Part::None;
    if (acts <= -100.0)
        return Part::None;
    const float lift = s.options.lift (hz);
    const auto shown = [&] (double db) { return std::clamp (s.plane.ySpectrum (db + lift), s.plane.top + 2.0f, s.plane.bottom() - 2.0f); }; // as drawn
    const float y = shown (acts), full = shown (acts + fullAbove (b, now.scale));
    if (! b.classic && ! zoneFollowsSpectrum (b) && std::abs (p.y - 0.5f * (y + full)) < 12.0f)
        for (const bool high : { false, true })
            if (const float x = high ? span.getEnd() : span.getStart(); x > s.plane.left + 3.0f && x < s.plane.right() - 3.0f && std::abs (p.x - x) < 7.0f)
                return high ? Part::DetectHigh : Part::DetectLow;
    if (! zoneFollowsSpectrum (b) && ! span.contains (p.x))
        return Part::None;
    const float toStart = std::abs (p.y - y), toFull = b.classic ? 1000.0f : std::abs (p.y - full);
    if (toFull < 6.0f && toFull < toStart)
        return Part::Full;
    return toStart < 6.0f ? Part::Threshold : Part::None;
}

juce::Rectangle<float> GraphInteraction::zoneBox (int band) const
{
    const auto& b = now.bands[(std::size_t) band];
    const double acts = b.detection == BandDetection::Fixed ? b.thresholdDb : (double) processor.getMeters().bandThresholdDb[(std::size_t) band].load (std::memory_order_relaxed);
    if (! thresholdShown (b) || zoneFollowsSpectrum (b) || acts <= -100.0)
        return {};
    const auto span = thresholdSpan (s.plane, b);
    const float lift = s.options.lift (detectionHz (b)), low = s.plane.ySpectrum (acts + lift), high = s.plane.ySpectrum (acts + fullAbove (b, now.scale) + lift);
    return juce::Rectangle<float>::leftTopRightBottom (std::max (span.getStart(), s.plane.left), std::clamp (high, s.plane.top, s.plane.bottom()) - 7.0f, std::min (span.getEnd(), s.plane.right()),
                                                       std::clamp (low, s.plane.top, s.plane.bottom()) + 7.0f);
}

GraphInteraction::Hit GraphInteraction::hitTest (Pt p) const
{
    if (s.wheel)
    {
        const float dx = p.x - s.wheelAt.x, dy = p.y - s.wheelAt.y, r = std::hypot (dx, dy);
        if (r < WheelShape::hole)
            return { Part::Wheel, s.wheelBand, -1 };
        const int ring = r < WheelShape::middle + 2.0f ? 0 : 1;
        if (r > WheelShape::outer + 70.0f)
            return { Part::Wheel, s.wheelBand, -1 };
        const float angle = std::atan2 (dy, dx);
        for (std::size_t i = 0; i < s.wheelItems.size(); ++i)
        {
            const auto& it = s.wheelItems[i];
            if (it.ring != ring || ! it.enabled)
                continue;
            for (const float turn : { -juce::MathConstants<float>::twoPi, 0.0f, juce::MathConstants<float>::twoPi })
                if (angle + turn >= it.from && angle + turn < it.to)
                    return { Part::Wheel, s.wheelBand, (int) i };
        }
        return { Part::Wheel, s.wheelBand, -1 };
    }
    if (s.offer.on)
    {
        for (std::size_t i = 0; i < s.offer.buttons.size(); ++i)
            if (s.offer.buttons[i].box.contains (p.x, p.y))
                return { Part::Card, -1, (int) i };
        if (s.offer.box.contains (p.x, p.y))
            return { Part::Card, -1, -1 };
        int nearest1 = -1;
        float closest = 15.0f;
        for (int i = 0; i < (int) s.offer.items.size(); ++i)
            if (const float d = distance (offerAt (i), p); d < closest)
            {
                closest = d;
                nearest1 = i;
            }
        if (nearest1 >= 0)
            return { Part::Offer, -1, nearest1 };
        if (s.offer.duel && s.plane.contains (p.x, p.y))
            return { Part::Card, -1, -1 }; // two sounds, one question: nothing else to do on the graph
    }
    if (s.hud && s.hudBox.expanded (3.0f).contains (p.x, p.y))
    {
        for (std::size_t i = 0; i < s.hudItems.size(); ++i)
            if (s.hudItems[i].box.translated (s.hudBox.getX(), s.hudBox.getY()).contains (p.x, p.y))
                return { Part::Hud, s.focus, (int) i };
        return { Part::Hud, s.focus, -1 };
    }
    if (s.meter.contains (p.x, p.y))
        return { p.x < s.meter.getX() + MeterShape::inputWidth ? Part::MeterIn : Part::Meter };

    int best = -1;
    float nearest = kNodeReach;
    for (int k = 0; k < kNumBands; ++k)
    {
        if (! now.bands[(std::size_t) k].used)
            continue;
        const float d = distance (nodeAt (k), p) - (s.selected[(std::size_t) k] ? 2.0f : 0.0f);
        if (d < nearest)
        {
            nearest = d;
            best = k;
        }
    }
    if (best >= 0)
        return { Part::Node, best };

    if (s.focus >= 0 && now.bands[(std::size_t) s.focus].used)
    {
        const auto& b = now.bands[(std::size_t) s.focus];
        if (shapeHasGain (b.shape) && distance (rangeAt (s.focus), p) < kHandleReach)
            return { Part::Range, s.focus };
        if (b.shape == BandShape::Bell || b.shape == BandShape::Notch || b.shape == BandShape::BandPass)
            for (const bool high : { false, true })
            {
                const auto e = edgeAt (s.focus, high);
                if (std::abs (e.x - p.x) < 7.0f && std::abs (e.y - p.y) < 13.0f)
                    return { high ? Part::HighEdge : Part::LowEdge, s.focus };
            }
        if (thresholdShown (b))
            if (const auto part = zoneAt (s.focus, p); part != Part::None)
                return { part, s.focus };
    }
    if (s.matchHighHz > 0.0 && s.plane.contains (p.x, p.y))
        for (const bool high : { false, true })
            if (std::abs (p.x - s.plane.x (high ? s.matchHighHz : s.matchLowHz)) < 6.0f)
                return { high ? Part::MatchHigh : Part::MatchLow };
    if (p.y > s.plane.bottom() - 1.0f && p.y < s.meter.getBottom() && p.x <= s.plane.right())
        return { Part::FrequencyAxis };
    for (std::size_t i = 0; i < s.marks.size(); ++i)
        if (s.marks[i].kind != GraphMark::Kind::Peak)
        {
            const float x = s.plane.x (s.marks[i].hz), top = markY (s.plane, s.marks[i].kind);
            if (std::abs (p.x - x) < 11.0f && std::abs (p.y - top) < 11.0f)
                return { Part::Peak, -1, (int) i };
        }
    if (! s.plane.contains (p.x, p.y))
        return {};
    if (p.x > s.plane.right() - 34.0f)
        return { Part::GainAxis };
    if (std::abs (s.plane.y (curveNear (p)) - p.y) < kCurveReach)
        return { Part::Curve };
    if (peakOn && ! s.marks.empty() && s.marks.back().kind == GraphMark::Kind::Peak)
        return { Part::Peak, -1, (int) s.marks.size() - 1 };

    // The thin line of a band, where it leaves 0 dB: the nearest one. The rest of its area belongs to the empty graph.
    const double f = s.plane.hz (p.x);
    nearest = 6.5f;
    if (f < 0.5 * designRate)
        for (int k = 0; k < kNumBands; ++k)
            if (now.bands[(std::size_t) k].active())
            {
                const double db = design.bandMagnitudeDb (k, f, isFirPhase (now.phase));
                if (const float d = std::abs (s.plane.y (db) - p.y); std::abs (db) > 0.35 && d < nearest)
                {
                    nearest = d;
                    best = k;
                }
            }
    return best >= 0 ? Hit { Part::Area, best } : Hit { Part::Background };
}

juce::MouseCursor::StandardCursorType GraphInteraction::cursor() const noexcept
{
    using C = juce::MouseCursor;
    if (drag == Drag::Bands && moved)
        return C::DraggingHandCursor;
    if (s.sketchMode)
        return C::CrosshairCursor;
    switch (s.hoverPart)
    {
        case Part::Node:
        case Part::Area:
        case Part::Curve:
        case Part::Offer:
        case Part::Peak: return C::PointingHandCursor;
        case Part::Card: return s.offer.hotButton >= 0 ? C::PointingHandCursor : C::NormalCursor;
        case Part::LowEdge:
        case Part::HighEdge:
        case Part::DetectLow:
        case Part::DetectHigh:
        case Part::MatchLow:
        case Part::MatchHigh:
        case Part::FrequencyAxis: return C::LeftRightResizeCursor;
        case Part::Range:
        case Part::Threshold:
        case Part::Full:
        case Part::GainAxis:
        case Part::MeterIn:
        case Part::Meter: return C::UpDownResizeCursor;
        case Part::Hud:
            if (s.hudHot >= 0 && s.hudHot < (int) s.hudItems.size() && s.hudItems[(std::size_t) s.hudHot].kind != HudKind::Trace)
                return isValue (s.hudItems[(std::size_t) s.hudHot].kind) ? C::UpDownResizeCursor : C::PointingHandCursor;
            return C::NormalCursor;
        case Part::Wheel: return s.wheelHot >= 0 ? C::PointingHandCursor : C::NormalCursor;
        default: return C::NormalCursor;
    }
}

// ---- hover --------------------------------------------------------------------------------------

void GraphInteraction::applyHover (Hit h, Pt p)
{
    s.mouse = p;
    s.mouseInside = true;
    hover = h;
    s.hoverPart = h.part;
    s.hoverBand = h.part == Part::Hud || h.part == Part::Wheel ? -1 : h.band;
    s.hudHot = h.part == Part::Hud ? h.item : -1;
    s.markHot = h.part == Part::Peak ? h.item : -1;
    s.wheelHot = h.part == Part::Wheel ? h.item : -1;
    s.offer.hotButton = h.part == Part::Card ? h.item : -1;
    s.offer.hotItem = h.part == Part::Offer ? h.item : -1;
    s.ghost = h.part == Part::Curve && drag == Drag::None && ! s.sketchMode && ! s.help && model.firstFree() >= 0;
    if (s.ghost)
        s.ghostBand = bandFor ({ p.x, s.plane.y (0.0) });
    updateHint();
    changed();
}

void GraphInteraction::mouseMove (Pt p, Mods)
{
    if (s.help)
    {
        s.mouse = p;
        s.mouseInside = true;
        changed();
        return;
    }
    if (distance (p, wheelPos) >= 4.0f)
        wheelHit = {};
    updatePeaks (p);
    const auto h = hitTest (p);
    applyHover (h, p);
    if (h.part == Part::Card && h.item >= 0 && s.offer.duel)
    {
        // Between two sounds the mouse is the switch: what is under it is heard.
        const auto action = s.offer.buttons[(std::size_t) h.item].action;
        if (action == GraphOffer::Action::A || action == GraphOffer::Action::B)
            hearDuel (action == GraphOffer::Action::A);
    }
    if (s.wheel)
        wheelMove (p);
    updateFocus (clock());
    placeHud();
}

void GraphInteraction::mouseExit()
{
    s.mouseInside = false;
    s.mouse = { -1000.0f, -1000.0f };
    s.hoverPart = Part::None;
    s.hoverBand = s.hudHot = s.markHot = s.wheelHot = s.offer.hotItem = s.offer.hotButton = -1;
    s.ghost = false;
    peakOn = false;
    updatePeaks (s.mouse);
    updateHint();
    changed();
}

void GraphInteraction::updateFocus (double t)
{
    int focus = -1;
    const auto used = [this] (int k) { return k >= 0 && now.bands[(std::size_t) k].used; };
    if (dragsBand())
        focus = dragBand;
    else if (drag == Drag::Hud || s.hoverPart == Part::Hud || s.wheel)
        focus = s.focus;
    else if (belongsToBand (s.hoverPart))
        focus = s.hoverBand;
    if (used (focus))
        lingerUntil = t + 0.40;
    else if (used (s.focus) && t < lingerUntil)
        focus = s.focus; // time to reach the read-out
    else
        focus = used (primary) && s.selected[(std::size_t) primary] ? primary : -1;
    if (focus != s.focus)
    {
        s.focus = focus;
        processor.setWatchedBand (focus);
        changed();
    }
}

void GraphInteraction::placeHud()
{
    const bool wanted = s.focus >= 0 && now.bands[(std::size_t) s.focus].used && ! s.offer.duel && ! s.wheel && ! s.rubberOn && ! s.sketchMode && ! s.help && drag != Drag::Listen;
    if (! wanted)
    {
        if (s.hud)
        {
            s.hud = false;
            s.hudHot = -1;
            changed();
        }
        return;
    }
    const auto& b = now.bands[(std::size_t) s.focus];
    std::vector<HudItem> items;
    constexpr float kPad = 6.0f, kRow = 25.0f;
    float x = kPad, y = kPad + 1.0f, widest = 0.0f;
    std::size_t rowStart = 0;
    std::vector<std::pair<std::size_t, float>> rows; // first item, width
    auto add = [&] (HudKind kind, juce::String t, float least, Font f, bool on = false, int value = 0, float extra = 14.0f) {
        const float w = std::max (least, std::ceil (measure (f, t) + extra));
        items.push_back ({ kind, { x, y, w, kRow }, std::move (t), on, value });
        x += w;
    };
    auto endRow = [&] {
        rows.emplace_back (rowStart, x - kPad);
        widest = std::max (widest, x - kPad);
        rowStart = items.size();
        x = kPad;
        y += kRow;
    };
    const bool compact = moved && dragsBand(), moves = shapeHasGain (b.shape) && b.rangeDb != 0.0;
    add (HudKind::Frequency, text::hertz (b.frequency), 78.0f, Font::Strong);
    add (HudKind::Note, text::note (b.frequency), 62.0f, Font::Small);
    if (shapeHasGain (b.shape))
        add (HudKind::Gain, text::decibels (b.gainDb), 74.0f, Font::Strong);
    if (shapeHasQ (b.shape, b.slope))
        add (HudKind::Q, text::quality (b.q), 64.0f, Font::Strong);
    if (compact && b.rangeDb != 0.0 && shapeHasGain (b.shape))
        add (HudKind::Range, juce::String::charToString (0x2195) + " " + text::decibels (b.rangeDb), 66.0f, Font::Small, true);
    endRow();
    if (! compact)
    {
        add (HudKind::Shape, bandShapeName (b.shape), 92.0f, Font::Small, false, static_cast<int> (b.shape), 44.0f);
        if (shapeHasSlope (b.shape))
            add (HudKind::Slope, juce::String (effectiveSlope (b.shape, b.slope)) + " dB/oct", 70.0f, Font::Small);
        add (HudKind::Placement, stereoModeName (b.placement), 52.0f, Font::Small, b.placement != StereoMode::Stereo);
        if (shapeHasGain (b.shape))
            add (HudKind::Range, b.rangeDb != 0.0 ? juce::String::charToString (0x2195) + " " + text::decibels (b.rangeDb) : juce::String ("Dynamic"), 66.0f, Font::Small, b.rangeDb != 0.0);
        const auto mode = s.listening.band == s.focus ? s.listening.mode : Listening::Mode::Off;
        const bool solo = mode == Listening::Mode::Band || mode == Listening::Mode::Trigger || mode == Listening::Mode::Change;
        add (HudKind::Solo, {}, 29.0f, Font::Small, solo, static_cast<int> (mode));
        add (HudKind::Power, {}, 29.0f, Font::Small, b.on);
        add (HudKind::Delete, {}, 29.0f, Font::Small);
        endRow();
        if (moves)
        {
            const juce::String over = "over ";
            add (HudKind::Detection, b.detection == BandDetection::Auto ? "Automatic" : (b.detection == BandDetection::Relative ? "Relative" : "Fixed"), 72.0f, Font::Small);
            if (b.classic)
            {
                if (b.detection != BandDetection::Auto)
                    add (HudKind::Threshold, over + text::decibels (b.thresholdDb), 88.0f, Font::Small);
                add (HudKind::Attack, "in " + text::milliseconds (b.attackMs), 70.0f, Font::Small);
                add (HudKind::Release, "out " + text::milliseconds (b.releaseMs), 76.0f, Font::Small);
                add (HudKind::Sidechain, "Side-chain", 70.0f, Font::Small, b.sidechain);
                add (HudKind::Update, "Update", 56.0f, Font::Small, true);
                endRow();
            }
            else
            {
                static const char* const kSpectral[] { "Whole band", "1/3 octave", "1/6 octave", "1/12 octave" };
                add (HudKind::Threshold, over + text::decibels (b.detection == BandDetection::Auto ? b.offsetDb : b.thresholdDb), 84.0f, Font::Small);
                add (HudKind::Ratio, text::ratio (b.steepness), 48.0f, Font::Small);
                add (HudKind::Spectral, kSpectral[static_cast<int> (b.spectral)], 80.0f, Font::Small, b.spectral != BandSpectral::Off);
                endRow();
                add (HudKind::Times, b.autoTime ? "Auto times" : "By hand", 72.0f, Font::Small);
                if (b.autoTime)
                    add (HudKind::Speed, juce::String::charToString (0xd7) + juce::String (b.speed, b.speed < 0.995 ? 2 : 1), 48.0f, Font::Small);
                else
                {
                    add (HudKind::Attack, "in " + text::milliseconds (b.attackMs), 66.0f, Font::Small);
                    add (HudKind::Release, "out " + text::milliseconds (b.releaseMs), 72.0f, Font::Small);
                }
                add (HudKind::Sidechain, "Side-chain", 70.0f, Font::Small, b.sidechain);
                add (HudKind::Swap, "Swap", 48.0f, Font::Small);
                endRow();
            }
        }
    }
    // Every row as wide as the widest one.
    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        const auto first = rows[r].first, end = r + 1 < rows.size() ? rows[r + 1].first : items.size();
        const float more = (widest - rows[r].second) / (float) std::max<std::size_t> (1, end - first);
        for (auto i = first; i < end; ++i)
        {
            items[i].box.setX (items[i].box.getX() + more * (float) (i - first));
            items[i].box.setWidth (items[i].box.getWidth() + more);
        }
    }
    if (moves && ! compact)
    {
        constexpr float kTrace = 34.0f;
        items.push_back ({ HudKind::Trace, { kPad, y + 2.0f, widest, kTrace }, {}, false, 0 });
        y += kTrace + 3.0f;
    }
    const float w = widest + 2.0f * kPad, h = y + kPad;
    juce::Rectangle<float> box (0.0f, 0.0f, w, h);
    if (s.hud && (s.hoverPart == Part::Hud || drag == Drag::Hud))
        box.setPosition (s.hudBox.getX(), s.hudBox.getY()); // it stays under the hand
    else
    {
        const auto at = nodeAt (s.focus);
        const float range = shapeHasGain (b.shape) ? rangeAt (s.focus).y : at.y;
        const float top = s.plane.top + 26.0f, bottom = std::max (top + h, s.plane.bottom() - 4.0f), left = s.plane.left + 6.0f, right = std::max (left + w, s.plane.right() - 6.0f);
        const float above = std::min (at.y, range) - 24.0f - h, below = std::max (at.y, range) + 24.0f, beside = std::clamp (at.y - 0.5f * h, top, bottom - h);
        const bool up = at.y <= s.plane.middle() + 2.0f; // a boost has free sky above it, a cut below
        const Pt places[] { { at.x - 0.5f * w, up ? above : below }, { at.x - 0.5f * w, up ? below : above }, { at.x + 34.0f, above }, { at.x - 34.0f - w, above },
                            { at.x + 34.0f, below }, { at.x - 34.0f - w, below }, { at.x + 46.0f, beside }, { at.x - 46.0f - w, beside } };
        const bool analog = isFirPhase (now.phase);
        const auto zone = zoneBox (s.focus);
        float least = 1.0e9f;
        int chosen = 0;
        juce::Rectangle<float> best = box.withPosition (left, top);
        for (int i = 0; i < (int) std::size (places); ++i)
        {
            const auto r = box.withPosition (std::clamp (places[i].x, left, right - w), std::clamp (places[i].y, top, bottom - h));
            float cost = 0.09f * (std::abs (r.getX() - places[i].x) + std::abs (r.getY() - places[i].y)) + 1.2f * (float) i + 0.03f * distance ({ r.getCentreX(), r.getCentreY() }, at);
            if (r.expanded (10.0f).contains (at.x, at.y))
                cost += 400.0f;
            if (s.offer.on && r.intersects (s.offer.box))
                cost += 300.0f; // the card takes the mouse
            if (s.mouseInside && r.contains (s.mouse.x, s.mouse.y))
                cost += 120.0f; // it does not appear under the mouse
            for (int k = 0; k < kNumBands; ++k)
                if (k != s.focus && now.bands[(std::size_t) k].used)
                    if (const auto other = nodeAt (k); r.expanded (9.0f).contains (other.x, other.y))
                        cost += 46.0f;
            if (b.shape == BandShape::Bell || b.shape == BandShape::Notch || b.shape == BandShape::BandPass)
                for (const bool high : { false, true })
                    if (const auto e = edgeAt (s.focus, high); r.expanded (6.0f).contains (e.x, e.y))
                        cost += 60.0f;
            if (b.rangeDb != 0.0 && shapeHasGain (b.shape))
                if (const auto e = rangeAt (s.focus); r.expanded (4.0f).contains (e.x, e.y))
                    cost += 50.0f;
            if (! zone.isEmpty())
            {
                // The lines that say when the band acts stay free for the hand.
                const auto common = r.expanded (5.0f).getIntersection (zone);
                cost += 170.0f * (common.getWidth() * common.getHeight()) / (zone.getWidth() * zone.getHeight());
            }
            for (int k = 0; k < 14; ++k)
            {
                const float cx = r.getX() + w * ((float) k + 0.5f) / 14.0f;
                if (const double f = s.plane.hz (cx); f < 0.5 * designRate)
                    if (const float cy = s.plane.y (design.magnitudeDb (f, StereoMode::Stereo, analog)); cy > r.getY() - 4.0f && cy < r.getBottom() + 4.0f)
                        cost += 3.0f;
            }
            if (s.hud && i == hudPlace)
                cost -= drag == Drag::None ? 12.0f : 34.0f; // it does not jump about
            if (cost < least)
            {
                least = cost;
                chosen = i;
                best = r;
            }
        }
        hudPlace = chosen;
        box = best;
    }
    const bool same = s.hud && box == s.hudBox && items.size() == s.hudItems.size()
                      && std::equal (items.begin(), items.end(), s.hudItems.begin(), [] (const HudItem& a, const HudItem& c) {
                             return a.kind == c.kind && a.box == c.box && a.text == c.text && a.on == c.on && a.value == c.value;
                         });
    if (same)
        return;
    s.hud = true;
    s.hudBox = box;
    s.hudItems = std::move (items);
    if (s.hudHot >= (int) s.hudItems.size())
        s.hudHot = -1;
    changed();
}

void GraphInteraction::updateHint()
{
    const auto dot = "    " + juce::String::charToString (0xb7) + "    ";
    auto join = [&dot] (std::initializer_list<const char*> parts) {
        juce::StringArray a;
        for (const auto* p : parts)
            a.add (p);
        return a.joinIntoString (dot);
    };
    auto valueHint = [&] (HudKind k) -> juce::String {
        const auto b = s.focus >= 0 ? now.bands[(std::size_t) s.focus] : BandSettings {};
        switch (k)
        {
            case HudKind::Range:
                return b.rangeDb != 0.0 ? join ({ "how far the band moves with the music", "click: static again" }) : join ({ "click: the band moves with the music", "wheel: how far" });
            case HudKind::Detection:
                if (zoneFollowsSpectrum (b) && b.detection != BandDetection::Fixed)
                    return b.detection == BandDetection::Auto ? "every frequency that stands out from its neighbours moves; click: by how much is up to you" : "every frequency that stands out this far moves; click: at a fixed level";
                return b.detection == BandDetection::Auto       ? "acts when the band is louder than usual here, whatever the level; click: against its neighbours"
                       : b.detection == BandDetection::Relative ? "acts when the band stands out from its neighbours; click: at a fixed level"
                                                                : "acts above a fixed level; click: automatic";
            case HudKind::Threshold:
                if (zoneFollowsSpectrum (b) && b.detection != BandDetection::Fixed)
                    return b.detection == BandDetection::Auto ? "how much further than usual something has to stand out before it moves" : "how far something has to stand out before it moves";
                return b.detection == BandDetection::Auto ? "how much louder than usual before the band acts" : (b.detection == BandDetection::Relative ? "how far above its neighbours before the band acts" : "level where the band starts to act");
            case HudKind::Ratio: return "how fast it reaches the whole range: 2:1 gentle, 10:1 hard";
            case HudKind::Spectral: return b.spectral == BandSpectral::Off ? "click: only the frequencies that stand out move, not the whole band" : "how much around each frequency that stands out moves; click: next";
            case HudKind::Times: return b.autoTime ? "attack and release follow the frequency and the sound; click: set them by hand" : "click: automatic times";
            case HudKind::Speed: return "faster or slower than the automatic times";
            case HudKind::Attack: return "attack: how fast it moves";
            case HudKind::Release: return "release: how fast it comes back";
            case HudKind::Sidechain: return b.sidechain ? "listens to the side-chain; click: to the track itself" : "click: moved by the side-chain input";
            case HudKind::Swap: return "click: what it does when quiet and when loud change places";
            case HudKind::Update: return "made with 0.7 and sounds as it did; click: the cleaner, faster dynamics of today";
            case HudKind::Trace: return "the last seconds: its level, where it starts to act, what it did";
            case HudKind::Solo:
                switch (s.listening.band == s.focus ? s.listening.mode : Listening::Mode::Off)
                {
                    case Listening::Mode::Band: return b.dynamic() ? "click: hear what makes it move" : "click: hear what it changes";
                    case Listening::Mode::Trigger: return "click: hear what it changes";
                    case Listening::Mode::Change: return "click: the whole sound again";
                    default: return "click: hear only what this band acts on";
                }
            case HudKind::Note: return "click: tune the band to this note";
            case HudKind::Placement: return "click: the part of the stereo sound it acts on";
            case HudKind::Shape: return "click: another shape";
            case HudKind::Slope: return "wheel or click: steeper";
            case HudKind::Power: return "click: off and on";
            case HudKind::Delete: return "click: remove the band";
            default: break;
        }
        return join ({ "wheel or drag: change", "double-click: type", "right-click: MIDI" });
    };
    juce::String h;
    const bool any = now.anyActive() || model.numUsed() > 0;
    const auto band = s.hoverBand >= 0 ? now.bands[(std::size_t) s.hoverBand] : BandSettings {};
    if (s.removing)
        h = "let go to remove the band";
    else if (s.sketchMode)
        h = join ({ "draw the curve you want", "D or Esc: done" });
    else if (s.wheel)
        h = s.wheelBand >= 0 ? join ({ "choose", "scroll: slope", "Esc: close" }) : join ({ "choose", "Esc: close" });
    else
        switch (s.hoverPart)
        {
            case Part::Node:
                h = shapeIsCut (band.shape) ? join ({ "drag: frequency and resonance", "wheel: slope", "right-click: shape and more", "double-click: type" })
                                            : (shapeHasGain (band.shape) ? join ({ "drag: frequency and gain", "wheel: width", "right-click: shape and more", "double-click: type" })
                                                                         : join ({ "drag: frequency", "wheel: width", "right-click: shape and more", "double-click: type" }));
                break;
            case Part::LowEdge:
            case Part::HighEdge: h = join ({ "drag: width", "double-click: Q 1" }); break;
            case Part::Range: h = join ({ "drag: how far the band moves with the music", "double-click: static again" }); break;
            case Part::Threshold: h = join ({ "drag: level where the band starts to act", "double-click: automatic" }); break;
            case Part::Full: h = join ({ "drag: level where its whole range is in use", "double-click: 4:1" }); break;
            case Part::DetectLow:
            case Part::DetectHigh: h = join ({ "drag: what the band listens to", "double-click: the band itself again" }); break;
            case Part::MatchLow:
            case Part::MatchHigh: h = "drag: where the match may act"; break;
            case Part::Offer: h = s.markHot < 0 && s.offer.hotItem >= 0 && s.offer.items[(std::size_t) s.offer.hotItem].kept ? "click: without this one" : "click: with this one"; break;
            case Part::Card:
                if (s.offer.duel)
                    h = s.offer.hotButton >= 2 ? juce::String() : join ({ "hover: hear it", "click: this one is better" });
                else
                    h = s.offer.progress >= 0.0f ? juce::String ("Esc: stop") : join ({ "Enter: keep", "Esc: no, thanks" });
                break;
            case Part::Curve: h = join ({ "pull: a new band here", "with Alt: one that moves with the music", "right-click: choose its shape" }); break;
            case Part::Peak:
                h = s.markHot >= 0 && s.markHot < (int) s.marks.size() && s.marks[(std::size_t) s.markHot].kind == GraphMark::Kind::Peak ? "pull this peak down, or up" : "click: apply this correction";
                break;
            case Part::Area: h = join ({ "drag: move this band", "wheel: width", "right-click: shape and more" }); break;
            case Part::FrequencyAxis: h = join ({ "wheel: zoom", "drag: move", "double-click: the whole range" }); break;
            case Part::GainAxis: h = join ({ "wheel or drag: range of the graph", "double-click: fit" }); break;
            case Part::Meter: h = join ({ "wheel or drag: output gain", "double-click: 0 dB", "click: reset the peak and the loudness" }); break;
            case Part::MeterIn: h = join ({ "wheel or drag: input gain, before the curve", "double-click: 0 dB" }); break;
            case Part::Hud: h = valueHint (s.hudHot >= 0 && s.hudHot < (int) s.hudItems.size() ? s.hudItems[(std::size_t) s.hudHot].kind : HudKind::Frequency); break;
            case Part::Background:
                h = any ? join ({ "double-click: new band", "drag: select", "right-click: shapes", "Alt + hold: listen here" })
                        : join ({ "double-click, or pull the curve, to make a band", "H: all the gestures" });
                break;
            default: h = any ? juce::String() : join ({ "double-click, or pull the curve, to make a band", "H: all the gestures" }); break;
        }
    s.hint = h;
}

void GraphInteraction::updatePeaks (Pt p)
{
    // The peak of the spectrum next to the mouse, if it stands out.
    bool found = false;
    if (spectrum && s.options.showPost && s.plane.contains (p.x, p.y) && drag == Drag::None && ! s.wheel && ! s.sketchMode)
    {
        std::vector<float> hz, db;
        spectrum (hz, db);
        const int n = (int) std::min (hz.size(), db.size());
        auto level = [&] (int i) { return db[(std::size_t) i] + s.options.lift (hz[(std::size_t) i]); };
        if (n > 8)
        {
            int best = -1;
            float top = -200.0f;
            for (int i = 1; i + 1 < n; ++i)
                if (std::abs (s.plane.x (hz[(std::size_t) i]) - p.x) < 11.0f && level (i) > top)
                {
                    top = level (i);
                    best = i;
                }
            if (best > 0 && top > -78.0f && level (best) >= level (best - 1) && level (best) >= level (best + 1) && std::abs (s.plane.ySpectrum (top) - p.y) < 15.0f)
            {
                // How far it stands above the lowest points within half an octave on either side.
                float left = top, right = top;
                for (int i = best; i >= 0 && hz[(std::size_t) i] > hz[(std::size_t) best] * 0.70f; --i)
                    left = std::min (left, level (i));
                for (int i = best; i < n && hz[(std::size_t) i] < hz[(std::size_t) best] * 1.42f; ++i)
                    right = std::min (right, level (i));
                if (top - std::max (left, right) > 4.5f)
                {
                    found = true;
                    peak = {};
                    peak.kind = GraphMark::Kind::Peak;
                    peak.hz = hz[(std::size_t) best];
                    peak.levelDb = db[(std::size_t) best];
                    peak.suggestion = bandFromPeak (peak.hz);
                }
            }
        }
    }
    if (found || peakOn)
    {
        peakOn = found;
        s.marks = findings;
        if (found)
            s.marks.push_back (peak);
        if (s.markHot >= (int) s.marks.size())
            s.markHot = -1;
        changed();
    }
}

BandSettings GraphInteraction::bandFromPeak (double f) const
{
    // Width where the peak has lost half of its height.
    BandSettings b;
    b.used = true;
    b.frequency = f;
    b.q = 4.0;
    if (! spectrum)
        return b;
    std::vector<float> hz, db;
    spectrum (hz, db);
    const int n = (int) std::min (hz.size(), db.size());
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (at < 0 || std::abs (hz[(std::size_t) i] - (float) f) < std::abs (hz[(std::size_t) at] - (float) f))
            at = i;
    if (at < 0)
        return b;
    auto level = [&] (int i) { return db[(std::size_t) i] + s.options.lift (hz[(std::size_t) i]); };
    const float top = level (at);
    float left = top, right = top;
    for (int i = at; i >= 0 && hz[(std::size_t) i] > f * 0.70; --i)
        left = std::min (left, level (i));
    for (int i = at; i < n && hz[(std::size_t) i] < f * 1.42; ++i)
        right = std::min (right, level (i));
    const float half = top - 0.5f * (top - std::max (left, right));
    int l = at, r = at;
    while (l > 0 && level (l) > half)
        --l;
    while (r + 1 < n && level (r) > half)
        ++r;
    b.q = std::clamp (qFromEdgeRatio (std::sqrt (std::max (1.0005, (double) hz[(std::size_t) r] / hz[(std::size_t) l]))), 1.0, 16.0);
    return b;
}

// ---- edits --------------------------------------------------------------------------------------

void GraphInteraction::put (int band, Field f, double value)
{
    if (const auto& b = now.bands[(std::size_t) band]; f == Field::Range && value != 0.0 && b.classic && b.rangeDb == 0.0 && (open[(std::size_t) band] & (1u << static_cast<int> (f))) == 0 && (! dragsBand() || before[(std::size_t) band].rangeDb == 0.0))
        renew (band); // it never moved: by hand it starts with the dynamics of today
    auto& mask = open[(std::size_t) band];
    const auto bit = 1u << static_cast<int> (f);
    if ((mask & bit) == 0)
    {
        if (fieldValue (model.get (band), f) == value)
            return;
        model.begin (band, f);
        mask |= bit;
    }
    model.set (band, f, value);
    setFieldValue (now.bands[(std::size_t) band], f, params::fieldValue (model.get (band), f));
}

void GraphInteraction::finish (const juce::String& name)
{
    bool any = false;
    for (int k = 0; k < kNumBands; ++k)
    {
        auto& mask = open[(std::size_t) k];
        for (int f = 0; f < params::kNumFields; ++f)
            if (mask & (1u << f))
            {
                model.end (k, static_cast<Field> (f));
                any = true;
            }
        mask = 0;
    }
    closeAt = 0.0;
    if (any || name.isNotEmpty())
        model.closeUndoStep (name);
    refreshBands();
}

void GraphInteraction::refreshBands()
{
    const auto fresh = model.read();
    const double fs = processor.getCurrentSampleRate();
    const bool same = sameCurve (fresh, now) && fs == designRate && design.sampleRate == fs;
    now = fresh;
    if (! same)
    {
        designRate = fs;
        design = makeDesign (now, fs);
    }
    // What belonged to a band that is gone goes with it, whoever took it away.
    for (int k = 0; k < kNumBands; ++k)
        if (! now.bands[(std::size_t) k].used)
        {
            s.selected[(std::size_t) k] = false;
            if (primary == k)
                primary = -1;
            if (s.listening.band == k)
                listen ({});
        }
}

void GraphInteraction::showEverything()
{
    double need = 0.0;
    for (const auto& b : now.bands)
        if (b.active())
        {
            auto c = b;
            c.gainDb *= now.scale;
            need = std::max (need, std::abs (pointLevelDb (c)));
        }
    growRange (need);
}

std::vector<int> GraphInteraction::grouped() const
{
    std::vector<int> v;
    for (const int k : group)
        if (now.bands[(std::size_t) k].used)
            v.push_back (k);
    return v;
}

std::vector<int> GraphInteraction::targets (int band) const
{
    std::vector<int> v;
    if (band < 0)
        return v;
    if (! s.selected[(std::size_t) band])
        return { band };
    for (int k = 0; k < kNumBands; ++k)
        if (s.selected[(std::size_t) k] && now.bands[(std::size_t) k].used)
            v.push_back (k);
    return v;
}

std::vector<int> GraphInteraction::selection() const
{
    std::vector<int> v;
    for (int k = 0; k < kNumBands; ++k)
        if (s.selected[(std::size_t) k] && now.bands[(std::size_t) k].used)
            v.push_back (k);
    return v;
}

void GraphInteraction::select (int band, bool add)
{
    if (! add)
        s.selected.fill (false);
    if (band >= 0)
        s.selected[(std::size_t) band] = true;
    primary = band;
    updateFocus (clock());
    changed();
}

void GraphInteraction::deselect()
{
    s.selected.fill (false);
    primary = -1;
    lingerUntil = 0.0;
    updateFocus (clock());
    placeHud();
    changed();
}

void GraphInteraction::selectAll()
{
    for (int k = 0; k < kNumBands; ++k)
        s.selected[(std::size_t) k] = now.bands[(std::size_t) k].used;
    primary = selection().empty() ? -1 : selection().front();
    updateFocus (clock());
    changed();
}

int GraphInteraction::create (const BandSettings& b, const juce::String& name)
{
    const int k = model.add (b);
    if (k < 0)
    {
        setNotice ("All " + juce::String (kNumBands) + " bands are in use");
        return -1;
    }
    refreshBands();
    closeName = name;
    growRange (pointLevelDb (b) * now.scale);
    select (k);
    return k;
}

void GraphInteraction::growRange (double db)
{
    if (std::abs (db) <= s.plane.rangeDb + 0.01)
        return;
    for (const float r : kRanges)
        if (std::abs (db) <= r + 0.01f || r == kRanges[std::size (kRanges) - 1])
        {
            s.plane.rangeDb = r;
            break;
        }
    // The scale of the drag changed: go on from here.
    before = now.bands;
    offX = offY = offQ = 0.0f;
    changed();
}

void GraphInteraction::keepSpectrum (bool on)
{
    s.showKept = on;
    s.spectrumKeeps += on ? 1 : 0;
    changed();
}

void GraphInteraction::setRange (float db)
{
    s.plane.rangeDb = std::clamp (db, 1.0f, 30.0f);
    placeHud();
    changed();
}

void GraphInteraction::resetView()
{
    s.plane.lowHz = 10.0;
    s.plane.highHz = 30000.0;
    double need = 0.0;
    for (const auto& b : now.bands)
        if (b.active())
        {
            auto c = b;
            c.gainDb *= now.scale;
            need = std::max (need, std::abs (pointLevelDb (c)));
        }
    s.plane.rangeDb = 12.0f;
    growRange (need);
    placeHud();
    changed();
}

void GraphInteraction::beginBandDrag (Pt p, int band)
{
    drag = Drag::Bands;
    dragBand = band;
    group = targets (band);
    start = last = p;
    offX = offY = offQ = 0.0f;
    before = now.bands;
}

void GraphInteraction::dragBands (Pt p, Mods m)
{
    const float k = m.shift ? 0.1f : 1.0f, dx = (p.x - last.x) * k, dy = (p.y - last.y) * k;
    if (m.ctrl)
        offQ -= dy;
    else if (m.alt)
    {
        // One direction only: the one the hand took first.
        if (! altLock)
        {
            altLock = true;
            altHorizontal = std::abs (p.x - start.x) >= std::abs (p.y - start.y);
            if (altHorizontal)
                offY = 0.0f;
            else
                offX = 0.0f;
        }
        (altHorizontal ? offX : offY) += altHorizontal ? dx : dy;
    }
    else
    {
        altLock = false;
        offX += dx;
        offY += dy;
    }
    const double perPixel = s.plane.dbPerPixel(), scale = std::max (0.05, now.scale);
    double highest = 0.0;
    for (const int b : grouped())
    {
        const auto& from = before[(std::size_t) b];
        s.held[(std::size_t) b] = true;
        put (b, Field::Frequency, std::clamp (s.plane.hz (s.plane.x (from.frequency) + offX), kMinBandHz, kMaxBandHz));
        if (shapeHasGain (from.shape))
        {
            const double share = heightShare (from.shape), g = std::clamp (from.gainDb - offY * perPixel / share / scale, -kMaxBandGainDb, kMaxBandGainDb);
            put (b, Field::Gain, g);
            highest = std::max (highest, std::abs (g * share * scale));
        }
        else if (shapeIsCut (from.shape) && shapeHasQ (from.shape, from.slope) && offY != 0.0f)
            put (b, Field::Q, std::clamp (std::pow (10.0, (20.0 * std::log10 (from.q) - offY * perPixel) / 20.0), 0.1, maxQFor (from.shape)));
        if (offQ != 0.0f && shapeHasQ (from.shape, from.slope))
            put (b, Field::Q, std::clamp (from.q * std::exp2 (offQ / 45.0), kMinBandQ, maxQFor (from.shape)));
    }
    const bool outside = p.x < -kOutside || p.x > s.width + kOutside || p.y < -kOutside || p.y > s.height + kOutside;
    s.removing = outside;
    growRange (highest);
}

void GraphInteraction::changeQ (const std::vector<int>& which, double factor)
{
    for (const int k : which)
    {
        const auto& b = now.bands[(std::size_t) k];
        if (shapeHasQ (b.shape, b.slope))
            put (k, Field::Q, std::clamp (b.q * factor, kMinBandQ, maxQFor (b.shape)));
    }
}

void GraphInteraction::moveThreshold (const std::vector<int>& which, int leader, double db)
{
    for (const int k : which)
    {
        const auto& b = before[(std::size_t) k];
        if (! b.dynamic())
            continue;
        if (b.detection == BandDetection::Auto)
        {
            if (! b.classic)
            {
                put (k, Field::Offset, std::clamp (b.offsetDb + db, -24.0, 24.0));
                continue;
            }
            if (k != leader)
                continue;
            put (k, Field::Detection, static_cast<int> (BandDetection::Fixed)); // 0.7: its automatic threshold has no offset
        }
        const double v = b.thresholdDb + db;
        put (k, Field::Threshold, b.classic || b.detection != BandDetection::Relative ? v : std::clamp (v, -24.0, 24.0));
    }
}

void GraphInteraction::moveFull (const std::vector<int>& which, double db)
{
    for (const int k : which)
    {
        const auto& b = before[(std::size_t) k];
        if (! b.dynamic() || b.classic)
            continue;
        const double range = std::min (std::abs (b.rangeDb) * std::max (0.05, now.scale), kMaxBandGainDb), above = std::max (0.2, dynamics::fullAt (range, b.steepness) + db);
        put (k, Field::Steepness, std::clamp (dynamics::slopeFor (range, above), dynamics::kMinSlope, dynamics::kMaxSlope));
    }
}

void GraphInteraction::moveDetection (const std::vector<int>& which, bool high, float pixels)
{
    constexpr double kNarrowest = 1.06; // as narrow as a detector gets (DynamicBands); a narrower band stays as it is
    for (const int k : which)
    {
        const auto& b = before[(std::size_t) k];
        if (! b.dynamic() || b.classic || zoneFollowsSpectrum (b))
            continue;
        const auto region = detectionRegion (b);
        double lo = std::clamp (region.getStart(), kMinBandHz, kMaxBandHz), hi = std::clamp (region.getEnd(), kMinBandHz, kMaxBandHz);
        const auto drawn = thresholdSpan (s.plane, b);
        const double side = s.plane.hz ((high ? std::min (s.plane.x (hi), drawn.getEnd()) : std::max (s.plane.x (lo), drawn.getStart())) + pixels);
        const double narrowest = std::min (kNarrowest, hi / lo);
        if (high)
            hi = std::clamp (side, std::min (kMaxBandHz, lo * narrowest), kMaxBandHz);
        else
            lo = std::clamp (side, kMinBandHz, std::max (kMinBandHz, hi / narrowest));
        put (k, Field::DetectLow, lo);
        put (k, Field::DetectHigh, hi);
        put (k, Field::FreeDetection, 1.0);
    }
}

void GraphInteraction::toggleSpectral (const std::vector<int>& which, BandSpectral mode)
{
    for (const int k : which)
    {
        const auto b = now.bands[(std::size_t) k];
        if (! shapeHasGain (b.shape))
            continue;
        put (k, Field::Spectral, static_cast<int> (mode));
        if (mode == BandSpectral::Off)
            continue;
        if (b.classic)
            renew (k);
        if (b.rangeDb == 0.0)
            put (k, Field::Range, -6.0);
    }
    finish (mode == BandSpectral::Off ? "The whole band moves" : "Spectral band");
}

void GraphInteraction::swapQuietAndLoud (const std::vector<int>& which)
{
    // At rest it takes the place it had when it acted, and the other way round.
    double highest = 0.0;
    for (const int k : which)
    {
        const auto b = now.bands[(std::size_t) k];
        if (! shapeHasGain (b.shape) || b.rangeDb == 0.0)
            continue;
        const double loud = std::clamp (b.gainDb + b.rangeDb, -kMaxBandGainDb, kMaxBandGainDb);
        put (k, Field::Gain, loud);
        put (k, Field::Range, b.gainDb - loud);
        highest = std::max (highest, std::abs (loud * heightShare (b.shape) * now.scale));
    }
    growRange (highest);
    finish ("Swap quiet and loud");
}

void GraphInteraction::renew (int band)
{
    const BandSettings usual;
    const auto b = now.bands[(std::size_t) band];
    put (band, Field::Classic, 0.0);
    // Times that were never touched become the automatic ones; the others stay as they were set.
    put (band, Field::AutoTime, std::abs (b.attackMs - usual.attackMs) < 0.05 && std::abs (b.releaseMs - usual.releaseMs) < 0.5 ? 1.0 : 0.0);
    if (b.detection == BandDetection::Relative)
        put (band, Field::Threshold, std::clamp (b.thresholdDb, -24.0, 24.0));
}

void GraphInteraction::useNewDynamics (const std::vector<int>& which)
{
    for (const int k : which)
        if (now.bands[(std::size_t) k].classic)
            renew (k);
    finish ("New dynamics");
}

void GraphInteraction::cycleListening (int band)
{
    using Mode = Listening::Mode;
    const bool moves = now.bands[(std::size_t) band].dynamic();
    Listening l;
    l.band = band;
    switch (s.listening.band == band ? s.listening.mode : Mode::Off)
    {
        case Mode::Band: l.mode = moves ? Mode::Trigger : Mode::Change; break;
        case Mode::Trigger: l.mode = Mode::Change; break;
        case Mode::Change: l = {}; break;
        default: l.mode = Mode::Band; break;
    }
    listen (l);
    updateHint();
}

void GraphInteraction::changeInput (double db)
{
    const double v = std::clamp (std::round (db * 10.0) / 10.0, -24.0, 24.0);
    model.changeGlobal (params::id::inputGain, v);
    setNotice ("Input " + text::decibels (v), 1.0);
}

void GraphInteraction::stepSlope (const std::vector<int>& which, int steps)
{
    for (const int k : which)
    {
        const auto& b = now.bands[(std::size_t) k];
        if (! shapeHasSlope (b.shape))
            continue;
        const int step = slopeStep (b.shape), next = std::clamp (effectiveSlope (b.shape, b.slope) + steps * step, step, kMaxSlope);
        put (k, Field::Slope, next / 6 - 1);
    }
}

void GraphInteraction::setShape (const std::vector<int>& which, BandShape shape)
{
    for (const int k : which)
    {
        const auto b = reshaped (now.bands[(std::size_t) k], shape);
        put (k, Field::Shape, static_cast<int> (shape));
        put (k, Field::Slope, b.slope / 6 - 1);
        put (k, Field::Q, b.q);
    }
    finish (juce::String ("Shape: ") + bandShapeName (shape));
}

void GraphInteraction::removeSelection()
{
    const auto v = selection();
    if (v.empty())
        return;
    for (const int k : v)
        model.remove (k);
    if (s.listening.band >= 0)
        listen ({});
    finish (v.size() == 1 ? "Remove band" : "Remove bands");
    deselect();
}

void GraphInteraction::clearAll()
{
    for (int k = 0; k < kNumBands; ++k)
        model.remove (k);
    listen ({});
    finish ("Remove every band");
    deselect();
}

void GraphInteraction::copySelection (bool cut)
{
    juce::Array<juce::var> list;
    for (const int k : selection())
        list.add (presets::PresetManager::bandToJson (now.bands[(std::size_t) k]));
    if (list.isEmpty())
        return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("zygote-eq-bands", juce::var (list));
    copyText (juce::JSON::toString (juce::var (o)));
    setNotice (juce::String (list.size()) + (list.size() == 1 ? " band copied" : " bands copied"), 1.2);
    if (cut)
        removeSelection();
}

void GraphInteraction::paste()
{
    const auto v = juce::JSON::parse (copiedText());
    const auto* list = v.getProperty ("zygote-eq-bands", {}).getArray();
    if (list == nullptr || list->isEmpty())
    {
        setNotice ("No bands to paste");
        return;
    }
    s.selected.fill (false);
    int made = 0;
    for (const auto& item : *list)
        if (const int k = model.add (presets::PresetManager::bandFromJson (item)); k >= 0)
        {
            s.selected[(std::size_t) k] = true;
            primary = k;
            ++made;
        }
    finish ("Paste bands");
    showEverything();
    setNotice (juce::String (made) + (made == 1 ? " band pasted" : " bands pasted"), 1.2);
}

void GraphInteraction::duplicateSelection()
{
    const auto v = selection();
    if (v.empty())
        return;
    std::vector<BandSettings> copies;
    for (const int k : v)
    {
        auto b = now.bands[(std::size_t) k];
        b.frequency = std::min (kMaxBandHz, b.frequency * 1.25);
        copies.push_back (b);
    }
    s.selected.fill (false);
    for (const auto& b : copies)
        if (const int k = model.add (b); k >= 0)
        {
            s.selected[(std::size_t) k] = true;
            primary = k;
        }
    finish ("Duplicate bands");
    changed();
}

/** What comes back through the normalised range can be an ulp away from what was stored: left alone, the state would write it as a
    new step within half a second and forget the way forward. */
static void settle (juce::AudioProcessorValueTreeState& state)
{
    for (const auto& child : state.state)
        if (auto* raw = child.hasProperty ("value") ? state.getRawParameterValue (child.getProperty ("id").toString()) : nullptr)
            raw->store ((float) child.getProperty ("value"));
}

void GraphInteraction::undo()
{
    finish ({});
    auto& u = processor.getUndoManager();
    const auto name = u.getUndoDescription();
    if (u.undo())
        setNotice ("Undo" + (name.isNotEmpty() ? ": " + name : juce::String()), 1.2);
    settle (processor.getValueTreeState());
    refreshBands();
    showEverything();
    placeHud();
}

void GraphInteraction::redo()
{
    finish ({});
    auto& u = processor.getUndoManager();
    const auto name = u.getRedoDescription();
    if (u.redo())
        setNotice ("Redo" + (name.isNotEmpty() ? ": " + name : juce::String()), 1.2);
    settle (processor.getValueTreeState());
    refreshBands();
    showEverything();
    placeHud();
}

void GraphInteraction::listen (const Listening& l)
{
    if (l == s.listening)
        return;
    s.listening = l;
    processor.setListening (l);
    changed();
}

void GraphInteraction::setDelta (bool on)
{
    Listening l;
    l.mode = on ? Listening::Mode::Delta : Listening::Mode::Off;
    listen (l);
}

void GraphInteraction::setNotice (const juce::String& t, double seconds)
{
    s.notice = t;
    s.noticeUntil = clock() + seconds;
    changed();
}

void GraphInteraction::setOptions (const GraphOptions& o)
{
    const bool piano = o.piano != s.options.piano;
    s.options = o;
    s.plane.spectrumSpanDb = o.span;
    if (piano && s.width > 0.0f)
        setLayout (s.width, s.height, s.plane.top, s.height - s.meter.getBottom());
    changed();
}

void GraphInteraction::setColourBlind (bool on)
{
    s.colourBlind = on;
    changed();
}

void GraphInteraction::setSketchMode (bool on)
{
    s.sketchMode = on;
    s.sketch.clear();
    if (drag == Drag::Sketch)
        drag = Drag::None; // the stroke is gone, whoever ended it
    s.ghost = false;
    updateHint();
    placeHud();
    changed();
}

void GraphInteraction::setHelp (bool on)
{
    s.help = on;
    if (on)
        closeWheel();
    placeHud();
    changed();
}

void GraphInteraction::setAssist (bool on)
{
    s.options.assist = on;
    findings.clear();
    s.marks.clear();
    peakOn = false;
    nextFindings = 0.0;
    lookedAt = ~0ull;
    setNotice (on && processor.getAdvice().secondsHeard() < dsp::Advisor::kShortestSeconds ? "Listening: play some music" : "", 3.0);
}

void GraphInteraction::setMatchOverlay (std::vector<float> hz, std::vector<float> db)
{
    const auto set = processor.getMatchSettings();
    const double low = hz.empty() ? 0.0 : set.lowHz, high = hz.empty() ? 0.0 : set.highHz;
    if (hz == s.overlayHz && db == s.overlayDb && low == s.matchLowHz && high == s.matchHighHz)
        return;
    s.overlayHz = std::move (hz);
    s.overlayDb = std::move (db);
    s.matchLowHz = low;
    s.matchHighHz = high;
    changed();
}

void GraphInteraction::setExternalSpectrum (juce::String name, std::vector<float> hz, std::vector<float> db, std::vector<float> over)
{
    over.resize (hz.size(), 0.0f);
    if (name == s.externalName && hz == s.externalHz && db == s.externalDb && over == s.externalOver)
        return;
    s.externalName = std::move (name);
    s.externalHz = std::move (hz);
    s.externalDb = std::move (db);
    s.externalOver = std::move (over);
    changed();
}

void GraphInteraction::setLearning (juce::String t)
{
    if (t == s.learning)
        return;
    s.learning = std::move (t);
    changed();
}

bool GraphInteraction::parsePoint (const juce::String& input, BandSettings& b)
{
    // "2.5 kHz +3 dB Q 1.4", "2k5 -3 1.4", "A4", "+3 dB", "q2".
    auto t = input.trim().replaceCharacter (';', ' ');
    juce::StringArray words;
    words.addTokens (t, " \t", {});
    words.removeEmptyStrings();
    // Glue a unit to its number.
    for (int i = words.size(); --i > 0;)
    {
        const auto w = words[i].toLowerCase();
        if (w == "hz" || w == "khz" || w == "db" || w == "k")
        {
            words.set (i - 1, words[i - 1] + words[i]);
            words.remove (i);
        }
        else if (words[i - 1].equalsIgnoreCase ("q"))
        {
            words.set (i - 1, words[i - 1] + words[i]);
            words.remove (i);
        }
    }
    int next = 0; // 0 frequency, 1 gain, 2 Q
    bool any = false;
    for (const auto& word : words)
    {
        const auto w = word.toLowerCase();
        int what = next;
        if (w.startsWithChar ('q'))
            what = 2;
        else if (w.endsWith ("db") || (w.startsWithChar ('+') || w.startsWithChar ('-')))
            what = 1;
        else if (w.endsWith ("hz") || w.containsChar ('k'))
            what = 0;
        if (what == 0)
        {
            const double f = text::parseHertz (word);
            if (f <= 0.0)
                return false;
            b.frequency = std::clamp (f, kMinBandHz, kMaxBandHz);
        }
        else
        {
            constexpr double kNone = -1.0e9;
            const double v = text::parseNumber (what == 2 ? w.trimCharactersAtStart ("q=") : w, kNone);
            if (v == kNone)
                return false;
            if (what == 1)
                b.gainDb = std::clamp (v, -kMaxBandGainDb, kMaxBandGainDb);
            else
                b.q = std::clamp (v, kMinBandQ, maxQFor (b.shape));
        }
        next = what + 1;
        any = true;
    }
    return any;
}

// ---- mouse --------------------------------------------------------------------------------------

void GraphInteraction::useUp()
{
    usedUpAt = clock();
    usedUpPlace = s.mouse;
}

void GraphInteraction::mouseDown (Pt p, Mods m)
{
    if (closeAt > 0.0)
        finish (closeName);
    wheelHit = {};
    refreshBands();
    s.mouseDown = true;
    start = last = p;
    offX = offY = offQ = 0.0f;
    moved = altLock = created = false;
    pressAlt = m.alt;
    pressCtrl = m.ctrl;
    pressShift = m.shift;
    hudNotches = 0.0f;
    drag = Drag::None;
    if (s.help)
    {
        setHelp (false);
        useUp();
        return;
    }
    updatePeaks (p);
    const auto h = hitTest (p);
    applyHover (h, p);

    if (s.wheel)
    {
        useUp();
        if (h.item >= 0)
            wheelRun (h.item);
        else
            closeWheel();
        return;
    }
    if (h.part == Part::Card || h.part == Part::Offer)
    {
        if (m.left && h.part == Part::Offer)
            toggleOffer (h.item);
        else if (m.left && h.item >= 0)
        {
            useUp();
            runOffer (s.offer.buttons[(std::size_t) h.item].action);
        }
        return;
    }
    if (s.sketchMode && m.left && s.plane.contains (p.x, p.y))
    {
        drag = Drag::Sketch;
        s.sketch = { p };
        changed();
        return;
    }
    const bool onBand = h.band >= 0 && (belongsToBand (h.part) || h.part == Part::Area);
    if (m.right)
    {
        if (h.part == Part::Meter || h.part == Part::MeterIn)
        {
            if (onParameterMenu)
                onParameterMenu (h.part == Part::Meter ? params::id::outputGain : params::id::inputGain, { p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f });
            return;
        }
        if (h.part == Part::Hud && h.item >= 0)
        {
            const auto item = s.hudItems[(std::size_t) h.item];
            const bool automatic = item.kind == HudKind::Threshold && s.focus >= 0 && now.bands[(std::size_t) s.focus].detection == BandDetection::Auto;
            if (automatic && onParameterMenu)
                onParameterMenu (params::bandId (s.focus, Field::Offset), item.box.translated (s.hudBox.getX(), s.hudBox.getY()));
            else if (item.kind == HudKind::Shape || fieldOf (item.kind) == Field::Count || fieldOf (item.kind) == Field::Used)
                openWheel (nodeAt (s.focus), s.focus);
            else if (onParameterMenu)
                onParameterMenu (params::bandId (s.focus, fieldOf (item.kind)), item.box.translated (s.hudBox.getX(), s.hudBox.getY()));
            return;
        }
        if (! onBand && ! s.plane.contains (p.x, p.y))
            return;
        openWheel (onBand && h.part == Part::Node ? nodeAt (h.band) : p, onBand ? h.band : -1);
        drag = Drag::Wheel;
        wheelByHold = true;
        return;
    }
    if (m.middle)
    {
        if (! onBand && ! s.plane.contains (p.x, p.y))
            return;
        Listening l;
        l.mode = onBand ? Listening::Mode::Band : Listening::Mode::Region;
        l.band = onBand ? h.band : -1;
        l.frequency = std::clamp (s.plane.hz (p.x), 20.0, 20000.0);
        l.q = 2.5;
        listen (l);
        listenByMouse = true;
        drag = Drag::Listen;
        return;
    }

    switch (h.part)
    {
        case Part::Node:
            if (m.ctrl && m.alt)
            {
                const auto shape = static_cast<BandShape> ((static_cast<int> (now.bands[(std::size_t) h.band].shape) + 1) % kNumBandShapes);
                setShape (targets (h.band), shape);
                setNotice (bandShapeName (shape), 1.0);
                return;
            }
            if (m.alt && m.shift)
            {
                const auto& b = now.bands[(std::size_t) h.band];
                const bool wrap = effectiveSlope (b.shape, b.slope) >= kMaxSlope;
                stepSlope (targets (h.band), wrap ? -20 : 1);
                finish ("Slope");
                return;
            }
            selectedOnPress = s.selected[(std::size_t) h.band];
            if (! selectedOnPress)
                select (h.band, m.ctrl || m.shift);
            else
                primary = h.band;
            beginBandDrag (p, h.band);
            closeName = "Move band";
            break;
        case Part::LowEdge:
        case Part::HighEdge:
        case Part::Range:
        case Part::Threshold:
        case Part::Full:
        case Part::DetectLow:
        case Part::DetectHigh:
            if (! s.selected[(std::size_t) h.band])
                select (h.band);
            beginBandDrag (p, h.band);
            switch (h.part)
            {
                case Part::LowEdge: drag = Drag::LowEdge; break;
                case Part::HighEdge: drag = Drag::HighEdge; break;
                case Part::Range: drag = Drag::Range; break;
                case Part::Full: drag = Drag::Full; break;
                case Part::DetectLow: drag = Drag::DetectLow; break;
                case Part::DetectHigh: drag = Drag::DetectHigh; break;
                default: drag = Drag::Threshold; break;
            }
            closeName = drag == Drag::Range       ? "Dynamic range"
                        : drag == Drag::Threshold ? "Threshold"
                        : drag == Drag::Full      ? "Ratio"
                                                  : (drag == Drag::DetectLow || drag == Drag::DetectHigh ? "Detection" : "Width");
            if (auto& b = before[(std::size_t) h.band]; drag == Drag::Threshold && b.classic && b.detection == BandDetection::Auto)
                b.thresholdDb = processor.getMeters().bandThresholdDb[(std::size_t) h.band].load (std::memory_order_relaxed);
            break;
        case Part::Curve:
        {
            auto b = bandFor ({ p.x, s.plane.y (0.0) });
            b.gainDb = 0.0;
            if (const int k = create (b, m.alt ? "New dynamic band" : "New band"); k >= 0)
            {
                beginBandDrag (p, k);
                if (m.alt)
                    drag = Drag::Range; // the hand pulls out how far it moves with the music
                created = true;
                createdAt = clock();
            }
            break;
        }
        case Part::Peak:
        {
            if (h.item < 0 || h.item >= (int) s.marks.size())
                break;
            if (s.marks[(std::size_t) h.item].kind != GraphMark::Kind::Peak)
            {
                runMark (h.item);
                break;
            }
            auto b = s.marks[(std::size_t) h.item].suggestion;
            b.gainDb = 0.0;
            if (const int k = create (b, "Pull a peak"); k >= 0)
            {
                beginBandDrag (p, k);
                if (m.alt)
                    drag = Drag::Range;
                created = true;
                createdAt = clock();
            }
            break;
        }
        case Part::Area:
            if (! m.alt)
            {
                // Pulled by its line, a band moves like by its point.
                selectedOnPress = s.selected[(std::size_t) h.band];
                if (! selectedOnPress)
                    select (h.band, m.ctrl || m.shift);
                else
                    primary = h.band;
                beginBandDrag (p, h.band);
                closeName = "Move band";
                break;
            }
            [[fallthrough]];
        case Part::Background:
            if (m.alt)
            {
                Listening l;
                l.mode = Listening::Mode::Region;
                l.frequency = std::clamp (s.plane.hz (p.x), 20.0, 20000.0);
                l.q = 2.5;
                listen (l);
                listenByMouse = true;
                drag = Drag::Listen;
                break;
            }
            drag = Drag::Rubber;
            break;
        case Part::FrequencyAxis:
            drag = Drag::Frequency;
            lowBefore = s.plane.lowHz;
            highBefore = s.plane.highHz;
            anchorHz = s.plane.hz (p.x);
            break;
        case Part::GainAxis:
            drag = Drag::Gain;
            rangeBefore = s.plane.rangeDb;
            break;
        case Part::Meter:
            drag = Drag::Output;
            outputBefore = now.outputGainDb;
            break;
        case Part::MeterIn:
            drag = Drag::Input;
            inputBefore = now.inputGainDb;
            break;
        case Part::MatchLow: drag = Drag::MatchLow; break;
        case Part::MatchHigh: drag = Drag::MatchHigh; break;
        case Part::Hud:
            drag = Drag::Hud;
            dragItem = sameValue (p, h.item);
            if (dragItem >= 0)
                dragKind = s.hudItems[(std::size_t) dragItem].kind;
            break;
        default: break;
    }
    placeHud();
    changed();
}

void GraphInteraction::mouseDrag (Pt p, Mods m)
{
    s.mouse = p;
    s.mouseInside = p.x >= 0.0f && p.y >= 0.0f && p.x <= s.width && p.y <= s.height;
    if (drag == Drag::None)
    {
        changed();
        return;
    }
    if (! moved)
    {
        if (distance (p, start) < kDeadZone)
            return;
        moved = true;
        last = start;
    }
    switch (drag)
    {
        case Drag::Bands: dragBands (p, m); break;
        case Drag::LowEdge:
        case Drag::HighEdge:
        {
            offX += (p.x - last.x) * (m.shift ? 0.1f : 1.0f);
            const auto& from = before[(std::size_t) dragBand];
            const double narrow = now.model == GainModel::Proportional && from.shape == BandShape::Bell ? proportionalQ (1.0, from.gainDb * now.scale) : 1.0;
            const double r0 = edgeRatio (from.q * narrow), octaves = offX / s.plane.pixelsPerOctave() * (drag == Drag::HighEdge ? 1.0 : -1.0);
            const double q = std::clamp (qFromEdgeRatio (r0 * std::exp2 (octaves)) / narrow, kMinBandQ, maxQFor (from.shape)), factor = q / from.q;
            for (const int k : grouped())
            {
                s.held[(std::size_t) k] = true;
                const auto& b = before[(std::size_t) k];
                if (shapeHasQ (b.shape, b.slope))
                    put (k, Field::Q, std::clamp (b.q * factor, kMinBandQ, maxQFor (b.shape)));
            }
            break;
        }
        case Drag::Range:
        {
            offY += (p.y - last.y) * (m.shift ? 0.1f : 1.0f);
            const double scale = std::max (0.05, now.scale);
            for (const int k : grouped())
            {
                const auto& b = before[(std::size_t) k];
                if (! shapeHasGain (b.shape))
                    continue;
                s.held[(std::size_t) k] = true;
                double r = std::clamp (b.rangeDb - offY * s.plane.dbPerPixel() / heightShare (b.shape) / scale, -kMaxBandGainDb, kMaxBandGainDb);
                if (std::abs (r) < 0.25)
                    r = 0.0;
                put (k, Field::Range, r);
            }
            break;
        }
        case Drag::Threshold:
        case Drag::Full:
        {
            offY += (p.y - last.y) * (m.shift ? 0.1f : 1.0f);
            const double db = -offY / s.plane.height * s.plane.spectrumSpanDb;
            for (const int k : grouped())
                s.held[(std::size_t) k] = true;
            if (drag == Drag::Full)
                moveFull (grouped(), db);
            else
                moveThreshold (grouped(), dragBand, db);
            break;
        }
        case Drag::DetectLow:
        case Drag::DetectHigh:
            offX += (p.x - last.x) * (m.shift ? 0.1f : 1.0f);
            for (const int k : grouped())
                s.held[(std::size_t) k] = true;
            moveDetection (grouped(), drag == Drag::DetectHigh, offX);
            break;
        case Drag::MatchLow:
        case Drag::MatchHigh:
        {
            auto x = processor.getMatchSettings();
            const double f = std::clamp (s.plane.hz (p.x), 20.0, 20000.0);
            if (drag == Drag::MatchLow)
                x.lowHz = std::min (f, 0.5 * x.highHz);
            else
                x.highHz = std::max (f, 2.0 * x.lowHz);
            processor.setMatchSettings (x);
            s.matchLowHz = x.lowHz;
            s.matchHighHz = x.highHz;
            if (onMatchChanged)
                onMatchChanged();
            break;
        }
        case Drag::Rubber:
            s.rubberOn = true;
            s.rubber = juce::Rectangle<float>::leftTopRightBottom (std::min (start.x, p.x), std::min (start.y, p.y), std::max (start.x, p.x), std::max (start.y, p.y));
            for (int k = 0; k < kNumBands; ++k)
                if (now.bands[(std::size_t) k].used)
                {
                    const auto at = nodeAt (k);
                    const bool in = s.rubber.contains (at.x, at.y);
                    s.selected[(std::size_t) k] = in || ((pressCtrl || pressShift) && s.selected[(std::size_t) k]);
                    if (in)
                        primary = k;
                }
            break;
        case Drag::Frequency:
        {
            // Sideways: move. Up and down: zoom around the frequency that was taken.
            const double octaves = std::log2 (highBefore / lowBefore), zoom = std::exp2 ((p.y - start.y) / 90.0);
            const double span = std::clamp (octaves * zoom, 1.0, std::log2 (30000.0 / 10.0));
            const double t = std::log2 (anchorHz / lowBefore) / octaves + (p.x - start.x) / s.plane.width;
            double low = std::log2 (anchorHz) - t * span;
            low = std::clamp (low, std::log2 (10.0), std::log2 (30000.0) - span);
            s.plane.lowHz = std::exp2 (low);
            s.plane.highHz = std::exp2 (low + span);
            break;
        }
        case Drag::Gain: setRange (std::clamp (rangeBefore * (float) std::exp2 ((p.y - start.y) / 110.0), 3.0f, 30.0f)); break;
        case Drag::Output:
        {
            offY += (p.y - last.y) * (m.shift ? 0.1f : 1.0f);
            const double v = std::clamp (outputBefore - offY * 0.08, -24.0, 24.0);
            model.changeGlobal (params::id::outputGain, std::round (v * 10.0) / 10.0);
            setNotice ("Output " + text::decibels (std::round (v * 10.0) / 10.0), 1.0);
            break;
        }
        case Drag::Input:
            offY += (p.y - last.y) * (m.shift ? 0.1f : 1.0f);
            changeInput (inputBefore - offY * 0.08);
            break;
        case Drag::Hud:
            if (dragItem >= 0)
            {
                const auto kind = dragKind;
                if (isValue (kind) || kind == HudKind::Slope)
                    adjust (kind, -(p.y - last.y) / (kind == HudKind::Slope ? 14.0 : 5.0), m.shift);
            }
            break;
        case Drag::Listen:
            if (s.listening.mode == Listening::Mode::Region)
            {
                auto l = s.listening;
                l.frequency = std::clamp (s.plane.hz (p.x), 20.0, 20000.0);
                listen (l);
            }
            break;
        case Drag::Wheel:
            applyHover (hitTest (p), p);
            wheelMove (p);
            break;
        case Drag::Sketch:
            if (distance (s.sketch.back(), p) > 1.5f)
                s.sketch.push_back ({ std::clamp (p.x, s.plane.left, s.plane.right()), std::clamp (p.y, s.plane.top, s.plane.bottom()) });
            break;
        case Drag::None: break;
    }
    last = p;
    refreshBands();
    updateFocus (clock());
    placeHud();
    updateHint();
    changed();
}

void GraphInteraction::mouseUp (Pt p, Mods)
{
    const auto was = drag;
    drag = Drag::None;
    s.mouseDown = false;
    s.held.fill (false);
    const bool removing = std::exchange (s.removing, false);
    switch (was)
    {
        case Drag::Bands:
            if (removing)
            {
                const auto v = grouped();
                for (const int k : v)
                    model.remove (k);
                finish (v.size() == 1 ? "Remove band" : "Remove bands");
                deselect();
                break;
            }
            if (! moved && ! created && dragBand >= 0)
            {
                if (pressAlt)
                {
                    const bool on = ! now.bands[(std::size_t) dragBand].on;
                    for (const int k : targets (dragBand))
                        put (k, Field::On, on ? 1.0 : 0.0);
                    finish (on ? "Switch band on" : "Switch band off");
                }
                else if (pressCtrl)
                {
                    if (selectedOnPress)
                        s.selected[(std::size_t) dragBand] = false;
                }
                else if (pressShift && primary >= 0)
                {
                    // Every band between the last selected one and this one.
                    double lo = now.bands[(std::size_t) dragBand].frequency, hi = lo;
                    for (const int k : selection())
                    {
                        lo = std::min (lo, now.bands[(std::size_t) k].frequency);
                        hi = std::max (hi, now.bands[(std::size_t) k].frequency);
                    }
                    for (int k = 0; k < kNumBands; ++k)
                        if (const auto& b = now.bands[(std::size_t) k]; b.used && b.frequency >= lo && b.frequency <= hi)
                            s.selected[(std::size_t) k] = true;
                }
                else
                    select (dragBand);
            }
            finish (moved || created ? closeName : juce::String());
            break;
        case Drag::LowEdge:
        case Drag::HighEdge:
        case Drag::Range:
        case Drag::Threshold:
        case Drag::Full:
        case Drag::DetectLow:
        case Drag::DetectHigh: finish (moved || created ? closeName : juce::String()); break;
        case Drag::Input:
            if (moved)
                finish ("Input gain");
            break;
        case Drag::Rubber:
            if (! moved)
            {
                if (! pressCtrl && ! pressShift)
                    deselect();
            }
            s.rubberOn = false;
            break;
        case Drag::Listen:
            if (listenByMouse)
                listen ({});
            listenByMouse = false;
            break;
        case Drag::Wheel:
            // Press, move, let go: the menu in one gesture. A plain click leaves it open.
            if (moved && distance (p, start) > 14.0f && s.wheel)
            {
                const auto h = hitTest (p);
                if (h.item >= 0)
                    wheelRun (h.item);
                else if (distance (p, start) > WheelShape::hole)
                    closeWheel();
            }
            wheelByHold = false;
            break;
        case Drag::Hud:
            if (moved && (isValue (dragKind) || dragKind == HudKind::Slope))
                finish (closeName);
            else if (dragItem >= 0 && dragItem < (int) s.hudItems.size() && s.hudItems[(std::size_t) dragItem].kind == dragKind
                     && (! moved || s.hudItems[(std::size_t) dragItem].box.contains (p.x - s.hudBox.getX(), p.y - s.hudBox.getY())))
                hudClick (dragItem, p); // a button stays one when the hand slips a little
            break;
        case Drag::Sketch: finishSketch(); break;
        case Drag::Output:
            if (moved)
                finish ("Output gain");
            else
            {
                ++s.meterResets;
                processor.resetIntegratedLoudness();
            }
            break;
        case Drag::Frequency:
        case Drag::Gain:
        case Drag::MatchLow:
        case Drag::MatchHigh:
        case Drag::None: break;
    }
    dragBand = dragItem = -1;
    refreshBands();
    if (p.x >= 0.0f && p.y >= 0.0f && p.x <= s.width && p.y <= s.height)
    {
        applyHover (hitTest (p), p);
        updateFocus (clock());
    }
    placeHud();
    changed();
}

void GraphInteraction::mouseDoubleClick (Pt p, Mods m)
{
    if (s.wheel || s.help || s.sketchMode || m.right || m.middle || m.alt || m.ctrl || isUsedUp (p))
        return;
    refreshBands();
    const auto h = hitTest (p);
    if (h.part == Part::Card || h.part == Part::Offer)
        return;
    switch (h.part)
    {
        case Part::Node:
        {
            if (clock() - createdAt < 0.7)
                break; // the first click has just made this band
            if (! onType)
                break;
            const auto& b = now.bands[(std::size_t) h.band];
            auto t = text::hertz (b.frequency);
            if (shapeHasGain (b.shape))
                t << "  " << text::decibels (b.gainDb, 2);
            if (shapeHasQ (b.shape, b.slope))
                t << "  " << text::quality (b.q);
            const auto at = nodeAt (h.band);
            const int band = h.band;
            onType ({ at.x - 105.0f, at.y - 14.0f, 210.0f, 28.0f }, t, [this, band] (juce::String typed) {
                auto next = model.get (band);
                if (! next.used || ! parsePoint (typed, next))
                {
                    setNotice ("Type a frequency, a gain and a Q: 2.5k -3 1.4");
                    return;
                }
                model.write (band, next);
                finish ("Type a band");
                growRange (pointLevelDb (next) * now.scale);
                placeHud();
            });
            break;
        }
        case Part::LowEdge:
        case Part::HighEdge:
            for (const int k : targets (h.band))
                put (k, Field::Q, now.bands[(std::size_t) k].shape == BandShape::Notch ? 8.0 : 1.0);
            finish ("Width");
            break;
        case Part::Range:
            for (const int k : targets (h.band))
                put (k, Field::Range, 0.0);
            finish ("Dynamic range");
            break;
        case Part::Threshold:
            for (const int k : targets (h.band))
            {
                put (k, Field::Detection, static_cast<int> (BandDetection::Auto));
                put (k, Field::Offset, 0.0);
            }
            finish ("Automatic threshold");
            break;
        case Part::Full:
            for (const int k : targets (h.band))
                put (k, Field::Steepness, BandSettings {}.steepness);
            finish ("Ratio");
            break;
        case Part::DetectLow:
        case Part::DetectHigh:
            for (const int k : targets (h.band))
                put (k, Field::FreeDetection, 0.0);
            finish ("Detection");
            break;
        case Part::MeterIn:
            changeInput (0.0);
            finish ("Input gain");
            break;
        case Part::Hud:
        {
            const int item = sameValue (p, h.item);
            if (item >= 0 && s.focus >= 0 && clock() - clickedAt < 0.7)
                if (const auto kind = s.hudItems[(std::size_t) item].kind; kind == HudKind::Range || kind == HudKind::Note)
                {
                    // The two clicks have already switched it: as it was, then the field.
                    for (const int k : targets (s.focus))
                        for (int f = 1; f < params::kNumFields; ++f)
                            put (k, static_cast<Field> (f), params::fieldValue (clickedEarlier[(std::size_t) k], static_cast<Field> (f)));
                    finish (kind == HudKind::Range ? "Dynamic range" : "Frequency");
                    placeHud();
                }
            hudType (sameValue (p, item)); // the row is as it was again
            break;
        }
        case Part::FrequencyAxis:
            s.plane.lowHz = 10.0;
            s.plane.highHz = 30000.0;
            break;
        case Part::GainAxis:
        {
            const double lo = s.plane.lowHz, hi = s.plane.highHz;
            resetView();
            s.plane.lowHz = lo;
            s.plane.highHz = hi;
            break;
        }
        case Part::Meter:
            model.changeGlobal (params::id::outputGain, 0.0);
            finish ("Output gain");
            setNotice ("Output 0 dB", 1.0);
            break;
        case Part::Area:
        case Part::Background:
            if (clock() - createdAt < 0.7)
                break;
            if (create (bandFor (p), "New band") >= 0)
                finish ("New band");
            createdAt = clock();
            break;
        default: break;
    }
    refreshBands();
    applyHover (hitTest (p), p);
    updateFocus (clock());
    placeHud();
    changed();
}

void GraphInteraction::mouseWheel (Pt p, float notches, Mods m)
{
    if (notches == 0.0f || s.help || drag == Drag::Sketch)
        return;
    refreshBands();
    const double t = clock();
    auto later = [&] (const juce::String& name) {
        if (closeAt > 0.0 && (name != closeName || hudTurns))
            finish (closeName);
        hudTurns = false;
        closeName = name;
        closeAt = t + kGestureSeconds;
    };
    auto slopes = [&] (const std::vector<int>& which) {
        slopeNotches += notches;
        const int steps = (int) std::trunc (slopeNotches);
        if (steps == 0)
            return;
        slopeNotches -= (float) steps;
        later ("Slope");
        stepSlope (which, steps);
    };
    if (s.wheel)
    {
        if (s.wheelBand >= 0)
        {
            slopes (targets (s.wheelBand));
            refreshBands();
            buildWheel();
            wheelMove (p);
        }
        return;
    }
    if (drag == Drag::Listen && s.listening.mode == Listening::Mode::Region)
    {
        auto l = s.listening;
        l.q = std::clamp (l.q * std::exp2 (notches / 3.0), 0.5, 12.0);
        listen (l);
        return;
    }
    // A turn of the wheel can move the point away from a mouse that stands still: the target stays the same.
    const bool still = wheelHit.part != Part::None && wheelHit.part != Part::Hud && distance (p, wheelPos) < 4.0f && (wheelHit.band < 0 || now.bands[(std::size_t) wheelHit.band].used);
    const auto h = still ? wheelHit : hitTest (p);
    wheelHit = h;
    wheelPos = p;
    const double fine = m.shift ? 0.1 : 1.0;
    std::vector<int> which;
    bool zoom = false;
    switch (h.part)
    {
        case Part::Hud: hudWheel (h.item, notches, m.shift); break;
        case Part::Meter:
        {
            const double v = std::clamp (std::round ((now.outputGainDb + notches * 0.5 * (m.shift ? 0.2 : 1.0)) * 10.0) / 10.0, -24.0, 24.0);
            later ("Output gain");
            model.changeGlobal (params::id::outputGain, v);
            setNotice ("Output " + text::decibels (v), 1.0);
            break;
        }
        case Part::MeterIn:
            later ("Input gain");
            changeInput (now.inputGainDb + notches * 0.5 * (m.shift ? 0.2 : 1.0));
            break;
        case Part::GainAxis:
        {
            rangeNotches += notches;
            const int steps = (int) std::trunc (rangeNotches);
            rangeNotches -= (float) steps;
            int at = 0;
            while (at + 1 < (int) std::size (kRanges) && kRanges[at] < s.plane.rangeDb - 0.05f)
                ++at;
            if (steps != 0)
                setRange (kRanges[std::clamp (at - steps, 0, (int) std::size (kRanges) - 1)]);
            break;
        }
        case Part::Node:
        case Part::LowEdge:
        case Part::HighEdge:
        case Part::Range: which = targets (h.band); break;
        case Part::Threshold:
            later ("Threshold");
            before = now.bands;
            if (auto& b = before[(std::size_t) h.band]; b.classic && b.detection == BandDetection::Auto)
                b.thresholdDb = processor.getMeters().bandThresholdDb[(std::size_t) h.band].load (std::memory_order_relaxed);
            moveThreshold (targets (h.band), h.band, notches * fine);
            break;
        case Part::Full:
            later ("Ratio");
            before = now.bands;
            moveFull (targets (h.band), notches * fine);
            break;
        case Part::DetectLow:
        case Part::DetectHigh:
            later ("Detection");
            before = now.bands;
            moveDetection (targets (h.band), h.part == Part::DetectHigh, (float) (notches * fine) * s.plane.pixelsPerOctave() / 12.0f);
            break;
        case Part::Area:
        case Part::Background:
        case Part::Curve:
        case Part::Peak:
            which = h.part == Part::Area ? targets (h.band) : selection();
            zoom = which.empty();
            break;
        case Part::FrequencyAxis: zoom = true; break;
        default: break;
    }
    if (zoom)
    {
        const double octaves = std::log2 (s.plane.highHz / s.plane.lowHz), span = std::clamp (octaves * std::exp2 (-notches * 0.32), 1.0, std::log2 (30000.0 / 10.0));
        const double at = std::log2 (s.plane.hz (p.x)), share = (p.x - s.plane.left) / s.plane.width;
        const double low = std::clamp (at - share * span, std::log2 (10.0), std::log2 (30000.0) - span);
        s.plane.lowHz = std::exp2 (low);
        s.plane.highHz = std::exp2 (low + span);
    }
    if (! which.empty())
    {
        if (m.ctrl && m.alt)
        {
            // What the band does always becomes what it does only when it acts, and back: the loudest point stays where it is.
            later ("Gain into range");
            double highest = 0.0;
            for (const int k : which)
                if (const auto b = now.bands[(std::size_t) k]; shapeHasGain (b.shape))
                {
                    const double by = notches * (m.shift ? 0.1 : 0.5), reach = std::clamp (b.gainDb + b.rangeDb, -kMaxBandGainDb, kMaxBandGainDb);
                    const double g = std::clamp (b.gainDb + by, std::max (-kMaxBandGainDb, reach - kMaxBandGainDb), std::min (kMaxBandGainDb, reach + kMaxBandGainDb));
                    put (k, Field::Gain, g);
                    put (k, Field::Range, std::abs (reach - g) < 0.02 ? 0.0 : reach - g);
                    highest = std::max (highest, std::abs (g * heightShare (b.shape) * now.scale));
                }
            growRange (highest);
        }
        else if (m.ctrl)
        {
            later ("Gain");
            double highest = 0.0;
            for (const int k : which)
                if (const auto& b = now.bands[(std::size_t) k]; shapeHasGain (b.shape))
                {
                    put (k, Field::Gain, std::clamp (b.gainDb + notches * (m.shift ? 0.1 : 0.5), -kMaxBandGainDb, kMaxBandGainDb));
                    highest = std::max (highest, std::abs (now.bands[(std::size_t) k].gainDb * heightShare (b.shape) * now.scale));
                }
            growRange (highest);
        }
        else if (m.alt || h.part == Part::Range)
        {
            later ("Dynamic range");
            for (const int k : which)
                if (const auto& b = now.bands[(std::size_t) k]; shapeHasGain (b.shape))
                {
                    double r = b.rangeDb + notches * (m.shift ? 0.1 : 0.5);
                    if (b.rangeDb != 0.0 && r * b.rangeDb < 0.0)
                        r = 0.0; // stops at static on the way through
                    put (k, Field::Range, std::clamp (r, -kMaxBandGainDb, kMaxBandGainDb));
                }
        }
        else
        {
            std::vector<int> cuts, others;
            for (const int k : which)
                (shapeIsCut (now.bands[(std::size_t) k].shape) || ! shapeHasQ (now.bands[(std::size_t) k].shape, now.bands[(std::size_t) k].slope) ? cuts : others).push_back (k);
            if (! others.empty())
            {
                later ("Width");
                changeQ (others, std::exp2 (notches * (m.shift ? 0.03 : 0.25)));
            }
            if (! cuts.empty())
                slopes (cuts);
        }
    }
    refreshBands();
    applyHover (hitTest (p), p);
    if (still && h.band >= 0 && h.part != Part::Hud)
        s.hoverBand = h.band; // lit while it is turned
    updateFocus (t);
    placeHud();
    changed();
}

// ---- the read-out -------------------------------------------------------------------------------

void GraphInteraction::adjust (HudKind kind, double steps, bool fine)
{
    if (s.focus < 0)
        return;
    const auto which = targets (s.focus);
    auto each = [&] (Field f, auto&& next) {
        for (const int k : which)
            put (k, f, next (now.bands[(std::size_t) k]));
    };
    auto whole = [&] {
        hudNotches += (float) steps;
        const int n = (int) std::trunc (hudNotches);
        hudNotches -= (float) n;
        return n;
    };
    switch (kind)
    {
        case HudKind::Frequency:
        case HudKind::Note:
            closeName = "Frequency";
            each (Field::Frequency, [&] (const BandSettings& b) { return std::clamp (b.frequency * std::exp2 (steps * (fine ? 1.0 / 240.0 : 1.0 / 24.0)), kMinBandHz, kMaxBandHz); });
            break;
        case HudKind::Gain:
            closeName = "Gain";
            each (Field::Gain, [&] (const BandSettings& b) { return std::clamp (b.gainDb + steps * (fine ? 0.05 : 0.5), -kMaxBandGainDb, kMaxBandGainDb); });
            growRange (std::abs (now.bands[(std::size_t) s.focus].gainDb * heightShare (now.bands[(std::size_t) s.focus].shape) * now.scale));
            break;
        case HudKind::Q:
            closeName = "Width";
            each (Field::Q, [&] (const BandSettings& b) { return std::clamp (b.q * std::exp2 (steps * (fine ? 0.03 : 0.2)), kMinBandQ, maxQFor (b.shape)); });
            break;
        case HudKind::Range:
            closeName = "Dynamic range";
            each (Field::Range, [&] (const BandSettings& b) { return std::clamp (b.rangeDb + steps * (fine ? 0.05 : 0.5), -kMaxBandGainDb, kMaxBandGainDb); });
            break;
        case HudKind::Threshold:
            closeName = "Threshold";
            before = now.bands;
            moveThreshold (which, s.focus, steps * (fine ? 0.1 : 1.0));
            break;
        case HudKind::Ratio:
            closeName = "Ratio";
            // Even steps of the ratio itself: 2:1, 3:1 ... are as far apart for the hand as for the ear.
            each (Field::Steepness, [&] (const BandSettings& b) { return std::clamp (b.steepness * std::exp2 (steps * (fine ? 0.02 : 0.12)), dynamics::kMinSlope, dynamics::kMaxSlope); });
            break;
        case HudKind::Speed:
            closeName = "Speed";
            each (Field::Speed, [&] (const BandSettings& b) {
                const double v = std::clamp (b.speed * std::exp2 (steps * (fine ? 0.05 : 0.25)), 0.125, 8.0);
                return std::abs (v - 1.0) < 0.02 ? 1.0 : v;
            });
            break;
        case HudKind::Spectral:
            closeName = "Spectral band";
            if (const int n = whole(); n != 0)
                each (Field::Spectral, [&] (const BandSettings& b) { return std::clamp (static_cast<int> (b.spectral) + n, 0, kNumBandSpectrals - 1); });
            break;
        case HudKind::Attack:
            closeName = "Attack";
            each (Field::Attack, [&] (const BandSettings& b) { return b.attackMs * std::exp2 (steps * (fine ? 0.02 : 0.15)); });
            break;
        case HudKind::Release:
            closeName = "Release";
            each (Field::Release, [&] (const BandSettings& b) { return b.releaseMs * std::exp2 (steps * (fine ? 0.02 : 0.15)); });
            break;
        case HudKind::Slope:
            closeName = "Slope";
            if (const int n = whole(); n != 0)
                stepSlope (which, n);
            break;
        case HudKind::Shape:
            closeName = "Shape";
            if (const int n = whole(); n != 0)
            {
                const int count = kNumBandShapes, next = ((static_cast<int> (now.bands[(std::size_t) s.focus].shape) - n) % count + count) % count;
                for (const int k : which)
                {
                    const auto b = reshaped (now.bands[(std::size_t) k], static_cast<BandShape> (next));
                    put (k, Field::Shape, next);
                    put (k, Field::Slope, b.slope / 6 - 1);
                    put (k, Field::Q, b.q);
                }
            }
            break;
        case HudKind::Placement:
            closeName = "Placement";
            if (const int n = whole(); n != 0)
                each (Field::Placement, [&] (const BandSettings& b) { return std::clamp (static_cast<int> (b.placement) - n, 0, kNumStereoModes - 1); });
            break;
        case HudKind::Detection:
            closeName = "Detection";
            if (const int n = whole(); n != 0)
                for (const int k : which)
                    if (const int next = std::clamp (static_cast<int> (now.bands[(std::size_t) k].detection) - n, 0, kNumBandDetections - 1); next != static_cast<int> (now.bands[(std::size_t) k].detection))
                        chooseDetection (k, static_cast<BandDetection> (next));
            break;
        default: break;
    }
    refreshBands();
}

void GraphInteraction::chooseDetection (int band, BandDetection next)
{
    const auto b = now.bands[(std::size_t) band];
    const double level = processor.getMeters().bandThresholdDb[(std::size_t) band].load (std::memory_order_relaxed);
    put (band, Field::Detection, static_cast<int> (next));
    if (next == BandDetection::Relative)
        put (band, Field::Threshold, b.classic || b.spectral == BandSpectral::Off ? 6.0 : 4.0);
    else if (next == BandDetection::Fixed)
        put (band, Field::Threshold, level > -100.0 ? std::round (level) : -30.0);
}

void GraphInteraction::hudWheel (int item, float notches, bool fine)
{
    if (item < 0 || item >= (int) s.hudItems.size())
        return;
    const auto kind = s.hudItems[(std::size_t) item].kind;
    if (closeAt > 0.0 && (kind != wheelKind || ! hudTurns))
        finish (closeName);
    wheelKind = kind;
    hudTurns = true;
    adjust (kind, notches, fine);
    closeAt = clock() + kGestureSeconds;
}

int GraphInteraction::sameValue (Pt p, int item) const
{
    if (clock() - clickedAt > 0.5 || distance (p, clickedPlace) > 6.0f)
        return item;
    for (std::size_t i = 0; i < s.hudItems.size(); ++i)
        if (s.hudItems[i].kind == clickedKind)
            return (int) i;
    return -1; // it has gone
}

void GraphInteraction::hudClick (int item, Pt p)
{
    if (item < 0 || item >= (int) s.hudItems.size() || s.focus < 0)
        return;
    const int band = s.focus;
    const auto which = targets (band);
    const auto b = now.bands[(std::size_t) band];
    clickedEarlier = clock() - clickedAt > 0.7 ? now.bands : clickedBefore;
    clickedBefore = now.bands;
    clickedAt = clock();
    clickedPlace = p;
    clickedKind = s.hudItems[(std::size_t) item].kind;
    if (const auto kind = s.hudItems[(std::size_t) item].kind; kind == HudKind::Shape || kind == HudKind::Delete || kind == HudKind::Update)
        useUp(); // something else is under the mouse now
    switch (s.hudItems[(std::size_t) item].kind)
    {
        case HudKind::Note:
            put (band, Field::Frequency, std::clamp (text::nearestNoteHz (b.frequency), kMinBandHz, kMaxBandHz));
            finish ("Tune to the note");
            break;
        case HudKind::Shape: openWheel (nodeAt (band), band); break;
        case HudKind::Slope:
            stepSlope (which, effectiveSlope (b.shape, b.slope) >= kMaxSlope ? -20 : 1);
            finish ("Slope");
            break;
        case HudKind::Placement:
            for (const int k : which)
                put (k, Field::Placement, (static_cast<int> (b.placement) + 1) % kNumStereoModes);
            finish ("Placement");
            break;
        case HudKind::Range:
            for (const int k : which)
                put (k, Field::Range, b.rangeDb != 0.0 ? 0.0 : -6.0);
            finish ("Dynamic band");
            break;
        case HudKind::Solo: cycleListening (band); break;
        case HudKind::Power:
            for (const int k : which)
                put (k, Field::On, b.on ? 0.0 : 1.0);
            finish (b.on ? "Switch band off" : "Switch band on");
            break;
        case HudKind::Delete:
            for (const int k : which)
                model.remove (k);
            if (s.listening.band >= 0)
                listen ({});
            finish ("Remove band");
            deselect();
            break;
        case HudKind::Detection:
        {
            const auto next = static_cast<BandDetection> ((static_cast<int> (b.detection) + 1) % kNumBandDetections);
            for (const int k : which)
                chooseDetection (k, next);
            finish ("Detection");
            break;
        }
        case HudKind::Times:
        {
            // By hand they start from what the automatic ones are here.
            for (const int k : which)
            {
                const auto t = dynamics::automaticTimes (now.bands[(std::size_t) k].frequency, now.bands[(std::size_t) k].speed);
                put (k, Field::AutoTime, b.autoTime ? 0.0 : 1.0);
                if (b.autoTime)
                {
                    put (k, Field::Attack, 1000.0 * t.attack);
                    put (k, Field::Release, 1000.0 * t.release);
                }
            }
            finish (b.autoTime ? "Times by hand" : "Automatic times");
            break;
        }
        case HudKind::Spectral: toggleSpectral (which, static_cast<BandSpectral> ((static_cast<int> (b.spectral) + 1) % kNumBandSpectrals)); break;
        case HudKind::Swap: swapQuietAndLoud (which); break;
        case HudKind::Update: useNewDynamics (which); break;
        case HudKind::Sidechain:
            for (const int k : which)
                put (k, Field::Sidechain, b.sidechain ? 0.0 : 1.0);
            finish ("Side-chain");
            break;
        default: break;
    }
}

void GraphInteraction::hudType (int item)
{
    if (! onType || item < 0 || item >= (int) s.hudItems.size() || s.focus < 0)
        return;
    const auto kind = s.hudItems[(std::size_t) item].kind;
    if (! isValue (kind) && kind != HudKind::Note)
        return;
    const auto& b = now.bands[(std::size_t) s.focus];
    juce::String first;
    switch (kind)
    {
        case HudKind::Gain: first = juce::String (b.gainDb, 2); break;
        case HudKind::Q: first = juce::String (b.q, 3); break;
        case HudKind::Range: first = juce::String (b.rangeDb, 2); break;
        case HudKind::Threshold: first = juce::String (b.detection == BandDetection::Auto ? b.offsetDb : b.thresholdDb, 1); break;
        case HudKind::Ratio: first = text::ratio (b.steepness); break;
        case HudKind::Speed: first = juce::String (b.speed, 2); break;
        case HudKind::Attack: first = juce::String (b.attackMs, 1); break;
        case HudKind::Release: first = juce::String (b.releaseMs, 1); break;
        case HudKind::Note: first = text::note (b.frequency); break;
        default: first = text::hertz (b.frequency); break;
    }
    const int band = s.focus;
    auto box = s.hudItems[(std::size_t) item].box.translated (s.hudBox.getX(), s.hudBox.getY());
    onType (box.withSizeKeepingCentre (std::max (box.getWidth(), 92.0f), 26.0f), first, [this, band, kind] (juce::String typed) {
        const auto which = targets (band);
        double v = 0.0;
        if (kind == HudKind::Frequency || kind == HudKind::Note)
        {
            v = text::parseHertz (typed);
            if (v <= 0.0)
            {
                setNotice ("Type a frequency (2.5k) or a note (A4)");
                return;
            }
            v = std::clamp (v, kMinBandHz, kMaxBandHz);
        }
        else if (kind == HudKind::Ratio)
        {
            v = text::parseRatio (typed, 0.0);
            if (v <= 0.0)
            {
                setNotice ("Type a ratio: 4:1, or 4");
                return;
            }
            v = std::clamp (v, dynamics::kMinSlope, dynamics::kMaxSlope);
        }
        else
        {
            constexpr double kNone = -1.0e9;
            v = text::parseNumber (typed.trim().trimCharactersAtStart ("Qqx= "), kNone);
            if (v == kNone)
            {
                setNotice ("Type a number");
                return;
            }
        }
        for (const int k : which)
        {
            const auto c = now.bands[(std::size_t) k];
            const bool offset = kind == HudKind::Threshold && c.detection == BandDetection::Auto;
            put (k, offset ? Field::Offset : fieldOf (kind), kind == HudKind::Q ? std::clamp (v, kMinBandQ, maxQFor (c.shape)) : (offset ? std::clamp (v, -24.0, 24.0) : v));
        }
        finish ("Type a value");
        const auto& b2 = now.bands[(std::size_t) band];
        growRange (std::abs (b2.gainDb * heightShare (b2.shape) * now.scale));
        placeHud();
    });
}

// ---- the round menu -----------------------------------------------------------------------------

void GraphInteraction::openWheel (Pt at, int band)
{
    finish ({});
    wheelPress = at;
    const float reach = WheelShape::outer + 10.0f;
    auto fit = [reach] (float v, float low, float high) { return high - low < 2.0f * reach ? 0.5f * (low + high) : std::clamp (v, low + reach, high - reach); };
    s.wheelAt = { fit (at.x, 0.0f, s.width), fit (at.y, 0.0f, s.height) };
    s.wheelBand = band;
    if (band >= 0 && ! s.selected[(std::size_t) band])
        select (band);
    s.wheel = true;
    s.wheelHot = -1;
    s.ghost = false;
    buildWheel();
    wheelMove (at);
    placeHud();
    updateHint();
    changed();
}

void GraphInteraction::buildWheel()
{
    constexpr float kTau = juce::MathConstants<float>::twoPi;
    s.wheelItems.clear();
    // The shapes stand where they act: lows on the left, highs on the right, the bell on top.
    static constexpr BandShape order[] { BandShape::Bell, BandShape::HighShelf, BandShape::HighCut, BandShape::FlatTilt, BandShape::BandPass,
                                         BandShape::Notch, BandShape::AllPass, BandShape::Tilt, BandShape::LowCut, BandShape::LowShelf };
    const bool onBand = s.wheelBand >= 0;
    const auto b = onBand ? now.bands[(std::size_t) s.wheelBand] : BandSettings {};
    constexpr float step = kTau / (float) std::size (order);
    for (std::size_t i = 0; i < std::size (order); ++i)
    {
        const float mid = -0.25f * kTau + step * (float) i;
        s.wheelItems.push_back ({ WheelAction::Shape, static_cast<int> (order[i]), 0, mid - 0.5f * step, mid + 0.5f * step, bandShapeName (order[i]), describe (order[i]), onBand && b.shape == order[i], true });
    }
    struct Outer
    {
        WheelAction action;
        int value;
        const char* label;
        const char* detail;
        bool on, enabled;
    };
    std::vector<Outer> outer;
    if (onBand)
    {
        auto place = [&] (StereoMode m, const char* detail) { outer.push_back ({ WheelAction::Placement, static_cast<int> (m), stereoModeName (m), detail, b.placement == m, true }); };
        const bool solo = s.listening.mode == Listening::Mode::Band && s.listening.band == s.wheelBand;
        place (StereoMode::Stereo, "acts on the whole signal");
        place (StereoMode::Side, "acts on what differs between left and right");
        place (StereoMode::Right, "acts on the right channel");
        const bool spectral = b.spectral != BandSpectral::Off && b.rangeDb != 0.0;
        outer.push_back ({ WheelAction::Dynamic, 0, "Dynamic", "the band moves with the music", b.rangeDb != 0.0 && ! spectral, shapeHasGain (b.shape) });
        outer.push_back ({ WheelAction::Spectral, 0, "Spectral", "only the frequencies that stand out move", spectral, shapeHasGain (b.shape) });
        outer.push_back ({ WheelAction::Solo, 0, "Solo", "hear only what this band acts on", solo, true });
        outer.push_back ({ WheelAction::Bypass, 0, b.on ? "Bypass" : "Enable", "switch the band off and on", ! b.on, true });
        outer.push_back ({ WheelAction::Delete, 0, "Delete", "remove the band", false, true });
        outer.push_back ({ WheelAction::Invert, 0, "Invert", "boost becomes cut", false, shapeHasGain (b.shape) });
        outer.push_back ({ WheelAction::Split, 0, "Split", "one band for the mid, one for the side", false, b.placement == StereoMode::Stereo && model.firstFree() >= 0 });
        outer.push_back ({ WheelAction::Copy, 0, "Copy", "to paste here or in another ZYGOTE EQ", false, true });
        place (StereoMode::Left, "acts on the left channel");
        place (StereoMode::Mid, "acts on what left and right have in common");
    }
    else
    {
        auto& u = processor.getUndoManager();
        outer.push_back ({ WheelAction::Sketch, 0, "Sketch", "draw the curve by hand", false, true });
        outer.push_back ({ WheelAction::Redo, 0, "Redo", "", false, u.canRedo() });
        outer.push_back ({ WheelAction::Paste, 0, "Paste", "the copied bands", false, true });
        outer.push_back ({ WheelAction::Clear, 0, "Clear", "remove every band", false, model.numUsed() > 0 });
        outer.push_back ({ WheelAction::SelectAll, 0, "Select all", "", false, model.numUsed() > 0 });
        outer.push_back ({ WheelAction::Undo, 0, "Undo", "", false, u.canUndo() });
    }
    const float share = kTau / (float) outer.size();
    for (std::size_t i = 0; i < outer.size(); ++i)
    {
        const float mid = -0.25f * kTau + share * (float) i;
        s.wheelItems.push_back ({ outer[i].action, outer[i].value, 1, mid - 0.5f * share, mid + 0.5f * share, outer[i].label, outer[i].detail, outer[i].on, outer[i].enabled });
    }
}

void GraphInteraction::wheelMove (Pt)
{
    if (! s.wheel)
        return;
    const bool onBand = s.wheelBand >= 0;
    const auto b = onBand ? now.bands[(std::size_t) s.wheelBand] : BandSettings {};
    s.preview = false;
    if (s.wheelHot >= 0 && s.wheelHot < (int) s.wheelItems.size())
    {
        const auto& it = s.wheelItems[(std::size_t) s.wheelHot];
        s.wheelTitle = it.label;
        s.wheelDetail = it.detail;
        if (it.action == WheelAction::Shape)
        {
            auto next = onBand ? reshaped (b, static_cast<BandShape> (it.value)) : reshaped (bandFor ({ wheelPress.x, s.plane.y (0.0) }), static_cast<BandShape> (it.value));
            if (! onBand && shapeHasGain (next.shape))
                next.gainDb = std::clamp (s.plane.db (wheelPress.y) / heightShare (next.shape), -kMaxBandGainDb, kMaxBandGainDb);
            if (onBand && shapeHasSlope (next.shape))
                s.wheelDetail << "    " << juce::String::charToString (0xb7) << "    scroll: " << juce::String (next.slope) << " dB/oct";
            s.preview = true;
            s.previewBand = onBand ? s.wheelBand : 0;
            s.previewSettings = next;
        }
    }
    else if (onBand)
    {
        s.wheelTitle = bandShapeName (b.shape);
        s.wheelDetail = shapeHasSlope (b.shape) ? "scroll: slope " + juce::String (effectiveSlope (b.shape, b.slope)) + " dB/oct" : juce::String();
    }
    else
    {
        s.wheelTitle = "New band";
        s.wheelDetail = text::hertz (s.plane.hz (wheelPress.x));
    }
    changed();
}

void GraphInteraction::closeWheel()
{
    if (! s.wheel)
        return;
    if (closeAt > 0.0)
        finish (closeName);
    s.wheel = s.preview = false;
    s.wheelHot = -1;
    lingerUntil = clock() + 0.4;
    updateHint();
    placeHud();
    changed();
}

void GraphInteraction::wheelRun (int item)
{
    if (item < 0 || item >= (int) s.wheelItems.size())
        return;
    const auto it = s.wheelItems[(std::size_t) item];
    const int band = s.wheelBand;
    const auto preview = s.previewSettings;
    const auto which = targets (band);
    const auto b = band >= 0 ? now.bands[(std::size_t) band] : BandSettings {};
    closeWheel();
    switch (it.action)
    {
        case WheelAction::Shape:
            if (band >= 0)
                setShape (which, static_cast<BandShape> (it.value));
            else if (create (preview, "New band") >= 0)
                finish ("New band");
            break;
        case WheelAction::Placement:
            for (const int k : which)
                put (k, Field::Placement, it.value);
            finish ("Placement");
            break;
        case WheelAction::Dynamic:
        {
            const bool spectral = b.spectral != BandSpectral::Off && b.rangeDb != 0.0;
            for (const int k : which)
                if (const auto c = now.bands[(std::size_t) k]; shapeHasGain (c.shape))
                {
                    if (c.spectral != BandSpectral::Off)
                        put (k, Field::Spectral, 0.0);
                    if (! spectral)
                        put (k, Field::Range, b.rangeDb != 0.0 ? 0.0 : -6.0);
                }
            finish ("Dynamic band");
            break;
        }
        case WheelAction::Spectral:
            if (b.spectral != BandSpectral::Off && b.rangeDb != 0.0)
            {
                for (const int k : which)
                {
                    put (k, Field::Spectral, 0.0);
                    put (k, Field::Range, 0.0);
                }
                finish ("Static band");
            }
            else
                toggleSpectral (which, BandSpectral::Medium);
            break;
        case WheelAction::Invert:
            for (const int k : which)
            {
                const auto c = now.bands[(std::size_t) k];
                put (k, Field::Gain, -c.gainDb);
                if (c.rangeDb != 0.0)
                    put (k, Field::Range, -c.rangeDb);
            }
            finish ("Invert");
            break;
        case WheelAction::Split:
        {
            auto other = b;
            other.placement = StereoMode::Side;
            put (band, Field::Placement, static_cast<int> (StereoMode::Mid));
            const int k = model.add (other);
            finish ("Split into mid and side");
            if (k >= 0)
                select (k);
            break;
        }
        case WheelAction::Copy: copySelection (false); break;
        case WheelAction::Paste: paste(); break;
        case WheelAction::Solo:
        {
            Listening l;
            if (! (s.listening.mode == Listening::Mode::Band && s.listening.band == band))
            {
                l.mode = Listening::Mode::Band;
                l.band = band;
            }
            listen (l);
            break;
        }
        case WheelAction::Bypass:
            for (const int k : which)
                put (k, Field::On, b.on ? 0.0 : 1.0);
            finish (b.on ? "Switch band off" : "Switch band on");
            break;
        case WheelAction::Delete: removeSelection(); break;
        case WheelAction::SelectAll: selectAll(); break;
        case WheelAction::Sketch: setSketchMode (true); break;
        case WheelAction::Undo: undo(); break;
        case WheelAction::Redo: redo(); break;
        case WheelAction::Clear: clearAll(); break;
    }
    refreshBands();
    updateFocus (clock());
    placeHud();
    changed();
}

// ---- sketch and findings ------------------------------------------------------------------------

void GraphInteraction::finishSketch()
{
    auto path = std::exchange (s.sketch, {});
    changed();
    if (path.size() < 3)
        return;
    // One height per pixel column: where the hand went back, the last stroke counts.
    const int columns = (int) s.plane.width + 1;
    std::vector<float> y ((std::size_t) columns, -1.0f);
    int from = columns, to = -1;
    for (std::size_t i = 1; i < path.size(); ++i)
    {
        auto a = path[i - 1], b = path[i];
        if (a.x > b.x)
            std::swap (a, b);
        for (int c = (int) std::ceil (a.x - s.plane.left); c <= (int) std::floor (b.x - s.plane.left); ++c)
            if (c >= 0 && c < columns)
            {
                const float t = b.x - a.x > 0.01f ? ((float) c + s.plane.left - a.x) / (b.x - a.x) : 0.0f;
                y[(std::size_t) c] = a.y + t * (b.y - a.y);
                from = std::min (from, c);
                to = std::max (to, c);
            }
    }
    if (to - from < 12)
        return;
    const double f0 = s.plane.hz (s.plane.left + (float) from), f1 = s.plane.hz (s.plane.left + (float) to);
    // The drawing replaces the static stereo bands that stand inside it; the others stay and are taken into account.
    auto rest = now;
    std::vector<int> replaced;
    for (int k = 0; k < kNumBands; ++k)
    {
        const auto& b = now.bands[(std::size_t) k];
        if (b.active() && b.rangeDb == 0.0 && b.placement == StereoMode::Stereo && b.frequency >= f0 && b.frequency <= f1)
        {
            replaced.push_back (k);
            rest.bands[(std::size_t) k] = {};
        }
    }
    const auto kept = makeDesign (rest, designRate);
    const bool analog = isFirPhase (now.phase);
    std::vector<double> hz, db, weight;
    constexpr int kPoints = 220;
    const double top = std::min (24000.0, 0.499 * designRate);
    for (int i = 0; i < kPoints; ++i)
    {
        const double f = 15.0 * std::pow (top / 15.0, i / (double) (kPoints - 1));
        const float column = s.plane.x (f) - s.plane.left;
        hz.push_back (f);
        if (column >= (float) from && column <= (float) to)
        {
            const auto c = (std::size_t) std::clamp ((int) std::lround (column), from, to);
            db.push_back (s.plane.db (y[c]) - kept.magnitudeDb (f, StereoMode::Stereo, analog));
            weight.push_back (1.0);
        }
        else
        {
            // Outside the stroke the curve goes back to what it was, within half an octave.
            const double edge = column < (float) from ? std::log2 (f0 / f) : std::log2 (f / f1);
            db.push_back (0.0);
            weight.push_back (edge < 0.5 ? 0.0 : 0.5);
        }
    }
    CurveFitSettings set;
    set.maxBands = std::min (8, kNumBands - model.numUsed() + (int) replaced.size());
    set.toleranceDb = 0.5;
    if (set.maxBands < 1)
    {
        setNotice ("All " + juce::String (kNumBands) + " bands are in use");
        return;
    }
    const auto fit = fitCurve (hz, db, weight, set);
    for (const int k : replaced)
        model.remove (k);
    s.selected.fill (false);
    int made = 0;
    for (auto b : fit.bands)
    {
        b.gainDb /= shapeHasGain (b.shape) ? std::max (0.05, now.scale) : 1.0;
        if (const int k = model.add (b); k >= 0)
        {
            s.selected[(std::size_t) k] = true;
            primary = k;
            ++made;
        }
    }
    finish ("Sketch");
    setNotice (juce::String (made) + (made == 1 ? " band follows" : " bands follow") + " your drawing", 1.8);
}

void GraphInteraction::runMark (int mark)
{
    const auto m = s.marks[(std::size_t) mark];
    useUp();
    if (const int k = create (bandsFor (now, { m.suggestion }).front(), "Correction"); k >= 0)
    {
        finish ("Correction: " + m.title);
        setNotice (m.title + ": corrected", 1.6);
        std::erase_if (findings, [&m] (const GraphMark& f) { return f.hz == m.hz && f.kind == m.kind; });
        s.marks = findings;
        s.markHot = -1;
        nextFindings = clock() + 1.0;
        staleLook = processor.getAdvice().running() == AdviceService::Job::Look; // it began before this correction
    }
}

// ---- keyboard, clock ----------------------------------------------------------------------------

bool GraphInteraction::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    const bool command = mods.isCommandDown() || mods.isCtrlDown();
    if (code == juce::KeyPress::escapeKey)
    {
        if (s.help)
            setHelp (false);
        else if (s.wheel)
            closeWheel();
        else if (s.offer.on)
            closeOffer();
        else if (s.sketchMode)
            setSketchMode (false);
        else if (s.listening.mode != Listening::Mode::Off)
            listen ({});
        else if (! selection().empty())
            deselect();
        else
            return false;
        return true;
    }
    if (code == juce::KeyPress::returnKey && s.offer.on && ! s.offer.duel && s.offer.progress < 0.0f)
    {
        keepOffer();
        return true;
    }
    if ((code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) && s.offer.on && s.offer.hotItem >= 0)
    {
        if (s.offer.items[(std::size_t) s.offer.hotItem].kept)
            toggleOffer (s.offer.hotItem); // without this one
        return true;
    }
    if (command)
    {
        switch (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code))
        {
            case 'a': selectAll(); return true;
            case 'c': copySelection (false); return true;
            case 'x': copySelection (true); return true;
            case 'v': paste(); return true;
            case 'd': duplicateSelection(); return true;
            case 'z': mods.isShiftDown() ? redo() : undo(); return true;
            case 'y': redo(); return true;
            default: return false;
        }
    }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        if (selection().empty())
            return false;
        removeSelection();
        return true;
    }
    if (code == juce::KeyPress::tabKey)
    {
        // The next band by frequency.
        std::vector<int> order;
        for (int k = 0; k < kNumBands; ++k)
            if (now.bands[(std::size_t) k].used)
                order.push_back (k);
        if (order.empty())
            return false;
        std::sort (order.begin(), order.end(), [this] (int a, int b) { return now.bands[(std::size_t) a].frequency < now.bands[(std::size_t) b].frequency; });
        const auto it = std::find (order.begin(), order.end(), primary);
        const int n = (int) order.size(), at = it != order.end() ? (int) (it - order.begin()) : (mods.isShiftDown() ? 0 : -1);
        select (order[(std::size_t) (((at + (mods.isShiftDown() ? -1 : 1)) % n + n) % n)]);
        placeHud();
        return true;
    }
    const bool left = code == juce::KeyPress::leftKey, right = code == juce::KeyPress::rightKey, up = code == juce::KeyPress::upKey, down = code == juce::KeyPress::downKey;
    if (left || right || up || down)
    {
        const auto which = selection();
        if (which.empty())
            return false;
        double highest = 0.0;
        for (const int k : which)
        {
            const auto b = now.bands[(std::size_t) k];
            const double sign = right || up ? 1.0 : -1.0;
            if (left || right)
                put (k, Field::Frequency, std::clamp (b.frequency * std::exp2 (sign * (mods.isShiftDown() ? 1.0 / 240.0 : 1.0 / 24.0)), kMinBandHz, kMaxBandHz));
            else if (shapeHasGain (b.shape))
                put (k, Field::Gain, std::clamp (b.gainDb + sign * (mods.isShiftDown() ? 0.1 : 0.5), -kMaxBandGainDb, kMaxBandGainDb));
            else
                put (k, Field::Q, std::clamp (b.q * std::exp2 (sign * 0.1), kMinBandQ, maxQFor (b.shape)));
            highest = std::max (highest, std::abs (now.bands[(std::size_t) k].gainDb * heightShare (b.shape) * now.scale));
        }
        growRange (highest);
        closeName = left || right ? "Frequency" : "Gain";
        closeAt = clock() + kGestureSeconds;
        placeHud();
        changed();
        return true;
    }
    if (mods.isAnyModifierKeyDown() && ! mods.isShiftDown())
        return false;
    switch (juce::CharacterFunctions::toLowerCase (key.getTextCharacter()))
    {
        case 'd':
            if (! s.offer.on)
                setSketchMode (! s.sketchMode);
            return true;
        case 'h':
        case '?': setHelp (! s.help); return true;
        default: return false;
    }
}

void GraphInteraction::tick()
{
    const double t = clock();
    if (closeAt > 0.0 && t > closeAt && drag == Drag::None)
        finish (closeName);
    const auto old = now;
    refreshBands();
    if (! (old.bands == now.bands) || old.scale != now.scale)
    {
        for (int k = 0; k < kNumBands; ++k)
            if (! now.bands[(std::size_t) k].used)
            {
                s.selected[(std::size_t) k] = false;
                if (primary == k)
                    primary = -1;
                if (s.listening.band == k)
                    listen ({});
            }
        if (drag == Drag::None)
        {
            // A preset, an undo or automation may need a taller graph.
            double need = 0.0;
            for (const auto& b : now.bands)
                if (b.active())
                {
                    auto c = b;
                    c.gainDb *= now.scale;
                    need = std::max (need, std::abs (pointLevelDb (c)));
                }
            growRange (need);
        }
        updateHint();
        changed();
    }
    const auto l = processor.getListening();
    if (! (l == s.listening) && drag != Drag::Listen)
    {
        s.listening = l;
        changed();
    }
    followAdvice();
    updateFindings (t);
    if (s.mouseInside && drag == Drag::None && ! s.mouseDown && ! s.help && ! s.wheel && closeAt <= 0.0)
        if (const auto h = hitTest (s.mouse); ! (h == hover))
            applyHover (h, s.mouse); // things come and go under a mouse that does not move
    updateFocus (t);
    placeHud();
}

} // namespace zygote::eq::ui
