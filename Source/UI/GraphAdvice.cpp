// The advice on the graph: bands that are proposed, heard, kept or dropped; two sounds to choose from (docs/ADVICE.md section 7).

#include "UI/GraphInteraction.h"

#include "Parameters/ValueText.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
using namespace dsp;
using Action = GraphOffer::Action;
using render::Font;

namespace
{
    juce::String seconds (double s) { return juce::String (juce::roundToInt (s)) + (juce::roundToInt (s) == 1 ? " second" : " seconds"); }
    juce::String count (int n, const char* what) { return juce::String (n) + " " + what + (n == 1 ? "" : "s"); }
    juce::String signedDb (double db) { return (db < 0.0 ? juce::String::charToString (0x2212) : juce::String ("+")) + text::decibels (std::abs (db)).trimCharactersAtStart ("+"); }

    /** What one piece of advice is about, in the words a musician would use. */
    GraphOffer::Item describe (const AdviceItem& a, const juce::String& signature)
    {
        GraphOffer::Item o;
        o.band = a.band;
        const double f = a.band.frequency;
        const auto place = text::hertz (f);
        const auto dot = "  " + juce::String::charToString (0xb7) + "  ";
        const auto takes = [&] { return a.solved > 0.15 ? dot + "takes " + juce::String (juce::roundToInt (20.0 * std::min (a.solved, 0.95)) * 5) + " % of it away" : juce::String(); };
        switch (a.kind)
        {
            case AdviceItem::Kind::LowCut:
                o.title = "Rumble below " + text::hertz (a.highHz);
                o.detail = "nothing of the sound is down there" + (a.roomDb > 0.25 ? dot + text::decibels (a.roomDb).trimCharactersAtStart ("+") + " more room" : juce::String());
                break;
            case AdviceItem::Kind::Tone:
                o.title = (f < 420.0 ? "Hum at " : "Whistle at ") + place;
                o.detail = "it never stops: " + juce::String (juce::roundToInt (a.sizeDb)) + " dB above the noise around it";
                break;
            case AdviceItem::Kind::Resonance:
                o.title = "Ring at " + place;
                o.detail = "always there: " + signedDb (a.band.gainDb) + takes();
                break;
            case AdviceItem::Kind::Surge:
                o.title = (f > 4500.0 ? "Hard S at " : (f > 1500.0 ? "Sharp moments at " : "Boomy notes at ")) + place;
                o.detail = juce::String (std::max (1, juce::roundToInt (100.0 * a.share))) + " % of the time" + dot
                           + (a.band.rangeDb != 0.0 ? "held back up to " + text::decibels (std::abs (a.band.rangeDb)).trimCharactersAtStart ("+") + ", only then" : signedDb (a.band.gainDb)) + takes();
                break;
            case AdviceItem::Kind::Colour:
                if (signature.isNotEmpty())
                {
                    o.title = signedDb (a.band.gainDb) + " at " + place;
                    o.detail = "towards " + signature;
                    break;
                }
                o.title = juce::String (f < 270.0 ? "Thick around " : (f < 520.0 ? "Muddy around " : (f < 1000.0 ? "Boxy around " : (f < 2000.0 ? "Nasal around " : (f < 5500.0 ? "Harsh around " : "Shrill around "))))) + place;
                o.detail = "more than is usual there: " + signedDb (a.band.gainDb);
                break;
        }
        if (a.band.placement == StereoMode::Side || a.band.placement == StereoMode::Mid)
            o.detail << dot << (a.band.placement == StereoMode::Side ? "only the sides" : "only the middle");
        return o;
    }
} // namespace

// ---- asking -------------------------------------------------------------------------------------

void GraphInteraction::askAdvice()
{
    closeOffer();
    if (! processor.getAdvice().advise())
    {
        setNotice ("Play at least five seconds of sound first", 2.6);
        return;
    }
    showOffer ("Trying settings on your last " + seconds (processor.getAdvice().secondsHeard()), {}, {}, 0.0);
    s.offer.progress = 0.0f;
    placeOffer();
}

void GraphInteraction::askSignature (const juce::String& name)
{
    closeOffer();
    if (! processor.getAdvice().match (name))
    {
        setNotice ("Play at least five seconds of sound first", 2.6);
        return;
    }
    showOffer ("Comparing with " + name, {}, {}, 0.0);
    s.offer.progress = 0.0f;
    placeOffer();
}

void GraphInteraction::askDuel()
{
    closeOffer();
    if (kNumBands - model.numUsed() < Duel::kDirections)
    {
        setNotice ("A duel needs five free bands");
        return;
    }
    if (! processor.getAdvice().listen())
    {
        setNotice ("Play at least five seconds of sound first", 2.6);
        return;
    }
    showOffer ("Listening", {}, {}, 0.0);
    s.offer.progress = 0.0f;
    placeOffer();
}

