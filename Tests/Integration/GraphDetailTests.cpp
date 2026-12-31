// The small things of the interface: what a review of 0.8.0 found by hand, one case for each, so that none of it comes back.

#include "Support/PluginTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandDetection;
using dsp::BandShape;
using dsp::StereoMode;
using ui::GraphOffer;
using ui::HudKind;
using ui::Part;
using ui::WheelAction;

namespace
{
struct Bench
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    std::unique_ptr<Hand> hand;
    juce::AudioBuffer<float> buffer { 2, 512 };

    explicit Bench (bool open = false)
    {
        prepare (proc);
        proc.setEditorOpen (open);
        hand = std::make_unique<Hand> (proc);
    }
    int add (dsp::BandSettings b)
    {
        const int k = proc.getBandModel().add (b);
        proc.getBandModel().closeUndoStep ("test");
        hand->wait (0.02);
        return k;
    }
    void listen (const std::vector<float>& x)
    {
        juce::MidiBuffer midi;
        for (std::size_t at = 0; at + 512 <= x.size(); at += 512)
        {
            for (int c = 0; c < 2; ++c)
                buffer.copyFrom (c, 0, x.data() + at, 512);
            proc.processBlock (buffer, midi);
            if (at / 512 % 8 == 0)
                proc.getAdvice().drain();
        }
        proc.getAdvice().drain();
    }
    void tone (double hz, double amplitude, int blocks) { listen (sine (512 * blocks, hz, 48000.0, amplitude)); }
    void finishJob()
    {
        proc.getAdvice().wait();
        hand->wait (0.02);
    }
    /** A proposal for a voice over a rumble. */
    void propose()
    {
        hand->graph.askAdvice();
        finishJob();
        REQUIRE (hand->state().offer.on);
        REQUIRE_FALSE (hand->state().offer.items.empty());
    }
    [[nodiscard]] render::Pt button (GraphOffer::Action a) const
    {
        for (const auto& b : hand->state().offer.buttons)
            if (b.action == a)
                return { b.box.getCentreX(), b.box.getCentreY() };
        FAIL ("the card has no such button");
        return {};
    }
    [[nodiscard]] int steps() { return proc.getUndoManager().getUndoDescriptions().size(); }
    [[nodiscard]] Part under (render::Pt p)
    {
        hand->move ({ 3.0f, 300.0f });
        hand->move (p);
        return hand->state().hoverPart;
    }
};

const std::vector<float>& rumblingVoice()
{
    static const auto voice = [] {
        auto x = talking (12.0, 3);
        std::mt19937 rng (5);
        std::normal_distribution<double> g;
        double y1 = 0.0, y2 = 0.0;
        for (auto& v : x)
        {
            y1 += 0.004 * (g (rng) - y1);
            y2 += 0.004 * (y1 - y2);
            v += (float) (0.6 * y2);
        }
        return x;
    }();
    return voice;
}

dsp::BandSettings moving (double hz, double range, double threshold = -40.0, double q = 1.0)
{
    auto b = band (BandShape::Bell, hz, 0.0, q);
    b.rangeDb = range;
    b.detection = BandDetection::Fixed;
    b.thresholdDb = threshold;
    return b;
}
} // namespace

// ---- one gesture, one step ----------------------------------------------------------------------

TEST_CASE ("Undo: a preset, another curve and the bypass are steps of their own", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0));
    // A preset, then a drag: one step back takes the drag only.
    REQUIRE (t.proc.getPresetManager().load (0));
    h.wait (0.02);
    const int bands = h.count();
    const auto before = h.band (0);
    const auto p = h.graph.nodeAt (0);
    h.pull (p, { p.x + 40.0f, p.y + 10.0f });
    h.graph.undo();
    CHECK (h.count() == bands);
    CHECK (h.band (0).frequency == Approx (before.frequency));
    h.graph.undo();
    CHECK (h.count() == 1);
    CHECK (h.band (k).gainDb == Approx (3.0));

    // Another curve: undone, it goes back to its own place with its own values.
    t.proc.selectSlot (1);
    h.wait (0.02);
    const auto q = h.graph.nodeAt (k);
    h.pull (q, { q.x, q.y - 60.0f });
    const double inB = h.band (k).gainDb;
    REQUIRE (inB > 4.0);
    t.proc.selectSlot (0);
    h.wait (0.02);
    CHECK (h.band (k).gainDb == Approx (3.0));
    h.graph.undo();
    CHECK (t.proc.getActiveSlot() == 1);
    CHECK (h.band (k).gainDb == Approx (inB));
    h.graph.redo();
    CHECK (t.proc.getActiveSlot() == 0);
    CHECK (h.band (k).gainDb == Approx (3.0));
    t.proc.selectSlot (1);
    CHECK (t.proc.getBandModel().get (k).gainDb == Approx (inB));
}

TEST_CASE ("Undo: Delete while a point is held is one step more, not two; the wheel over two values makes two", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0));
    h.click (h.graph.nodeAt (k));
    const int before = t.steps();
    const auto gain = h.hud (HudKind::Gain);
    h.move (gain);
    h.now += 0.03;
    h.graph.mouseWheel (gain, 1.0f, {});
    const auto q = h.hud (HudKind::Q);
    h.move (q);
    h.now += 0.10;
    h.graph.mouseWheel (q, 1.0f, {});
    h.wait (1.0);
    CHECK (t.steps() == before + 2);
}

TEST_CASE ("A double-click whose first click did its work makes nothing more", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    for (const auto a : { GraphOffer::Action::Drop, GraphOffer::Action::Keep })
    {
        h.graph.clearAll();
        h.wait (2.0);
        t.propose();
        const int offered = (int) h.state().offer.items.size();
        h.doubleClick (t.button (a));
        CHECK (h.count() == (a == GraphOffer::Action::Keep ? offered : 0));
    }
    h.graph.clearAll();
    h.wait (2.0);
    h.graph.setHelp (true);
    h.doubleClick (h.at (500.0, 6.0));
    CHECK (h.count() == 0);
    h.wait (2.0);
    h.click (h.at (500.0, 6.0), {}, 'r');
    h.doubleClick (h.wheelItem (WheelAction::Shape, (int) BandShape::Bell));
    CHECK (h.count() == 1);
}