void GraphInteraction::learnSignature (const juce::String& name, const juce::StringArray& files)
{
    closeOffer();
    if (! processor.getAdvice().learn (name, files))
        return;
    showOffer ("Listening to " + count (files.size(), "track"), {}, {}, 0.0);
    s.offer.progress = 0.0f;
    placeOffer();
}

void GraphInteraction::showSignature (const juce::String& name)
{
    s.soundName = name;
    s.soundHz.clear();
    s.soundLow.clear();
    s.soundHigh.clear();
    const auto sound = name.isNotEmpty() ? AdviceService::load (name) : Signature();
    if (sound.empty())
        s.soundName = {};
    else
    {
        const auto mean = sound.mean(), spread = sound.spread();
        for (int b = LevelMap::bandOf (25.0); b < LevelMap::kBands; ++b)
            if (const auto k = (std::size_t) b; mean[k] > -100.0)
            {
                s.soundHz.push_back ((float) LevelMap::centreHz (b));
                s.soundLow.push_back ((float) (mean[k] - spread[k]));
                s.soundHigh.push_back ((float) (mean[k] + spread[k]));
            }
    }
    changed();
}

// ---- answers ------------------------------------------------------------------------------------

void GraphInteraction::followAdvice()
{
    auto& service = processor.getAdvice();
    if (service.running() != AdviceService::Job::None)
    {
        if (const float p = service.progress(); s.offer.on && s.offer.progress >= 0.0f && std::abs (p - s.offer.progress) > 0.004f)
        {
            s.offer.progress = p;
            changed();
        }
        return;
    }
    if (const auto r = service.take())
    {
        if (r->job == AdviceService::Job::Look)
        {
            showFindings (r->advice);
            return;
        }
        closeOffer();
        switch (r->job)
        {
            case AdviceService::Job::Advise: showAdvice (r->advice, {}); break;
            case AdviceService::Job::Match: showAdvice (r->advice, r->name); break;
            case AdviceService::Job::Learn:
                if (r->tracks > 0)
                {
                    setNotice (r->name + " knows " + count ((int) AdviceService::load (r->name).tracks.size(), "track") + (r->failed > 0 ? "; " + count (r->failed, "file") + " could not be read" : juce::String()), 3.5);
                    showSignature (r->name);
                }
                else
                    setNotice ("These files could not be read", 3.0);
                break;
            case AdviceService::Job::Listen:
                if (! r->advice.enough)
                {
                    setNotice ("Play at least five seconds of sound first", 2.6);
                    break;
                }
                heardLevels = r->advice.levels;
                duel = std::make_unique<Duel> (AdviceService::loadTaste().value_or (Duel::Taste()), heardLevels, (std::uint32_t) juce::Random::getSystemRandom().nextInt());
                nextQuestion();
                break;
            case AdviceService::Job::Look:
            case AdviceService::Job::None: break;
        }
        return;
    }
    // The bands under the proposal were edited, undone or automated: it goes on top of what is there now.
    if (s.offer.on && s.offer.progress < 0.0f && ! (offeredOn.bands == now.bands && offeredOn.scale == now.scale))
    {
        if (s.offer.duel)
            hearDuel (hearsA);
        else
            hearOffer (s.offer.after);
    }
}

// ---- Assist: the same ear, all the time, without trying remedies --------------------------------

void GraphInteraction::updateFindings (double t)
{
    constexpr double kEvery = 2.5; // seconds between two looks; one takes a few tenths of a second of one processor
    if (! s.options.assist || t < nextFindings || s.offer.on)
        return;
    nextFindings = t + kEvery;
    processor.getAdvice().look();
}

void GraphInteraction::showFindings (const Advice& advice)
{
    if (! s.options.assist)
        return;
    std::vector<float> hz, db;
    if (spectrum)
        spectrum (hz, db);
    findings.clear();
    for (const auto& a : advice.items)
    {
        const auto words = describe (a, {});
        GraphMark m;
        m.kind = a.kind == AdviceItem::Kind::Resonance || a.kind == AdviceItem::Kind::Tone ? GraphMark::Kind::Resonance : GraphMark::Kind::Problem;
        m.hz = a.kind == AdviceItem::Kind::LowCut ? std::sqrt (a.lowHz * a.highHz) : a.band.frequency;
        if (m.kind == GraphMark::Kind::Problem)
        {
            m.lowHz = a.lowHz;
            m.highHz = a.highHz;
        }
        m.levelDb = -60.0;
        for (std::size_t i = 0; i < hz.size() && i < db.size(); ++i)
            if (hz[i] >= m.hz)
            {
                m.levelDb = db[i];
                break;
            }
        m.strength = a.kind == AdviceItem::Kind::Surge ? std::clamp (0.4 + 4.0 * a.share, 0.4, 1.0) : 0.8;
        m.title = words.title;
        m.detail = "click: " + words.detail;
        m.suggestion = a.band;
        findings.push_back (m);
    }
    s.marks = findings;
    if (peakOn)
        s.marks.push_back (peak);
    if (s.markHot >= (int) s.marks.size())
        s.markHot = -1;
    changed();
}