TEST_CASE ("Undo: comparing curves and hearing presets push nothing of one's own out of the history", "[graph][detail][abc]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 0.5));
    for (int i = 0; i < 20; ++i)
    {
        t.proc.getBandModel().change (k, params::Field::Gain, 0.5 + 0.1 * (i + 1));
        t.proc.getBandModel().closeUndoStep ("mine");
    }
    for (int i = 0; i < 60; ++i)
        t.proc.selectSlot (1 - t.proc.getActiveSlot());
    REQUIRE (t.proc.getActiveSlot() == 0);
    CHECK (t.proc.getUndoManager().getUndoDescriptions().size() >= 81);
    for (int i = 0; i < 80; ++i)
        h.graph.undo();
    CHECK (h.band (k).gainDb == Approx (0.5).margin (1.0e-3));
}

TEST_CASE ("Undo: slots come back as they were, blends and copies too", "[graph][detail][abc]")
{
    const auto gain = [] (Bench& t) { return t.proc.getBandModel().get (0).gainDb; };
    {
        // A holds 2 dB, B 12 dB; a blend of the two, then A is chosen, and that is taken back.
        Bench t;
        auto& h = *t.hand;
        t.add (band (BandShape::Bell, 1000.0, 2.0));
        t.proc.selectSlot (1);
        t.proc.getBandModel().change (0, params::Field::Gain, 12.0);
        t.proc.beginMorph();
        t.proc.morphTo (0.5);
        t.proc.endMorph();
        REQUIRE (gain (t) == Approx (7.0).margin (0.05));
        t.proc.selectSlot (0);
        h.graph.undo();
        CHECK (gain (t) == Approx (7.0).margin (0.05));
        CHECK (t.proc.isLiveBlend());
        t.proc.selectSlot (1);
        CHECK (gain (t) == Approx (12.0).margin (0.01));
        t.proc.selectSlot (0);
        CHECK (gain (t) == Approx (2.0).margin (0.01));
    }
    {
        // The strip all the way to B, taken back: B keeps its curve.
        Bench t;
        auto& h = *t.hand;
        t.add (band (BandShape::Bell, 1000.0, 2.0));
        t.proc.selectSlot (1);
        t.proc.getBandModel().change (0, params::Field::Gain, 12.0);
        t.proc.selectSlot (0);
        t.proc.beginMorph();
        t.proc.morphTo (1.0);
        t.proc.endMorph();
        REQUIRE (t.proc.getActiveSlot() == 1);
        h.graph.undo();
        CHECK (t.proc.getActiveSlot() == 0);
        CHECK (gain (t) == Approx (2.0).margin (0.01));
        t.proc.selectSlot (1);
        CHECK (gain (t) == Approx (12.0).margin (0.01));
    }
    {
        // A copied over the curve that plays, then a point is moved: two steps.
        Bench t;
        auto& h = *t.hand;
        t.add (band (BandShape::Bell, 1000.0, 2.0));
        t.proc.selectSlot (1);
        t.proc.getBandModel().change (0, params::Field::Gain, 9.0);
        t.proc.getBandModel().closeUndoStep ("mine");
        t.proc.copySlot (0, 1);
        h.wait (0.02);
        REQUIRE (gain (t) == Approx (2.0).margin (0.01));
        const auto p = h.graph.nodeAt (0);
        h.pull (p, { p.x, p.y - 30.0f });
        h.graph.undo();
        CHECK (gain (t) == Approx (2.0).margin (0.01));
        h.graph.undo();
        CHECK (gain (t) == Approx (9.0).margin (0.01));
    }
}

TEST_CASE ("Undo: what is new in 0.8.0 can be taken back in a session of 0.7.0, and Redo stays", "[graph][detail][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    juce::MemoryBlock data, old;
    {
        ZygoteEqProcessor a;
        auto b = moving (3000.0, -6.0);
        b.classic = true;
        a.getBandModel().add (b);
        a.getStateInformation (data);
        auto tree = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize()));
        tree.setProperty ("stateVersion", 6, nullptr);
        for (int k = 0; k < dsp::kNumBands; ++k)
            for (int f = params::kNumFields070; f < params::kNumFields; ++f)
                tree.removeChild (tree.getChildWithProperty ("id", params::bandId (k, static_cast<params::Field> (f))), nullptr);
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
    }
    ZygoteEqProcessor proc;
    proc.setStateInformation (old.getData(), (int) old.getSize());
    prepare (proc);
    Hand h (proc);
    auto& m = proc.getBandModel();
    m.change (0, params::Field::Classic, 0.0);
    m.closeUndoStep ("Update");
    m.change (0, params::Field::Gain, 2.0);
    m.closeUndoStep ("Gain");
    m.change (0, params::Field::Steepness, 0.5);
    m.closeUndoStep ("Ratio");
    h.wait (0.02);
    h.graph.undo();
    CHECK (h.band (0).steepness == Approx (dsp::BandSettings {}.steepness));
    CHECK (h.band (0).gainDb == Approx (2.0).margin (1.0e-4));
    h.graph.undo();
    h.graph.undo();
    CHECK (h.band (0).classic);

    // Points dragged anywhere, taken back: the state writes itself some time later, and the way forward is still there.
    std::mt19937 rng (4);
    std::uniform_real_distribution<float> any (-60.0f, 60.0f);
    int lost = 0;
    for (int i = 0; i < 40; ++i)
    {
        const auto p = h.graph.nodeAt (0);
        h.pull (p, { std::clamp (p.x + any (rng), 100.0f, 1000.0f), std::clamp (p.y + any (rng), 100.0f, 560.0f) });
        h.graph.undo();
        (void) proc.getValueTreeState().copyState(); // what its timer does
        lost += proc.getUndoManager().canRedo() ? 0 : 1;
        h.graph.redo();
    }
    CHECK (lost == 0);
}

TEST_CASE ("Undo: the wheel on a point and then on the read-out are two steps", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    h.click (h.graph.nodeAt (k));
    const auto q = h.hud (HudKind::Q);
    h.wheel (q, 1.0f); // the value the read-out turned last
    const int before = t.steps();
    const auto p = h.graph.nodeAt (k);
    h.move (p);
    h.now += 0.03;
    h.graph.mouseWheel (p, 1.0f, {});
    h.move (q);
    h.now += 0.10;
    h.graph.mouseWheel (q, 1.0f, {});
    h.wait (1.0);
    CHECK (t.steps() == before + 2);
}

TEST_CASE ("The host never sees a gesture begin twice or end twice, whatever is chosen while the wheel still turns", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    t.add (band (BandShape::Bell, 1000.0, 3.0));
    t.proc.selectSlot (1);
    struct Watcher final : juce::AudioProcessorListener
    {
        std::map<int, int> open;
        int wrong = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override { wrong += open[index]++ != 0 ? 1 : 0; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override { wrong += --open[index] != 0 ? 1 : 0; }
    } watcher;
    t.proc.addListener (&watcher);
    const std::function<void()> choices[] { [&] { t.proc.selectSlot (0); }, [&] { t.proc.getPresetManager().load (3); }, [&] { t.proc.copySlot (1, 0); }, [&] { t.proc.beginMorph(); t.proc.morphTo (0.4); t.proc.endMorph(); }, [&] { h.graph.undo(); } };
    for (const auto& choose : choices)
    {
        const auto p = h.graph.nodeAt (0);
        h.move (p);
        h.graph.mouseWheel (p, 1.0f, {});
        h.now += 0.1;
        choose();
        h.now += 0.05;
        h.graph.mouseWheel (p, 1.0f, {});
        h.wait (1.0);
    }
    t.proc.removeListener (&watcher);
    CHECK (watcher.wrong == 0);
    for (const auto& [index, count] : watcher.open)
        CHECK (count == 0);
}

TEST_CASE ("A band of 0.7.0 keeps its dynamics until Update: no gesture changes them on the side", "[graph][detail][legacy]")
{
    auto b = moving (1000.0, -9.0, -30.0);
    b.classic = true;
    b.attackMs = 3.0;
    b.releaseMs = 80.0;
    {
        // Double-click on its range, then Esc: nothing has happened.
        Bench t;
        auto& h = *t.hand;
        const int k = t.add (b);
        juce::String first;
        h.graph.onType = [&] (juce::Rectangle<float>, juce::String s, std::function<void (juce::String)>) { first = s; };
        h.click (h.graph.nodeAt (k));
        h.wait (1.0);
        h.doubleClick (h.hud (HudKind::Range));
        CHECK (first.contains ("9"));
        CHECK (h.band (k).classic);
        CHECK (h.band (k).rangeDb == Approx (-9.0));
        // On its threshold, wherever on the value the mouse is, although the row gets narrower after the first click.
        for (const float part : { 0.15f, 0.5f, 0.85f })
        {
            h.wait (1.0);
            first = {};
            render::Pt p {};
            for (const auto& i : h.state().hudItems)
                if (i.kind == HudKind::Threshold)
                    p = { h.state().hudBox.getX() + i.box.getX() + part * i.box.getWidth(), h.state().hudBox.getY() + i.box.getCentreY() };
            h.doubleClick (p);
            INFO ("at " << part << " of the value");
            CHECK (first.contains ("30"));
            CHECK (h.band (k).on);
            CHECK (h.band (k).classic);
            CHECK (h.band (k).rangeDb == Approx (-9.0));
            CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Off);
        }
    }
    {
        // The wheel takes the range through 0 and back in one turn.
        Bench t;
        auto& h = *t.hand;
        auto small = b;
        small.rangeDb = -1.0;
        const int k = t.add (small);
        const auto p = h.graph.nodeAt (k);
        h.move (p, Hand::mods (false, false, true));
        for (const float notch : { 1.0f, 1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f })
        {
            h.now += 0.05;
            h.graph.mouseWheel (p, notch, Hand::mods (false, false, true));
        }
        h.wait (1.0);
        CHECK (h.band (k).classic);
    }
    {
        // Spectral needs the dynamics of today: the times set by hand come along.
        Bench t;
        auto& h = *t.hand;
        const int k = t.add (b);
        h.click (h.graph.nodeAt (k), {}, 'r');
        h.click (h.wheelItem (WheelAction::Spectral));
        CHECK (h.band (k).spectral != dsp::BandSpectral::Off);
        CHECK_FALSE (h.band (k).classic);
        CHECK_FALSE (h.band (k).autoTime);
        CHECK (h.band (k).attackMs == Approx (3.0));
    }
}

TEST_CASE ("A double-click on a button of the read-out is one click", "[graph][detail]")
{
    for (const auto kind : { HudKind::Shape, HudKind::Delete, HudKind::Update })
        for (const float dx : { -6.0f, 0.0f, 6.0f })
        {
            Bench t;
            auto& h = *t.hand;
            auto b = moving (1000.0, -6.0);
            b.classic = true;
            const int k = t.add (b);
            h.click (h.graph.nodeAt (k));
            h.wait (1.0);
            auto p = h.hud (kind);
            p.x += dx;
            h.doubleClick (p);
            INFO ("button " << (int) kind << ", " << dx << " px beside its middle");
            CHECK (h.state().wheel == (kind == HudKind::Shape));
            CHECK (h.count() == (kind == HudKind::Delete ? 0 : 1));
            if (kind != HudKind::Delete)
            {
                CHECK (h.band (k).on);
                CHECK (h.band (k).shape == BandShape::Bell);
                CHECK (h.band (k).placement == StereoMode::Stereo);
                CHECK (h.band (k).spectral == dsp::BandSpectral::Off);
                CHECK (h.band (k).classic == (kind != HudKind::Update));
            }
        }
}

TEST_CASE ("Switched on with a click and typed right after: Esc leaves the band as the click made it", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0));
    juce::String first;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String s, std::function<void (juce::String)>) { first = s; };
    h.click (h.graph.nodeAt (k));
    h.wait (1.0);
    h.click (h.hud (HudKind::Range)); // Dynamic
    const double range = h.band (k).rangeDb;
    REQUIRE (range != 0.0);
    h.now += 0.35;
    h.doubleClick (h.hud (HudKind::Range));
    CHECK (h.band (k).rangeDb == Approx (range));
    CHECK (first.getDoubleValue() != 0.0);
}