void GraphInteraction::showAdvice (const Advice& a, const juce::String& signature)
{
    if (! a.enough)
    {
        setNotice ("Play at least five seconds of sound first", 2.6);
        return;
    }
    heardLevels = a.levels;
    std::vector<GraphOffer::Item> items;
    for (const auto& i : a.items)
        items.push_back (describe (i, signature));
    // The phase question. It only matters where a delay is being paid for.
    offersZero = takesZero = false;
    juce::String phase;
    auto with = now;
    {
        std::size_t next = 0;
        for (auto& b : with.bands)
            if (! b.used && next < items.size())
                b = items[next++].band;
    }
    const auto turned = advisePhase (with, processor.getCurrentSampleRate());
    const auto dot = "    " + juce::String::charToString (0xb7) + "    ";
    if (signature.isEmpty() && isFirPhase (now.phase) && ! turned.heard)
    {
        offersZero = true;
        phase = "Zero Latency would sound the same, " + text::milliseconds (1000.0 * processor.latencyForCurrentParameters() / std::max (1.0, processor.getCurrentSampleRate())) + " sooner";
    }
    else if (signature.isEmpty() && now.phase == PhaseMode::Minimum && turned.heard)
        phase = "this curve holds " + text::hertz (turned.hz) + " back by " + text::milliseconds (std::abs (turned.delayMs)) + ": Linear Phase would not";
    if (items.empty() && ! offersZero)
    {
        setNotice (signature.isNotEmpty() ? "It is there already: nothing to change towards " + signature
                                          : "Nothing to correct: " + count (a.tried, "setting") + " tried on " + seconds (a.seconds) + " of sound",
                   4.0);
        return;
    }
    juce::String title, detail;
    if (signature.isNotEmpty())
    {
        title = "Towards " + signature;
        detail = "on your last " + seconds (a.seconds);
    }
    else
    {
        title = items.empty() ? juce::String ("The curve is fine") : count ((int) items.size(), "thing") + " would help";
        detail = (a.tried > 6 ? count (a.tried, "setting") + " tried" : juce::String ("heard")) + " on your last " + seconds (a.seconds) + (phase.isNotEmpty() ? dot + phase : juce::String());
    }
    showOffer (title, detail, std::move (items), a.trimDb);
}

void GraphInteraction::showOffer (juce::String title, juce::String detail, std::vector<GraphOffer::Item> items, double trimDb)
{
    finish ({});
    closeWheel();
    if (s.sketchMode)
        setSketchMode (false);
    s.offer = {};
    s.offer.on = true;
    s.offer.title = std::move (title);
    s.offer.detail = std::move (detail);
    s.offer.items = std::move (items);
    offerTrim = trimDb;
    deselect();
    if (! s.offer.items.empty())
    {
        double highest = 0.0;
        for (const auto& i : s.offer.items)
            highest = std::max (highest, std::abs (pointLevelDb (i.band)) * now.scale);
        growRange (highest);
        hearOffer (true);
    }
    placeOffer();
    placeHud();
    updateHint();
    changed();
}

double GraphInteraction::trimOf (const std::vector<BandSettings>& bands) const
{
    // Bands that stay still change the loudness by an amount that can be calculated from the average levels.
    std::vector<BandDesign> designs;
    for (const auto& b : bands)
        if (b.rangeDb == 0.0)
        {
            BandDesign d;
            designBand (b, b.gainDb * now.scale, b.q, 48000.0, d);
            designs.push_back (d);
        }
    double was = 0.0, is = 0.0;
    for (int b = 0; b < LevelMap::kBands; ++b)
        if (const double level = heardLevels[(std::size_t) b]; level > -115.0)
        {
            const double hz = LevelMap::centreHz (b), p = dbToPower (level) * loudnessWeight (hz);
            double h = 1.0;
            for (const auto& d : designs)
                h *= d.count > 0 ? d.analogPower (hz) : 1.0;
            was += p;
            is += p * h;
        }
    return was > 0.0 && is > 0.0 ? 10.0 * std::log10 (was / is) : 0.0;
}