// ---- a gesture and what happens meanwhile --------------------------------------------------------

TEST_CASE ("A group that is dragged stays together, whatever happens to the selection", "[graph][detail][advice]")
{
    for (const bool escape : { false, true })
    {
        Bench t (true);
        auto& h = *t.hand;
        const int a = t.add (band (BandShape::Bell, 400.0, 3.0)), b = t.add (band (BandShape::Bell, 3000.0, -3.0));
        if (! escape)
        {
            t.listen (rumblingVoice());
            h.graph.askAdvice();
        }
        h.click (h.graph.nodeAt (a));
        h.click (h.graph.nodeAt (b), Hand::mods (false, true));
        const auto pa = h.graph.nodeAt (a), pb = h.graph.nodeAt (b);
        const int before = t.steps();
        h.press (pa);
        h.drag (pa, { pa.x + 40.0f, pa.y });
        if (escape)
            h.key (juce::KeyPress::escapeKey);
        else
            t.finishJob(); // the answer waits for the hand
        h.drag ({ pa.x + 40.0f, pa.y }, { pa.x + 80.0f, pa.y });
        h.release ({ pa.x + 80.0f, pa.y });
        CHECK (h.graph.nodeAt (a).x - pa.x == Approx (80.0f).margin (0.5f));
        CHECK (h.graph.nodeAt (b).x - pb.x == Approx (80.0f).margin (0.5f));
        CHECK (t.steps() == before + 1);
        h.wait (0.02);
        CHECK (h.state().offer.items.empty() == escape);
    }
}

TEST_CASE ("A drawing that is given up in the middle is gone", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    h.graph.setSketchMode (true);
    const auto left = Hand::with ({}, 'l');
    h.graph.mouseDown (h.at (200.0, 2.0), left);
    for (double f = 200.0; f < 600.0; f *= 1.03)
        h.graph.mouseDrag (h.at (f, 4.0), left);
    h.key (juce::KeyPress::escapeKey);
    CHECK_FALSE (h.state().sketchMode);
    for (double f = 600.0; f < 3000.0; f *= 1.03)
        h.graph.mouseDrag (h.at (f, 6.0), left);
    h.graph.mouseUp (h.at (3000.0, 6.0), {});
    CHECK (h.count() == 0);
}

TEST_CASE ("What belonged to a band goes with it: listening, selection; undo shows the point again", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    h.doubleClick (h.at (1000.0, 5.0));
    h.move (h.graph.nodeAt (0));
    h.click (h.hud (HudKind::Solo));
    REQUIRE (t.proc.getListening().band == 0);
    h.graph.undo(); // the band had never been
    CHECK (h.count() == 0);
    CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Off);
    CHECK_FALSE (h.state().selected[0]);

    const int k = t.add (band (BandShape::Bell, 1000.0, 20.0));
    h.graph.select (k);
    h.graph.removeSelection();
    h.graph.resetView();
    REQUIRE (h.plane().rangeDb < 20.0f);
    h.graph.undo();
    h.wait (0.05);
    CHECK (h.plane().rangeDb >= 20.0f);
}

// ---- the read-out ---------------------------------------------------------------------------------

TEST_CASE ("The wheel on a value of the read-out turns that value, also when the row changes under it", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::LowCut, 100.0, 0.0, 0.7071, 24));
    h.click (h.graph.nodeAt (k));
    const auto slope = h.hud (HudKind::Slope);
    h.move (slope);
    for (int i = 0; i < 8; ++i)
    {
        h.now += 0.1;
        h.graph.mouseWheel (slope, -1.0f, {});
    }
    h.wait (1.0);
    CHECK (h.band (k).slope == 6);
    CHECK (h.band (k).placement == StereoMode::Stereo);
    // A drag: down to the end and back up.
    h.press (slope);
    h.drag (slope, { slope.x, slope.y + 60.0f });
    h.drag ({ slope.x, slope.y + 60.0f }, { slope.x, slope.y - 60.0f });
    h.release ({ slope.x, slope.y - 60.0f });
    CHECK (h.band (k).slope > 6);
}

TEST_CASE ("Typing a value of the read-out starts from the value that was there", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = moving (1000.0, -9.0);
    const int k = t.add (b);
    juce::String first;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String s, std::function<void (juce::String)>) { first = s; };
    h.click (h.graph.nodeAt (k));
    h.doubleClick (h.hud (HudKind::Range));
    CHECK (first.contains ("9"));
    CHECK (h.band (k).rangeDb == Approx (-9.0));
}

TEST_CASE ("A click on a button of the read-out counts although the hand slips a little", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0));
    h.click (h.graph.nodeAt (k));
    const auto p = h.hud (HudKind::Power);
    h.pull (p, { p.x + 4.0f, p.y + 1.0f });
    CHECK_FALSE (h.band (k).on);
}

TEST_CASE ("Detection and times of several bands: a sensible threshold and its own times for each", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const int a = t.add (moving (200.0, -9.0)), b = t.add (moving (5000.0, -9.0));
    for (const int k : { a, b })
        setParam (t.proc, params::bandId (k, params::Field::Detection), 0.0);
    h.wait (0.02);
    h.click (h.graph.nodeAt (a));
    h.click (h.graph.nodeAt (b), Hand::mods (false, true));
    h.wheel (h.hud (HudKind::Detection), -1.0f);
    for (const int k : { a, b })
    {
        CHECK (h.band (k).detection == BandDetection::Relative);
        CHECK (h.band (k).thresholdDb == Approx (6.0));
    }
    h.click (h.hud (HudKind::Times));
    CHECK_FALSE (h.band (a).autoTime);
    CHECK (h.band (a).attackMs > 5.0 * h.band (b).attackMs); // 2.5 periods each
}

// ---- the zone ---------------------------------------------------------------------------------------