void GraphInteraction::hearOffer (bool after)
{
    s.offer.after = after;
    offeredOn = now;
    auto bands = now.bands;
    std::vector<BandSettings> kept;
    for (const auto& i : s.offer.items)
        if (i.kept)
            kept.push_back (i.band);
    if (after && ! kept.empty())
    {
        // In the free places from the first one on: where they go when they are kept, so nothing jumps then.
        std::size_t next = 0;
        for (auto& b : bands)
            if (! b.used && next < kept.size())
                b = kept[next++];
        processor.setPreview (bands, kept.size() == s.offer.items.size() ? offerTrim : trimOf (kept));
    }
    else
        processor.clearPreview();
    for (auto& b : s.offer.buttons)
        b.on = b.action == Action::Before ? ! after : (b.action == Action::After ? after : (b.action == Action::Zero && takesZero));
    changed();
}

void GraphInteraction::toggleOffer (int item)
{
    if (item < 0 || item >= (int) s.offer.items.size())
        return;
    s.offer.items[(std::size_t) item].kept = ! s.offer.items[(std::size_t) item].kept;
    hearOffer (true);
    updateHint();
}

void GraphInteraction::placeOffer()
{
    auto& o = s.offer;
    if (! o.on)
        return;
    o.buttons.clear();
    const float centre = s.plane.left + 0.5f * s.plane.width;
    auto width = [this] (const juce::String& t) { return std::ceil (measure (Font::Small, t)) + 26.0f; };
    if (o.duel)
    {
        // Two large fields: the mouse on one of them plays it.
        const float w = std::min (230.0f, 0.30f * s.plane.width), h = std::min (150.0f, 0.34f * s.plane.height), gap = 18.0f, top = s.plane.middle() - 0.5f * h;
        o.buttons.push_back ({ Action::A, "A", { centre - gap * 0.5f - w, top, w, h }, hearsA });
        o.buttons.push_back ({ Action::B, "B", { centre + gap * 0.5f, top, w, h }, ! hearsA });
        const juce::String same = "I hear no difference", stop = "Stop here";
        const float ws = width (same), wq = width (stop), total = ws + wq + 8.0f, y = top + h + 16.0f;
        o.buttons.push_back ({ Action::Same, same, { centre - 0.5f * total, y, ws, 27.0f }, false });
        o.buttons.push_back ({ Action::Drop, stop, { centre - 0.5f * total + ws + 8.0f, y, wq, 27.0f }, false });
        o.box = juce::Rectangle<float> (centre - w - 34.0f, top - 72.0f, 2.0f * w + 68.0f, h + 72.0f + 60.0f);
        changed();
        return;
    }
    std::vector<std::pair<Action, juce::String>> row;
    if (o.progress >= 0.0f)
        row = { { Action::Drop, "Stop" } };
    else
    {
        if (! o.items.empty())
            row = { { Action::Before, "Before" }, { Action::After, "After" } };
        if (offersZero)
            row.push_back ({ Action::Zero, "Zero Latency" });
        row.push_back ({ Action::Keep, "Keep" });
        row.push_back ({ Action::Drop, "No, thanks" });
    }
    float buttons = 0.0f;
    for (const auto& [action, label] : row)
        buttons += width (label) + 6.0f + (action == Action::Keep ? 10.0f : 0.0f);
    const float words = std::max (measure (Font::Strong, o.title), o.detail.isNotEmpty() ? measure (Font::Small, o.detail) : 0.0f);
    const bool beside = words + buttons + 60.0f < s.plane.width - 40.0f;
    const float w = beside ? words + buttons + 52.0f : std::max (words, buttons) + 36.0f, h = beside ? 50.0f : 86.0f;
    o.box = { centre - 0.5f * w, s.plane.top + 34.0f, w, h };
    float x = beside ? o.box.getRight() - buttons - 8.0f : centre - 0.5f * buttons;
    const float y = beside ? o.box.getCentreY() - 13.5f : o.box.getBottom() - 37.0f;
    for (const auto& [action, label] : row)
    {
        x += action == Action::Keep ? 10.0f : 0.0f; // what is heard, and what is done with it
        const float bw = width (label);
        const bool on = action == Action::Before ? ! o.after : (action == Action::After ? o.after : (action == Action::Zero && takesZero));
        o.buttons.push_back ({ action, label, { x, y, bw, 27.0f }, on });
        x += bw + 6.0f;
    }
    changed();
}

void GraphInteraction::runOffer (Action action)
{
    switch (action)
    {
        case Action::Before: hearOffer (false); break;
        case Action::After: hearOffer (true); break;
        case Action::Keep: keepOffer(); break;
        case Action::Zero:
            takesZero = ! takesZero;
            hearOffer (s.offer.after);
            break;
        case Action::Drop:
            if (duel != nullptr && duel->asked() >= 3)
                endDuel(); // what is known so far
            else
                closeOffer();
            break;
        case Action::A:
        case Action::B:
        case Action::Same:
            if (duel == nullptr)
                break;
            duel->answer (action == Action::A ? Duel::Answer::A : (action == Action::B ? Duel::Answer::B : Duel::Answer::Same));
            nextQuestion();
            break;
    }
}

void GraphInteraction::keepOffer()
{
    if (! s.offer.on || s.offer.duel || s.offer.progress >= 0.0f)
        return;
    const auto offer = s.offer;
    const bool zero = offersZero && takesZero;
    closeOffer();
    s.selected.fill (false);
    int made = 0;
    for (const auto& i : offer.items)
        if (i.kept)
            if (const int k = model.add (i.band); k >= 0)
            {
                s.selected[(std::size_t) k] = true;
                primary = k;
                ++made;
            }
    if (zero)
        model.changeGlobal (params::id::phase, params::phaseChoices().indexOf (phaseModeName (PhaseMode::Minimum)));
    if (made > 0 || zero)
        finish (offer.title.startsWith ("Towards") || offer.title.startsWith ("Your") ? offer.title : juce::String ("Advice"));
    refreshBands();
    updateFocus (clock());
    placeHud();
    changed();
}

void GraphInteraction::closeOffer()
{
    if (! s.offer.on)
        return;
    if (s.offer.progress >= 0.0f)
        processor.getAdvice().cancel();
    duel.reset();
    processor.clearPreview();
    s.offer = {};
    offersZero = takesZero = false;
    updateHint();
    placeHud();
    changed();
}

// ---- two sounds ---------------------------------------------------------------------------------

void GraphInteraction::nextQuestion()
{
    if (duel == nullptr)
        return;
    if (duel->finished())
    {
        endDuel();
        return;
    }
    if (! s.offer.duel)
    {
        showOffer ("Which one sounds better?", {}, {}, 0.0);
        s.offer.duel = s.offer.blind = true;
    }
    s.offer.detail = "question " + juce::String (duel->asked() + 1) + " of at most " + juce::String (Duel::kMostQuestions) + "    " + juce::String::charToString (0xb7)
                     + "    equally loud, the curve is hidden";
    hearDuel (true);
    placeOffer();
    placeHud();
    updateHint();
}

void GraphInteraction::hearDuel (bool a)
{
    if (duel == nullptr)
        return;
    hearsA = a;
    offeredOn = now;
    const auto& q = duel->question();
    const auto& point = a ? q.a : q.b;
    auto bands = now.bands;
    const auto extra = Duel::bands (point);
    std::size_t next = 0;
    for (auto& b : bands)
        if (! b.used && next < extra.size())
            b = extra[next++];
    processor.setPreview (bands, -Duel::loudnessChange (point, heardLevels));
    for (auto& b : s.offer.buttons)
        b.on = (b.action == Action::A && a) || (b.action == Action::B && ! a);
    changed();
}

void GraphInteraction::endDuel()
{
    if (duel == nullptr)
        return;
    const auto taste = duel->taste();
    const int asked = duel->asked();
    duel.reset();
    AdviceService::saveTaste (taste);
    closeOffer();
    std::vector<GraphOffer::Item> items;
    std::vector<BandSettings> bands;
    static const char* const names[] { "tilt", "bass", "body", "presence", "air" };
    for (int i = 0; i < Duel::kDirections; ++i)
    {
        Duel::Point one {};
        one[(std::size_t) i] = taste.t[(std::size_t) i];
        for (auto b : Duel::bands (one, 0.6))
        {
            b.gainDb = std::round (10.0 * b.gainDb) / 10.0;
            const double doubt = std::sqrt (taste.p[(std::size_t) i][(std::size_t) i]);
            items.push_back ({ b, true, juce::String (names[i]) + " " + signedDb (b.gainDb), "give or take " + text::decibels (doubt).trimCharactersAtStart ("+") });
            bands.push_back (b);
        }
    }
    if (items.empty())
    {
        setNotice ("You like it as it is", 3.0);
        return;
    }
    const double trim = trimOf (bands);
    showOffer ("Your taste, on this sound", "from " + count (asked, "choice"), std::move (items), trim);
}

} // namespace zygote::eq::ui