TEST_CASE ("Every line and side of the zone can be taken where it is drawn, at the edges too", "[graph][detail][zone]")
{
    struct Case
    {
        double threshold, range, steepness;
        float span;
    };
    for (const auto& c : { Case { -24.0, -20.0, 0.75, 96.0f }, Case { -25.0, -12.0, 0.5, 96.0f }, Case { -60.0, -8.0, 0.75, 60.0f }, Case { -24.0, -10.0, 0.75, 96.0f } })
    {
        Bench t;
        auto& h = *t.hand;
        auto o = h.graph.options();
        o.span = c.span;
        h.graph.setOptions (o);
        auto b = moving (1000.0, c.range, c.threshold);
        b.steepness = c.steepness;
        const int k = t.add (b);
        t.tone (1000.0, 0.01, 20);
        h.click (h.graph.nodeAt (k));
        const auto& plane = h.plane();
        const auto drawn = [&] (double db) { return std::clamp (plane.ySpectrum (db + h.state().options.lift (1000.0)), plane.top + 2.0f, plane.bottom() - 2.0f); };
        const float yStart = drawn (c.threshold), yFull = drawn (c.threshold + ui::fullAbove (h.band (k), 1.0));
        const auto span = ui::thresholdSpan (plane, h.band (k));
        const float x = h.graph.nodeAt (k).x + 25.0f;
        INFO ("threshold " << c.threshold << ", range " << c.range << ", " << c.span << " dB");
        const auto find = [&] (render::Pt p) {
            h.move (h.graph.nodeAt (k));
            h.move (p);
            return h.state().hoverPart;
        };
        CHECK (find ({ x, yStart }) == Part::Threshold);
        CHECK (find ({ x, yFull }) == Part::Full);
        CHECK (find ({ span.getEnd(), 0.5f * (yStart + yFull) }) == Part::DetectHigh);
    }
    // Shelves and tilts have open ends: they can be taken near the edge of the graph.
    for (const auto shape : { BandShape::LowShelf, BandShape::HighShelf, BandShape::Tilt })
    {
        Bench t;
        auto& h = *t.hand;
        auto b = moving (1000.0, -10.0, -40.0, 0.7);
        b.shape = shape;
        const int k = t.add (b);
        t.tone (1000.0, 0.01, 20);
        h.click (h.graph.nodeAt (k));
        const float lift = h.state().options.lift (ui::detectionHz (h.band (k)));
        const float middle = 0.5f * (h.plane().ySpectrum (-40.0 + lift) + h.plane().ySpectrum (-40.0 + ui::fullAbove (h.band (k), 1.0) + lift));
        const auto span = ui::thresholdSpan (h.plane(), h.band (k));
        INFO (dsp::bandShapeName (shape));
        for (const bool high : { false, true })
        {
            h.move (h.graph.nodeAt (k));
            h.move ({ high ? span.getEnd() : span.getStart(), middle });
            CHECK (h.state().hoverPart == (high ? Part::DetectHigh : Part::DetectLow));
        }
    }
}

TEST_CASE ("Pulling a side of a narrow band inwards makes its region narrower", "[graph][detail][zone]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (moving (1000.0, -8.0, -40.0, 10.0));
    t.tone (1000.0, 0.01, 20);
    h.click (h.graph.nodeAt (k));
    const double lift = h.state().options.lift (1000.0);
    const float middle = 0.5f * (h.plane().ySpectrum (-40.0 + lift) + h.plane().ySpectrum (-40.0 + ui::fullAbove (h.band (k), 1.0) + lift));
    const double before = ui::detectionRegion (h.band (k)).getEnd();
    const render::Pt from { ui::thresholdSpan (h.plane(), h.band (k)).getEnd(), middle };
    h.move (from);
    REQUIRE (h.state().hoverPart == Part::DetectHigh);
    h.pull (from, { from.x - 4.0f, from.y });
    CHECK (ui::detectionRegion (h.band (k)).getEnd() < before);
}

TEST_CASE ("The open side of a shelf stays under the hand, also in a zoomed view", "[graph][detail][zone]")
{
    for (const auto shape : { BandShape::LowShelf, BandShape::HighShelf, BandShape::Tilt })
        for (const bool high : { false, true })
        {
            Bench t;
            auto& h = *t.hand;
            auto b = moving (800.0, -10.0, -40.0, 0.7);
            b.shape = shape;
            const int k = t.add (b);
            t.tone (800.0, 0.01, 20);
            const auto axis = render::Pt { h.plane().x (800.0), h.plane().bottom() + 12.0f };
            h.wheel (axis, 3.0f); // closer
            REQUIRE (h.plane().lowHz > 25.0);
            h.click (h.graph.nodeAt (k));
            const float lift = h.state().options.lift (ui::detectionHz (h.band (k)));
            const float middle = 0.5f * (h.plane().ySpectrum (-40.0 + lift) + h.plane().ySpectrum (-40.0 + ui::fullAbove (h.band (k), 1.0) + lift));
            const auto span = ui::thresholdSpan (h.plane(), h.band (k));
            const render::Pt from { high ? span.getEnd() : span.getStart(), middle }, to { from.x + (high ? -120.0f : 120.0f), middle };
            h.move (h.graph.nodeAt (k));
            h.move (from);
            INFO (dsp::bandShapeName (shape) << (high ? ", upper side" : ", lower side"));
            REQUIRE (h.state().hoverPart == (high ? Part::DetectHigh : Part::DetectLow));
            h.pull (from, to);
            const auto now = ui::thresholdSpan (h.plane(), h.band (k));
            CHECK ((high ? now.getEnd() : now.getStart()) == Approx (to.x).margin (1.5));
        }
}

TEST_CASE ("The zone never promises more than 30 dB", "[graph][detail][zone]")
{
    auto b = moving (1000.0, -20.0);
    CHECK (ui::fullAbove (b, 2.0) == Approx (dsp::dynamics::fullAt (30.0, b.steepness)));
}

TEST_CASE ("The line of a spectral band is its own, also when the host has stopped calling", "[graph][detail][zone]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = moving (500.0, -8.0, -45.0, 0.8);
    b.spectral = dsp::BandSpectral::Medium;
    const int low = t.add (b);
    b.frequency = 700.0;
    b.thresholdDb = -25.0;
    const int high = t.add (b);
    h.click (h.graph.nodeAt (low));
    t.tone (600.0, 0.01, 20);
    const auto onTheLine = [&] (double threshold, int band) { // it falls 1.5 dB per octave from the frequency of the band; the read-out covers some of it
        int n = 0;
        for (const double hz : { 160.0, 220.0, 300.0, 1700.0, 2300.0, 3100.0 })
            n += t.under ({ h.plane().x (hz), h.plane().ySpectrum (threshold - 1.5 * std::log2 (hz / h.band (band).frequency) + h.state().options.lift (hz)) }) == Part::Threshold ? 1 : 0;
        return n;
    };
    CHECK (onTheLine (-45.0, low) > 1);
    h.click (h.graph.nodeAt (high)); // no sound any more
    CHECK (onTheLine (-45.0, low) == 0);
    CHECK (onTheLine (-25.0, high) == 0);
    t.tone (600.0, 0.01, 20);
    CHECK (onTheLine (-25.0, high) > 1);
}

TEST_CASE ("What moves a spectral band, and a tilt, is heard as the band hears it", "[plugin][detail][listening]")
{
    for (const bool tilt : { false, true })
    {
        Bench t;
        auto b = moving (5000.0, -8.0);
        if (tilt)
            b.shape = BandShape::Tilt;
        else
        {
            b.freeDetection = true; // from before it became spectral
            b.detectLowHz = 100.0;
            b.detectHighHz = 200.0;
            b.spectral = dsp::BandSpectral::Medium;
        }
        const int k = t.add (b);
        t.proc.setListening ({ dsp::Listening::Mode::Trigger, k, 1000.0, 2.0 });
        const int n = 512 * 200;
        std::vector<float> x ((std::size_t) n), y;
        for (int i = 0; i < n; ++i)
            x[(std::size_t) i] = (float) (0.1 * std::sin (dsp::kTwoPi * 140.625 * i / 48000.0) + 0.1 * std::sin (dsp::kTwoPi * 5015.625 * i / 48000.0));
        juce::MidiBuffer midi;
        for (int at = 0; at < n; at += 512)
        {
            for (int c = 0; c < 2; ++c)
                t.buffer.copyFrom (c, 0, x.data() + at, 512);
            t.proc.processBlock (t.buffer, midi);
            y.insert (y.end(), t.buffer.getReadPointer (0), t.buffer.getReadPointer (0) + 512);
        }
        const auto level = [&y, n] (double hz) {
            std::complex<double> sum (0.0, 0.0);
            for (int i = n / 2; i < n; ++i)
                sum += (double) y[(std::size_t) i] * std::polar (1.0, -dsp::kTwoPi * hz * i / 48000.0);
            return 20.0 * std::log10 (std::abs (sum) * 4.0 / n / 0.1);
        };
        INFO (dsp::bandShapeName (b.shape) << ": 140 Hz " << level (140.625) << " dB, 5 kHz " << level (5015.625) << " dB");
        CHECK (level (5015.625) > -1.5);
        CHECK ((tilt ? level (140.625) > -1.0 : level (140.625) < -20.0));
    }
}

// ---- proposals ---------------------------------------------------------------------------------------

TEST_CASE ("Keep keeps what was heard: no moment without it, the same level, with any strength of the curve", "[plugin][detail][advice]")
{
    for (const double scale : { 1.0, 2.0, 0.5 })
    {
        Bench t (true);
        auto& h = *t.hand;
        setParam (t.proc, params::id::scale, scale);
        h.wait (0.02);
        t.listen (rumblingVoice());
        t.propose();
        const auto heard = t.proc.heardParameters();
        // What an audio block would play at every moment while the parameters are written.
        struct Watcher final : juce::AudioProcessorValueTreeState::Listener
        {
            std::function<void()> then;
            void parameterChanged (const juce::String&, float) override { then(); }
        } watcher;
        int least = 1000;
        const auto used = [] (const dsp::EqParameters& p) { return (int) std::count_if (p.bands.begin(), p.bands.end(), [] (const auto& b) { return b.used; }); };
        watcher.then = [&] { least = std::min (least, used (t.proc.heardParameters())); };
        auto& state = t.proc.getValueTreeState();
        for (auto* p : t.proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                state.addParameterListener (r->getParameterID(), &watcher);
        const int before = t.steps();
        h.graph.keepOffer();
        for (auto* p : t.proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                state.removeParameterListener (r->getParameterID(), &watcher);
        CHECK (least == used (heard));
        const auto kept = t.proc.getBandModel().read();
        const auto was = dsp::makeDesign (heard, 48000.0), is = dsp::makeDesign (kept, 48000.0);
        for (const double f : { 40.0, 90.0, 300.0, 1000.0, 5000.0 })
            CHECK (is.magnitudeDb (f) == Approx (was.magnitudeDb (f)).margin (0.01));
        CHECK (kept.outputGainDb == Approx (heard.outputGainDb).margin (0.06));
        CHECK (t.steps() == before + 1);
    }
}

TEST_CASE ("The hand takes the curve that is drawn: a proposal, a band that moves", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    t.propose();
    Drawing d (t.proc);
    d.settle (h.state());
    int checked = 0;
    for (const double f : { 40.0, 60.0, 80.0, 500.0, 2500.0 })
        if (const double drawn = d.scene.drawnCurveDb (f); std::abs (drawn) < 11.0)
        {
            INFO (f << " Hz, drawn at " << drawn << " dB");
            CHECK (t.under (h.at (f, drawn)) != Part::Background);
            if (std::abs (drawn) > 3.0)
                CHECK (t.under (h.at (f, 0.0)) != Part::Curve);
            ++checked;
        }
    CHECK (checked > 2);
    h.graph.closeOffer();

    h.graph.clearAll();
    t.add (moving (1000.0, -10.0, -60.0));
    t.tone (1000.0, 0.3, 60);
    h.graph.deselect();
    d.settle (h.state());
    const double low = d.scene.drawnCurveDb (1350.0);
    REQUIRE (low < -2.0);
    CHECK (t.under (h.at (1350.0, low)) == Part::Curve); // the bright line

    // A band that only moves, and only on the sides: its line is not part of the curve at rest.
    h.graph.clearAll();
    auto side = moving (1000.0, -10.0, -60.0);
    side.placement = StereoMode::Side;
    t.add (side);
    juce::MidiBuffer midi;
    for (int block = 0; block < 60; ++block)
    {
        for (int i = 0; i < 512; ++i)
        {
            const auto v = (float) (0.3 * std::sin (dsp::kTwoPi * 1000.0 * (block * 512 + i) / 48000.0));
            t.buffer.setSample (0, i, v);
            t.buffer.setSample (1, i, -v);
        }
        t.proc.processBlock (t.buffer, midi);
    }
    h.graph.deselect();
    REQUIRE (t.proc.getMeters().bandGainDb[0].load() < -5.0f);
    dsp::BandDesign now;
    dsp::designBand (side, t.proc.getMeters().bandGainDb[0].load(), side.q, 48000.0, now);
    const double moved = 10.0 * std::log10 (now.digitalPower (dsp::BiquadCoefficients::sinHalfSquared (dsp::kTwoPi * 1350.0 / 48000.0)));
    REQUIRE (moved < -2.0);
    CHECK (t.under (h.at (1350.0, moved)) == Part::Curve);
}

TEST_CASE ("Assist: a corrected mark does not come back, and a proposal takes the marks away", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    h.graph.setAssist (true);
    t.listen (rumblingVoice());
    h.wait (3.0);
    t.finishJob();
    REQUIRE_FALSE (h.state().marks.empty());
    const auto m = h.state().marks.front();
    const render::Pt at { h.plane().x (m.hz), ui::markY (h.plane(), m.kind) };
    t.listen (sine (4800, 300.0, 48000.0, 0.01)); // something new to look at
    h.wait (3.0);                                 // the next look starts, and the click comes before its answer
    h.graph.mouseMove (at, {});
    h.graph.mouseDown (at, Hand::with ({}, 'l'));
    h.graph.mouseUp (at, {});
    REQUIRE (h.count() == 1);
    t.finishJob();
    for (const auto& n : h.state().marks)
        CHECK_FALSE ((n.kind == m.kind && std::abs (std::log2 (n.hz / m.hz)) < 0.05));
    h.graph.undo();
    h.wait (3.0);
    t.finishJob();
    h.graph.askAdvice();
    CHECK (h.state().marks.empty());
}

TEST_CASE ("Assist looks when there is something new, not again and again at the same sound", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    h.graph.setAssist (true);
    t.listen (rumblingVoice());
    int looks = 0;
    for (int i = 0; i < 5; ++i)
    {
        h.wait (12.0);
        looks += t.proc.getAdvice().running() == AdviceService::Job::Look ? 1 : 0;
        t.finishJob();
    }
    CHECK (looks <= 1);
    t.listen (sine (9600, 300.0, 48000.0, 0.05));
    h.wait (12.0);
    CHECK (t.proc.getAdvice().running() != AdviceService::Job::None);
    t.finishJob();
}

TEST_CASE ("Assist: off and on again shows the marks although nothing plays; another strength of the curve is something new", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    h.graph.setAssist (true);
    t.listen (rumblingVoice());
    h.wait (3.0);
    t.finishJob();
    const auto marks = h.state().marks.size();
    REQUIRE (marks > 0);
    h.graph.setAssist (false);
    CHECK (h.state().marks.empty());
    h.graph.setAssist (true);
    h.wait (3.0);
    t.finishJob();
    CHECK (h.state().marks.size() == marks);
    h.wait (20.0);
    REQUIRE (t.proc.getAdvice().running() == AdviceService::Job::None);
    setParam (t.proc, params::id::scale, 0.5);
    h.wait (3.0);
    CHECK (t.proc.getAdvice().running() == AdviceService::Job::Look);
    t.finishJob();
}

TEST_CASE ("Assist does not wait longer because its answer waited for the hand", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    h.graph.setAssist (true);
    const int k = t.add (band (BandShape::Bell, 3000.0, 1.0));
    t.listen (rumblingVoice());
    const auto p = h.graph.nodeAt (k);
    h.press (p);
    h.drag (p, { p.x + 20.0f, p.y });
    h.wait (3.0); // the look starts, and its answer comes while the point is held
    t.proc.getAdvice().wait();
    for (int i = 0; i < 100; ++i)
        h.wait (0.1);
    h.release ({ p.x + 20.0f, p.y });
    h.wait (0.05);
    t.listen (sine (9600, 300.0, 48000.0, 0.05));
    h.wait (3.0);
    CHECK (t.proc.getAdvice().running() == AdviceService::Job::Look);
    t.finishJob();
}

TEST_CASE ("The first question of a comparison plays the sound the mouse is waiting on", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    h.graph.askDuel();
    t.finishJob();
    REQUIRE (h.state().offer.duel);
    const auto b = t.button (GraphOffer::Action::B);
    h.graph.closeOffer();
    h.wait (0.1);
    h.move (b);
    h.graph.askDuel();
    t.finishJob();
    REQUIRE (h.state().offer.duel);
    REQUIRE (h.state().offer.hotButton >= 0);
    for (std::size_t i = 0; i < h.state().offer.buttons.size(); ++i)
        if (const auto& x = h.state().offer.buttons[i]; x.action == GraphOffer::Action::A || x.action == GraphOffer::Action::B)
            CHECK (x.on == ((int) i == h.state().offer.hotButton));
}

TEST_CASE ("No place left: the plug-in says so, before and after", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    t.propose();
    for (int k = h.count(); k < dsp::kNumBands; ++k)
        t.proc.getBandModel().add (band (BandShape::Bell, 30.0 * std::pow (1.2, k), 0.5));
    h.wait (0.05);
    h.graph.keepOffer();
    CHECK (h.state().notice.contains ("in use"));
    CHECK (h.count() == dsp::kNumBands);
    h.graph.askAdvice();
    CHECK (h.state().notice.contains ("in use"));
    CHECK_FALSE (h.state().offer.on);
}

TEST_CASE ("Two sounds of a comparison are equally loud and as different as they are meant, with any strength of the curve", "[plugin][detail][advice]")
{
    std::array<double, 3> apart {};
    for (std::size_t i = 0; i < 3; ++i)
    {
        Bench t (true);
        auto& h = *t.hand;
        const double scale = i == 0 ? 1.0 : (i == 1 ? 2.0 : 0.5);
        setParam (t.proc, params::id::scale, scale);
        h.wait (0.05);
        const auto x = talking (9.0, 4);
        t.listen (x);
        h.graph.askDuel();
        t.finishJob();
        REQUIRE (h.state().offer.duel);
        double loud[2] {}, bright[2] {};
        for (int side = 0; side < 2; ++side)
        {
            h.move (t.button (side == 0 ? GraphOffer::Action::A : GraphOffer::Action::B));
            const auto d = dsp::makeDesign (t.proc.heardParameters(), 48000.0);
            for (const double f : { 60.0, 330.0, 1000.0, 3000.0, 12000.0 })
                bright[side] += d.magnitudeDb (f);
            t.proc.resetIntegratedLoudness();
            t.listen (x);
            loud[side] = t.proc.getMeters().outIntegrated.load();
        }
        apart[i] = std::abs (bright[0] - bright[1]);
        INFO ("scale " << scale << ": " << loud[0] << " and " << loud[1] << " LUFS");
        CHECK (std::abs (loud[0] - loud[1]) < 0.5);
    }
    CHECK (apart[1] == Approx (apart[0]).epsilon (0.05));
    CHECK (apart[2] == Approx (apart[0]).epsilon (0.05));
}

TEST_CASE ("The next question starts with the sound under the mouse; hints and lit buttons do not stay behind", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    h.graph.askDuel();
    t.finishJob();
    REQUIRE (h.state().offer.duel);
    h.click (t.button (GraphOffer::Action::B));
    REQUIRE (h.state().offer.duel);
    for (const auto& b : h.state().offer.buttons)
        if (b.action == GraphOffer::Action::A || b.action == GraphOffer::Action::B)
            CHECK (b.on == (b.action == GraphOffer::Action::B));
    h.graph.closeOffer();
    h.wait (0.1);
    CHECK (h.state().hoverPart != Part::Card);
    CHECK_FALSE (h.state().hint.contains ("better"));

    t.propose();
    h.move (t.button (GraphOffer::Action::Keep));
    REQUIRE (h.state().offer.hotButton >= 0);
    h.graph.mouseExit();
    CHECK (h.state().offer.hotButton < 0);
}

TEST_CASE ("While a proposal waits, Delete drops the point under the mouse and D does not draw", "[graph][detail][advice]")
{
    Bench t (true);
    auto& h = *t.hand;
    t.listen (rumblingVoice());
    t.propose();
    h.move (h.graph.offerAt (0));
    REQUIRE (h.state().offer.hotItem == 0);
    CHECK (h.key (juce::KeyPress::deleteKey));
    CHECK_FALSE (h.state().offer.items[0].kept);
    CHECK (h.key ('D', {}, 'd'));
    CHECK_FALSE (h.state().sketchMode);
}

// ---- picture, session ---------------------------------------------------------------------------------

TEST_CASE ("The picture follows a slow band home, also in silence", "[scene][detail]")
{
    Bench t (true);
    auto& h = *t.hand;
    auto b = moving (1000.0, -12.0, -60.0);
    b.autoTime = false;
    b.releaseMs = 3000.0;
    t.add (b);
    Drawing d (t.proc);
    int still = 0;
    bool resting = false;
    long n = 0;
    juce::MidiBuffer midi;
    for (int frame = 0; frame < 60 * 30; ++frame)
    {
        t.buffer.setSize (2, 800, false, false, true);
        for (int i = 0; i < 800; ++i, ++n)
            for (int c = 0; c < 2; ++c)
                t.buffer.setSample (c, i, frame < 240 ? (float) (0.02 * std::sin (dsp::kTwoPi * 1000.0 * (double) n / 48000.0)) : 0.0f);
        for (int at = 0; at < 800; at += 400)
        {
            float* part[2] { t.buffer.getWritePointer (0, at), t.buffer.getWritePointer (1, at) };
            juce::AudioBuffer<float> piece (part, 2, 400);
            t.proc.processBlock (piece, midi);
        }
        h.wait (1.0 / 60.0);
        if (resting && ! d.scene.hasNews())
            continue;
        resting = false;
        d.settle (h.state(), 1);
        still = d.scene.isMoving() ? 0 : still + 1;
        resting = still > 40;
    }
    CHECK (std::abs (t.proc.getMeters().bandGainDb[0].load()) < 0.01f);
    CHECK (d.scene.drawnCurveDb (1000.0) == Approx (0.0).margin (0.02));
}

TEST_CASE ("A band in the place of another one is not drawn with its movement", "[scene][detail]")
{
    Bench t (true);
    auto& h = *t.hand;
    const int k = t.add (moving (1000.0, -12.0, -60.0));
    t.tone (1000.0, 0.3, 40);
    REQUIRE (t.proc.getMeters().bandGainDb[(std::size_t) k].load() < -11.0f);
    t.proc.getBandModel().remove (k); // and the host has stopped calling
    REQUIRE (t.add (moving (1000.0, -3.0, -60.0)) == k);
    Drawing d (t.proc);
    d.settle (h.state());
    CHECK (d.scene.drawnCurveDb (1000.0) > -3.01);
}

TEST_CASE ("The same spectrum of another instance is no news", "[graph][detail]")
{
    Bench t;
    auto& h = *t.hand;
    const std::vector<float> hz { 20.0f, 200.0f, 2000.0f }, db { -50.0f, -40.0f, -60.0f }, over { 0.0f, 1.0f, 0.0f };
    h.graph.setExternalSpectrum ("other", hz, db, over);
    const auto before = h.state().version;
    for (int i = 0; i < 5; ++i)
        h.graph.setExternalSpectrum ("other", hz, db, over);
    CHECK (h.state().version == before);
}

TEST_CASE ("The limits of the match come back with the session", "[plugin][detail][state]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    juce::MemoryBlock saved;
    {
        ZygoteEqProcessor proc;
        auto m = proc.getMatchSettings();
        m.lowHz = 3000.0;
        m.highHz = 18000.0;
        proc.setMatchSettings (m);
        proc.getStateInformation (saved);
    }
    ZygoteEqProcessor proc;
    proc.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (proc.getMatchSettings().lowHz == Approx (3000.0));
    CHECK (proc.getMatchSettings().highHz == Approx (18000.0));
}
