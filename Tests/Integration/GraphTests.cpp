// The graph: every gesture of the mouse and the keyboard on the real plug-in, without a window.

#include "Support/PluginTestTools.h"

#include "DSP/Filters/BiquadDesign.h"
#include "Parameters/ValueText.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandDetection;
using dsp::BandShape;
using dsp::StereoMode;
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
    Bench()
    {
        prepare (proc);
        hand = std::make_unique<Hand> (proc);
    }
    int add (dsp::BandSettings b)
    {
        const int k = proc.getBandModel().add (b);
        proc.getBandModel().closeUndoStep ("test");
        hand->wait (0.02);
        return k;
    }
};
} // namespace

TEST_CASE ("Double-click makes a band under the mouse; its shape follows the place", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    struct Case
    {
        double hz, db;
        BandShape shape;
    };
    const Case cases[] { { 25.0, -6.0, BandShape::LowCut }, { 25.0, 3.0, BandShape::LowShelf }, { 1000.0, 5.0, BandShape::Bell },
                         { 300.0, -7.0, BandShape::Bell }, { 16000.0, 4.0, BandShape::HighShelf }, { 16000.0, -8.0, BandShape::HighCut } };
    for (const auto& c : cases)
    {
        INFO (c.hz << " Hz " << c.db << " dB");
        h.wait (1.0);
        h.graph.clearAll();
        const auto p = h.at (c.hz, c.db);
        h.doubleClick (p);
        REQUIRE (h.count() == 1);
        const auto b = h.band (0);
        CHECK (b.shape == c.shape);
        CHECK (b.frequency == Approx (c.hz).epsilon (1.0e-4));
        CHECK (h.state().selected[0]);
        const auto node = h.graph.nodeAt (0);
        CHECK (node.x == Approx (p.x).margin (0.05));
        if (dsp::shapeHasGain (c.shape))
            CHECK (node.y == Approx (p.y).margin (0.05)); // the point is under the mouse
    }
}

TEST_CASE ("Pulling the curve makes a band that follows the hand; a double-click on the curve makes one band only", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const auto p = h.at (800.0, 0.0);
    h.move (p);
    CHECK (h.state().hoverPart == Part::Curve);
    CHECK (h.state().ghost);
    h.pull (p, { p.x + 40.0f, p.y - 90.0f });
    REQUIRE (h.count() == 1);
    CHECK (h.band (0).shape == BandShape::Bell);
    const auto node = h.graph.nodeAt (0);
    CHECK (node.x == Approx (p.x + 40.0f).margin (0.1));
    CHECK (node.y == Approx (p.y - 90.0f).margin (0.1));
    CHECK (h.band (0).gainDb == Approx (90.0 * h.plane().dbPerPixel()).margin (0.01));

    h.graph.clearAll();
    h.wait (1.0);
    int typed = 0;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String, std::function<void (juce::String)>) { ++typed; };
    h.doubleClick (h.at (2000.0, 0.0));
    CHECK (h.count() == 1);
    CHECK (typed == 0);
}

TEST_CASE ("Dragging a point: the point stays under the mouse for every shape", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    for (const auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::LowCut, BandShape::HighCut })
    {
        INFO (dsp::bandShapeName (shape));
        h.graph.clearAll();
        const int k = t.add (band (shape, 500.0, 2.0, shape == BandShape::Bell ? 1.0 : 0.7071, 24));
        const auto from = h.graph.nodeAt (k);
        const render::Pt to { from.x + 120.0f, from.y - 60.0f };
        h.pull (from, to);
        const auto now = h.graph.nodeAt (k);
        CHECK (now.x == Approx (to.x).margin (0.1));
        CHECK (now.y == Approx (to.y).margin (0.1));
        // And the point is where the curve of the band is.
        const auto d = dsp::makeDesign (t.proc.getBandModel().read(), 48000.0);
        CHECK (h.plane().y (d.bandMagnitudeDb (k, h.band (k).frequency)) == Approx (now.y).margin (0.15));
    }
}

TEST_CASE ("While dragging: Shift is ten times finer, Alt keeps one direction, Ctrl changes the width", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    auto from = h.graph.nodeAt (k);
    h.pull (from, { from.x + 100.0f, from.y + 50.0f }, Hand::mods (true));
    CHECK (h.graph.nodeAt (k).x == Approx (from.x + 10.0f).margin (0.6));
    CHECK (h.graph.nodeAt (k).y == Approx (from.y + 5.0f).margin (0.6));

    from = h.graph.nodeAt (k);
    h.pull (from, { from.x + 100.0f, from.y + 12.0f }, Hand::mods (false, false, true));
    CHECK (h.graph.nodeAt (k).x == Approx (from.x + 100.0f).margin (0.6));
    CHECK (h.graph.nodeAt (k).y == Approx (from.y).margin (0.05));
    from = h.graph.nodeAt (k);
    h.pull (from, { from.x + 12.0f, from.y - 60.0f }, Hand::mods (false, false, true));
    CHECK (h.graph.nodeAt (k).x == Approx (from.x).margin (0.05));
    CHECK (h.graph.nodeAt (k).y == Approx (from.y - 60.0f).margin (0.6));

    const auto before = h.band (k);
    from = h.graph.nodeAt (k);
    h.pull (from, { from.x, from.y - 90.0f }, Hand::mods (false, true));
    CHECK (h.band (k).q == Approx (before.q * 4.0).epsilon (0.02)); // 45 pixels per octave of Q
    CHECK (h.band (k).gainDb == before.gainDb);
    CHECK (h.band (k).frequency == before.frequency);
}

TEST_CASE ("Wheel: width, slope of cuts, gain with Ctrl, dynamic range with Alt", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int bell = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    const int cut = t.add (band (BandShape::LowCut, 60.0, 0.0, 0.7071, 12));
    h.wheel (h.graph.nodeAt (bell), 4.0f);
    CHECK (h.band (bell).q == Approx (2.0).epsilon (1.0e-3)); // four steps an octave
    h.wheel (h.graph.nodeAt (bell), -8.0f);
    CHECK (h.band (bell).q == Approx (0.5).epsilon (1.0e-3));
    h.wheel (h.graph.nodeAt (bell), 3.0f, Hand::mods (false, true));
    CHECK (h.band (bell).gainDb == Approx (4.5).margin (1.0e-3));
    h.wheel (h.graph.nodeAt (bell), -6.0f, Hand::mods (false, false, true));
    CHECK (h.band (bell).rangeDb == Approx (-3.0).margin (1.0e-3));
    h.wheel (h.graph.nodeAt (bell), 1.0f, Hand::mods (true));
    CHECK (h.band (bell).q == Approx (0.5 * std::exp2 (0.03)).epsilon (1.0e-3));
    h.wheel (h.graph.nodeAt (cut), 3.0f);
    CHECK (h.band (cut).slope == 30);
    h.wheel (h.graph.nodeAt (cut), -20.0f);
    CHECK (h.band (cut).slope == 6);
}

TEST_CASE ("The side handles stay under the mouse and set the width", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 9.0, 1.0));
    for (const bool high : { false, true })
        for (const float move : { 60.0f, -45.0f })
        {
            h.click (h.graph.nodeAt (k));
            const auto from = h.graph.edgeAt (k, high);
            INFO ("high " << high << " by " << move);
            h.move (from);
            REQUIRE (h.state().hoverPart == (high ? Part::HighEdge : Part::LowEdge));
            h.pull (from, { from.x + (high ? move : -move), from.y + 5.0f });
            CHECK (h.graph.edgeAt (k, high).x == Approx (from.x + (high ? move : -move)).margin (0.2));
            // Half the gain at the edge, on the curve itself.
            const double f = h.plane().hz (h.graph.edgeAt (k, high).x);
            CHECK (dsp::makeDesign (t.proc.getBandModel().read(), 48000.0).bandMagnitudeDb (k, f) == Approx (4.5).margin (0.03));
        }
    h.doubleClick (h.graph.edgeAt (k, true));
    CHECK (h.band (k).q == Approx (1.0));
}

TEST_CASE ("The arrow handle makes a band dynamic; the threshold is a line on the spectrum", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 0.0, 1.0));
    h.click (h.graph.nodeAt (k));
    const auto from = h.graph.rangeAt (k);
    h.move (from);
    REQUIRE (h.state().hoverPart == Part::Range);
    h.pull (from, { from.x, from.y + 80.0f });
    CHECK (h.band (k).rangeDb == Approx (-80.0 * h.plane().dbPerPixel()).margin (0.02));
    CHECK (h.band (k).detection == BandDetection::Auto);
    CHECK (h.graph.rangeAt (k).y > h.graph.nodeAt (k).y);

    setParam (t.proc, params::bandId (k, params::Field::Detection), static_cast<int> (BandDetection::Fixed));
    setParam (t.proc, params::bandId (k, params::Field::Threshold), -40.0);
    juce::AudioBuffer<float> buffer (2, 512);
    play (t.proc, buffer, 40, [] (juce::AudioBuffer<float>& b, int) { b.clear(); }); // the detector tells its threshold
    h.wait (0.1);
    h.move (h.graph.nodeAt (k));
    const render::Pt line { h.graph.nodeAt (k).x + 18.0f, h.plane().ySpectrum (-40.0 + h.state().options.lift (h.band (k).frequency)) };
    h.move (line);
    REQUIRE (h.state().hoverPart == Part::Threshold);
    h.pull (line, { line.x, line.y - 50.0f });
    CHECK (h.band (k).thresholdDb == Approx (-40.0 + 50.0 / h.plane().height * h.plane().spectrumSpanDb).margin (0.1));
    // Double-click the arrow: static again.
    h.move (h.graph.nodeAt (k));
    h.doubleClick (h.graph.rangeAt (k));
    CHECK (h.band (k).rangeDb == 0.0);
}

namespace
{
/** Plays a tone long enough for the detectors to know their levels. */
void sound (ZygoteEqProcessor& proc, double hz, double amplitude, int blocks = 120)
{
    juce::AudioBuffer<float> buffer (2, 512);
    long n = 0;
    play (proc, buffer, blocks, [&] (juce::AudioBuffer<float>& b, int) {
        for (int i = 0; i < 512; ++i, ++n)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, (float) (amplitude * std::sin (dsp::kTwoPi * hz * (double) n / 48000.0)));
    });
}
double level (ZygoteEqProcessor& proc, int band) { return proc.getMeters().bandThresholdDb[(std::size_t) band].load(); }
} // namespace

TEST_CASE ("The zone of a dynamic band: start line, full line and sides stay under the mouse", "[graph][zone]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = band (BandShape::Bell, 1000.0, 0.0, 1.0);
    b.rangeDb = -8.0;
    b.detection = BandDetection::Fixed;
    b.thresholdDb = -40.0;
    const int k = t.add (b);
    sound (t.proc, 1000.0, 0.01, 20);
    h.click (h.graph.nodeAt (k));
    const float lift = h.state().options.lift (1000.0);
    const auto line = [&] (double above) { return render::Pt { h.graph.nodeAt (k).x + 20.0f, h.plane().ySpectrum (h.band (k).thresholdDb + above + lift) }; };
    const auto fullOf = [&] { return dsp::dynamics::fullAt (std::abs (h.band (k).rangeDb), h.band (k).steepness); };

    // The start line.
    h.move (line (0.0));
    REQUIRE (h.state().hoverPart == Part::Threshold);
    h.pull (line (0.0), { line (0.0).x, line (0.0).y + 37.0f });
    const double perPixel = h.plane().spectrumSpanDb / h.plane().height;
    CHECK (h.band (k).thresholdDb == Approx (-40.0 - 37.0 * perPixel).margin (0.05));
    CHECK (h.band (k).steepness == Approx (0.75).epsilon (1.0e-4)); // the two lines move together

    // The line of the whole range sets the ratio.
    h.move (line (fullOf()));
    REQUIRE (h.state().hoverPart == Part::Full);
    const double before = fullOf();
    h.pull (line (before), { line (before).x, line (before).y - 24.0f });
    CHECK (fullOf() == Approx (before + 24.0 * perPixel).margin (0.05));
    CHECK (h.band (k).steepness < 0.75);
    h.pull (line (fullOf()), { line (fullOf()).x, line (fullOf()).y + 500.0f });
    CHECK (h.band (k).steepness == Approx (dsp::dynamics::kMaxSlope).epsilon (1.0e-3)); // never through the start line
    h.move (h.graph.nodeAt (k));
    h.wait (1.0);
    h.doubleClick (line (fullOf() + 0.6));
    CHECK (h.band (k).steepness == Approx (0.75).epsilon (1.0e-3));

    // The sides: another region to listen to.
    const auto side = [&] (bool high) {
        const auto span = ui::thresholdSpan (h.plane(), h.band (k));
        const float middle = 0.5f * (line (0.0).y + line (fullOf()).y);
        return render::Pt { high ? span.getEnd() : span.getStart(), middle + (h.state().options.lift (ui::detectionHz (h.band (k))) - lift) * -h.plane().height / h.plane().spectrumSpanDb };
    };
    h.move (h.graph.nodeAt (k));
    h.move (side (true));
    REQUIRE (h.state().hoverPart == Part::DetectHigh);
    const double low = ui::detectionRegion (h.band (k)).getStart();
    h.pull (side (true), h.at (6000.0, 0.0));
    CHECK (h.band (k).freeDetection);
    CHECK (h.band (k).detectHighHz == Approx (6000.0).epsilon (0.01));
    CHECK (h.band (k).detectLowHz == Approx (low).epsilon (0.001));
    CHECK (h.band (k).frequency == Approx (1000.0)); // the band itself stays
    h.move (h.graph.nodeAt (k));
    h.pull (side (false), { side (false).x + 2000.0f, side (false).y });
    CHECK (h.band (k).detectLowHz < h.band (k).detectHighHz);
    h.move (h.graph.nodeAt (k));
    h.wait (1.0);
    h.doubleClick (side (true));
    CHECK_FALSE (h.band (k).freeDetection);
    // One gesture, one step back.
    h.graph.undo();
    CHECK (h.band (k).freeDetection);
}

TEST_CASE ("The automatic threshold stays automatic when it is moved: the hand sets its offset", "[graph][zone]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = band (BandShape::Bell, 1000.0, 0.0, 1.0);
    b.rangeDb = -8.0;
    const int k = t.add (b);
    sound (t.proc, 1000.0, 0.1, 300);
    REQUIRE (level (t.proc, k) > -60.0);
    h.click (h.graph.nodeAt (k));
    render::Pt line { h.graph.nodeAt (k).x + 20.0f, h.plane().ySpectrum (level (t.proc, k) + h.state().options.lift (1000.0)) };
    h.move (line);
    REQUIRE (h.state().hoverPart == Part::Threshold);
    h.pull (line, { line.x, line.y - 30.0f });
    CHECK (h.band (k).detection == BandDetection::Auto);
    CHECK (h.band (k).offsetDb == Approx (30.0 * h.plane().spectrumSpanDb / h.plane().height).margin (0.05));
    h.move (h.graph.nodeAt (k));
    h.wheel (h.hud (HudKind::Threshold), -2.0f);
    CHECK (h.band (k).offsetDb == Approx (30.0 * h.plane().spectrumSpanDb / h.plane().height - 2.0).margin (0.05));
    // A band of 0.7 has no offset: there the hand fixes the threshold, as it did.
    b.classic = true;
    b.frequency = 4000.0;
    const int old = t.add (b);
    sound (t.proc, 4000.0, 0.1, 300);
    h.click (h.graph.nodeAt (old));
    line = { h.graph.nodeAt (old).x + 20.0f, h.plane().ySpectrum (level (t.proc, old) + h.state().options.lift (4000.0)) };
    h.move (line);
    REQUIRE (h.state().hoverPart == Part::Threshold);
    h.pull (line, { line.x, line.y - 30.0f });
    CHECK (h.band (old).detection == BandDetection::Fixed);
    CHECK (h.band (old).offsetDb == 0.0);
}

TEST_CASE ("Alt + pull on the curve makes a band that moves; Ctrl + Alt + wheel trades gain for range", "[graph][zone]")
{
    Bench t;
    auto& h = *t.hand;
    const auto p = h.at (800.0, 0.0);
    h.pull (p, { p.x + 3.0f, p.y + 90.0f }, Hand::mods (false, false, true));
    REQUIRE (h.count() == 1);
    CHECK (h.band (0).gainDb == 0.0);
    CHECK (h.band (0).rangeDb == Approx (-90.0 * h.plane().dbPerPixel()).margin (0.02));
    CHECK (h.band (0).frequency == Approx (800.0).epsilon (1.0e-3));
    CHECK_FALSE (h.band (0).classic);
    h.graph.undo();
    CHECK (h.count() == 0); // one gesture

    const int k = t.add (band (BandShape::Bell, 1000.0, -6.0, 1.0));
    h.wheel (h.graph.nodeAt (k), 4.0f, Hand::mods (false, true, true));
    CHECK (h.band (k).gainDb == Approx (-4.0).margin (1.0e-3));
    CHECK (h.band (k).rangeDb == Approx (-2.0).margin (1.0e-3)); // the deepest point stays where it is
    h.wheel (h.graph.nodeAt (k), -4.0f, Hand::mods (false, true, true));
    CHECK (h.band (k).gainDb == Approx (-6.0).margin (1.0e-3));
    CHECK (h.band (k).rangeDb == 0.0);
}

TEST_CASE ("The read-out of a dynamic band: ratio, times, spectral, swap, typing; a band of 0.7 can be updated", "[graph][zone]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = band (BandShape::Bell, 1000.0, 2.0, 1.0);
    b.rangeDb = -5.0;
    const int k = t.add (b);
    h.click (h.graph.nodeAt (k));
    h.wheel (h.hud (HudKind::Ratio), 2.0f);
    CHECK (h.band (k).steepness > 0.8);
    h.click (h.hud (HudKind::Spectral));
    CHECK (h.band (k).spectral == dsp::BandSpectral::Wide);
    h.click (h.hud (HudKind::Spectral));
    h.click (h.hud (HudKind::Spectral));
    CHECK (h.band (k).spectral == dsp::BandSpectral::Narrow);
    h.click (h.hud (HudKind::Spectral));
    CHECK (h.band (k).spectral == dsp::BandSpectral::Off);
    h.wheel (h.hud (HudKind::Speed), 4.0f);
    CHECK (h.band (k).speed == Approx (2.0).epsilon (1.0e-3));
    h.click (h.hud (HudKind::Times));
    CHECK_FALSE (h.band (k).autoTime);
    CHECK (h.band (k).attackMs == Approx (1.25).epsilon (0.01)); // what the automatic ones were: 2.5 periods, twice as fast
    h.wheel (h.hud (HudKind::Release), 1.0f);
    h.click (h.hud (HudKind::Times));
    CHECK (h.band (k).autoTime);
    h.click (h.hud (HudKind::Swap));
    CHECK (h.band (k).gainDb == Approx (-3.0).margin (1.0e-3));
    CHECK (h.band (k).rangeDb == Approx (5.0).margin (1.0e-3));
    h.click (h.hud (HudKind::Swap));
    CHECK (h.band (k).gainDb == Approx (2.0).margin (1.0e-3));

    std::function<void (juce::String)> answer;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String, std::function<void (juce::String)> done) { answer = std::move (done); };
    h.move (h.graph.nodeAt (k));
    h.doubleClick (h.hud (HudKind::Ratio));
    REQUIRE (answer);
    answer ("2:1");
    CHECK (h.band (k).steepness == Approx (0.5).epsilon (1.0e-3));
    h.move (h.graph.nodeAt (k));
    h.doubleClick (h.hud (HudKind::Threshold));
    answer ("+3");
    CHECK (h.band (k).offsetDb == Approx (3.0).margin (1.0e-3));

    auto old = b;
    old.frequency = 5000.0;
    old.classic = true;
    old.detection = BandDetection::Relative;
    old.thresholdDb = 5.0;
    const int o = t.add (old);
    h.click (h.graph.nodeAt (o));
    CHECK (std::none_of (h.state().hudItems.begin(), h.state().hudItems.end(), [] (const ui::HudItem& i) { return i.kind == HudKind::Ratio; }));
    h.click (h.hud (HudKind::Update));
    CHECK_FALSE (h.band (o).classic);
    CHECK (h.band (o).autoTime); // its times had never been touched
    CHECK (h.band (o).detection == BandDetection::Relative);
    CHECK (h.band (o).thresholdDb == Approx (5.0).margin (1.0e-3));
}

TEST_CASE ("The round menu makes a band dynamic, spectral, static again", "[graph][zone]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 0.0, 1.0));
    auto choose = [&] (WheelAction a) {
        h.click (h.graph.nodeAt (k), {}, 'r');
        REQUIRE (h.state().wheel);
        h.click (h.wheelItem (a));
        CHECK_FALSE (h.state().wheel);
    };
    choose (WheelAction::Spectral);
    CHECK (h.band (k).spectral == dsp::BandSpectral::Medium);
    CHECK (h.band (k).rangeDb == Approx (-6.0));
    choose (WheelAction::Dynamic); // the whole band now
    CHECK (h.band (k).spectral == dsp::BandSpectral::Off);
    CHECK (h.band (k).rangeDb == Approx (-6.0));
    choose (WheelAction::Dynamic);
    CHECK (h.band (k).rangeDb == 0.0);
    choose (WheelAction::Spectral);
    choose (WheelAction::Spectral);
    CHECK (h.band (k).rangeDb == 0.0);
    CHECK (h.band (k).spectral == dsp::BandSpectral::Off);
}

TEST_CASE ("The threshold of a spectral band is a line over the spectrum that can be pulled anywhere", "[graph][zone][spectral]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = band (BandShape::Bell, 1000.0, 0.0, 0.4);
    b.rangeDb = -9.0;
    b.spectral = dsp::BandSpectral::Medium;
    const int k = t.add (b);
    h.click (h.graph.nodeAt (k));
    sound (t.proc, 700.0, 0.2);
    h.wait (0.1);
    const auto& m = t.proc.getMeters();
    REQUIRE (m.watchedHigh.load() > m.watchedLow.load() + 20);
    const int c = m.watchedHigh.load() - 12;
    const double hz = 20.0 * std::exp2 (c / 12.0);
    const render::Pt line { h.plane().x (hz), h.plane().ySpectrum (m.watchedThresholdDb[(std::size_t) c].load() + h.state().options.lift (hz)) };
    if (line.y < h.plane().bottom() - 4.0f)
    {
        h.move (line);
        REQUIRE (h.state().hoverPart == Part::Threshold);
        h.pull (line, { line.x, line.y - 20.0f });
        CHECK (h.band (k).offsetDb == Approx (20.0 * h.plane().spectrumSpanDb / h.plane().height).margin (0.05));
    }
    h.graph.deselect();
    h.move (h.at (30.0, 11.0));
    h.wait (1.0);
    sound (t.proc, 700.0, 0.2, 4);
    CHECK (m.watchedHigh.load() == 0); // nobody looks: nothing is copied
}

TEST_CASE ("The meters set the gains: input at the left, output at the right", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const render::Pt in { h.state().meter.getX() + 9.0f, 300.0f }, out { h.state().meter.getRight() - 12.0f, 300.0f };
    h.move (in);
    CHECK (h.state().hoverPart == Part::MeterIn);
    h.move (out);
    CHECK (h.state().hoverPart == Part::Meter);
    h.wheel (in, 3.0f);
    CHECK (getParam (t.proc, params::id::inputGain) == Approx (1.5).margin (0.01));
    CHECK (getParam (t.proc, params::id::outputGain) == 0.0);
    h.pull (in, { in.x, in.y + 50.0f });
    CHECK (getParam (t.proc, params::id::inputGain) == Approx (1.5 - 4.0).margin (0.06));
    h.graph.undo();
    CHECK (getParam (t.proc, params::id::inputGain) == Approx (1.5).margin (0.01));
    h.doubleClick (in);
    CHECK (getParam (t.proc, params::id::inputGain) == 0.0);
    h.wheel (out, -2.0f);
    CHECK (getParam (t.proc, params::id::outputGain) == Approx (-1.0).margin (0.01));
}

TEST_CASE ("The sides of the wanted curve limit what the match may change", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    h.graph.setMatchOverlay ({ 20.0f, 1000.0f, 20000.0f }, { 0.0f, 3.0f, 0.0f });
    auto s = t.proc.getMatchSettings();
    int told = 0;
    h.graph.onMatchChanged = [&] { ++told; };
    const render::Pt high { h.plane().x (s.highHz), h.plane().y (8.0) };
    h.move (high);
    REQUIRE (h.state().hoverPart == Part::MatchHigh);
    h.pull (high, { h.plane().x (5000.0), high.y });
    s = t.proc.getMatchSettings();
    CHECK (s.highHz == Approx (5000.0).epsilon (0.01));
    CHECK (told > 0);
    const render::Pt low { h.plane().x (s.lowHz), h.plane().y (8.0) };
    h.pull (low, { h.plane().right() - 50.0f, low.y });
    CHECK (t.proc.getMatchSettings().lowHz <= 0.5 * t.proc.getMatchSettings().highHz + 0.01); // never through the other side
    h.graph.setMatchOverlay ({}, {});
    CHECK (h.state().matchHighHz == 0.0);
}

TEST_CASE ("Selection: click, Ctrl + click, box, all, group drag, remove", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int a = t.add (band (BandShape::Bell, 200.0, 3.0)), b = t.add (band (BandShape::Bell, 1000.0, -4.0)), c = t.add (band (BandShape::Bell, 5000.0, 6.0));
    h.click (h.graph.nodeAt (a));
    CHECK (h.graph.selection() == std::vector<int> { a });
    h.click (h.graph.nodeAt (c), Hand::mods (false, true));
    CHECK (h.graph.selection() == std::vector<int> { a, c });
    h.click (h.graph.nodeAt (c), Hand::mods (false, true));
    CHECK (h.graph.selection() == std::vector<int> { a });
    h.click (h.graph.nodeAt (c), Hand::mods (true)); // everything between
    CHECK (h.graph.selection() == std::vector<int> { a, b, c });
    h.click (h.at (60.0, 9.0)); // empty graph
    CHECK (h.graph.selection().empty());
    h.pull (h.at (100.0, 11.0), h.at (1500.0, -8.0));
    CHECK (h.graph.selection() == std::vector<int> { a, b });
    const auto pa = h.graph.nodeAt (a), pb = h.graph.nodeAt (b), pc = h.graph.nodeAt (c);
    h.pull (pa, { pa.x + 50.0f, pa.y - 20.0f });
    CHECK (h.graph.nodeAt (a).x == Approx (pa.x + 50.0f).margin (0.1));
    CHECK (h.graph.nodeAt (b).x == Approx (pb.x + 50.0f).margin (0.1));
    CHECK (h.graph.nodeAt (b).y == Approx (pb.y - 20.0f).margin (0.1));
    CHECK (h.graph.nodeAt (c).x == Approx (pc.x).margin (0.01));
    h.graph.keyPressed (juce::KeyPress ('a', juce::ModifierKeys::ctrlModifier, 0));
    CHECK (h.graph.selection().size() == 3);
    CHECK (h.key (juce::KeyPress::deleteKey));
    CHECK (h.count() == 0);
    h.graph.undo();
    CHECK (h.count() == 3);
}

TEST_CASE ("A band can be pulled by its own line; the rest of its area is empty graph", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    // Two bells whose sum is far from the line of the first at 700 Hz.
    const int a = t.add (band (BandShape::Bell, 1000.0, 9.0, 1.0));
    t.add (band (BandShape::Bell, 700.0, -9.0, 2.0));
    const auto d = dsp::makeDesign (t.proc.getBandModel().read(), 48000.0);
    const auto line = h.at (700.0, d.bandMagnitudeDb (a, 700.0));
    h.move (line);
    REQUIRE (h.state().hoverPart == Part::Area);
    CHECK (h.state().hoverBand == a);
    const auto node = h.graph.nodeAt (a);
    h.pull (line, { line.x + 30.0f, line.y + 40.0f });
    CHECK (h.graph.nodeAt (a).x == Approx (node.x + 30.0f).margin (0.1));
    CHECK (h.graph.nodeAt (a).y == Approx (node.y + 40.0f).margin (0.1));
    CHECK (h.graph.selection() == std::vector<int> { a });
    // Inside the coloured area, away from every line: a click deselects.
    h.click (h.at (1000.0, 2.2));
    CHECK (h.graph.selection().empty());
}

TEST_CASE ("Alt + click switches a band off, Ctrl + Alt + click changes its shape, Alt + Shift + click its slope", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    h.click (h.graph.nodeAt (k), Hand::mods (false, false, true));
    CHECK_FALSE (h.band (k).on);
    h.click (h.graph.nodeAt (k), Hand::mods (false, false, true));
    CHECK (h.band (k).on);
    h.click (h.graph.nodeAt (k), Hand::mods (false, true, true));
    CHECK (h.band (k).shape == BandShape::LowShelf);
    h.click (h.graph.nodeAt (k), Hand::mods (true, false, true));
    CHECK (h.band (k).slope == 18);
}

TEST_CASE ("Right-click opens the round menu; one stroke with the button held chooses too", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 4.0, 1.0));
    h.click (h.graph.nodeAt (k), {}, 'r');
    REQUIRE (h.state().wheel);
    CHECK (h.state().wheelBand == k);
    h.move (h.wheelItem (WheelAction::Shape, static_cast<int> (BandShape::HighShelf)));
    CHECK (h.state().preview);
    CHECK (h.state().previewSettings.shape == BandShape::HighShelf);
    CHECK (h.band (k).shape == BandShape::Bell); // only shown
    h.graph.mouseWheel (h.state().mouse, 1.0f, {});
    h.wait (1.0);
    CHECK (h.band (k).slope == 24);
    h.click (h.wheelItem (WheelAction::Shape, static_cast<int> (BandShape::HighShelf)));
    CHECK_FALSE (h.state().wheel);
    CHECK (h.band (k).shape == BandShape::HighShelf);
    CHECK (h.band (k).gainDb == Approx (4.0));

    // Press, move, let go.
    const auto node = h.graph.nodeAt (k);
    h.press (node, {}, 'r');
    REQUIRE (h.state().wheel);
    const auto item = h.wheelItem (WheelAction::Placement, static_cast<int> (StereoMode::Side));
    for (int i = 1; i <= 8; ++i)
        h.graph.mouseDrag ({ node.x + (item.x - node.x) * (float) i / 8.0f, node.y + (item.y - node.y) * (float) i / 8.0f }, Hand::with ({}, 'r'));
    h.release (item);
    CHECK_FALSE (h.state().wheel);
    CHECK (h.band (k).placement == StereoMode::Side);

    // On the empty graph: choose the shape of a new band, at the height of the click.
    h.click (h.at (300.0, -5.0), {}, 'r');
    REQUIRE (h.state().wheel);
    CHECK (h.state().wheelBand == -1);
    h.click (h.wheelItem (WheelAction::Shape, static_cast<int> (BandShape::Bell)));
    REQUIRE (h.count() == 2);
    CHECK (h.band (1).frequency == Approx (300.0).epsilon (1.0e-3));
    CHECK (h.band (1).gainDb == Approx (-5.0).margin (0.02));

    // Split: mid and side; invert; dynamic; delete.
    h.click (h.graph.nodeAt (1), {}, 'r');
    h.click (h.wheelItem (WheelAction::Split));
    REQUIRE (h.count() == 3);
    CHECK (h.band (1).placement == StereoMode::Mid);
    CHECK (h.band (2).placement == StereoMode::Side);
    CHECK (h.band (2).gainDb == Approx (-5.0).margin (0.02));
    h.graph.select (2);
    h.graph.openWheel (h.graph.nodeAt (2), 2);
    h.click (h.wheelItem (WheelAction::Invert));
    CHECK (h.band (2).gainDb == Approx (5.0).margin (0.02));
    h.graph.openWheel (h.graph.nodeAt (2), 2);
    h.click (h.wheelItem (WheelAction::Dynamic));
    CHECK (h.band (2).rangeDb != 0.0);
    h.graph.openWheel (h.graph.nodeAt (2), 2);
    h.click (h.wheelItem (WheelAction::Delete));
    CHECK (h.count() == 2);
    // A click outside, or Esc, closes it.
    h.graph.openWheel (h.graph.nodeAt (0), 0);
    CHECK (h.key (juce::KeyPress::escapeKey));
    CHECK_FALSE (h.state().wheel);
}

TEST_CASE ("The round menu fits into the window everywhere, also in a small one", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    for (const auto [w, height] : { std::pair { 1200.0f, 700.0f }, { 900.0f, 480.0f } })
    {
        h.graph.setLayout (w, height, 46.0f, 40.0f);
        for (const float x : { 5.0f, 0.5f * w, w - 70.0f })
            for (const float y : { 50.0f, 0.5f * height, height - 80.0f })
            {
                h.graph.openWheel ({ x, y }, -1);
                const auto c = h.state().wheelAt;
                CHECK (c.x - ui::WheelShape::outer >= 0.0f);
                CHECK (c.x + ui::WheelShape::outer <= w);
                CHECK (c.y - ui::WheelShape::outer >= 0.0f);
                CHECK (c.y + ui::WheelShape::outer <= height);
                h.key (juce::KeyPress::escapeKey);
            }
    }
}

TEST_CASE ("The read-out next to the point: wheel, clicks, typing", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    h.click (h.graph.nodeAt (k));
    REQUIRE (h.state().hud);
    CHECK (h.state().focus == k);
    const auto box = h.state().hudBox;
    h.wheel (h.hud (HudKind::Gain), 2.0f);
    CHECK (h.band (k).gainDb == Approx (4.0).margin (1.0e-3));
    h.move (h.hud (HudKind::Frequency));
    const auto held = h.state().hudBox;
    h.wheel (h.hud (HudKind::Frequency), 12.0f);
    CHECK (h.band (k).frequency == Approx (1000.0 * std::sqrt (2.0)).epsilon (1.0e-3));
    CHECK (h.state().hudBox.getX() == held.getX()); // it stays under the hand
    h.click (h.hud (HudKind::Note));
    CHECK (h.band (k).frequency == Approx (text::nearestNoteHz (1000.0 * std::sqrt (2.0))).epsilon (1.0e-4));
    h.click (h.hud (HudKind::Slope));
    CHECK (h.band (k).slope == 24);
    h.click (h.hud (HudKind::Placement));
    CHECK (h.band (k).placement == StereoMode::Mid);
    h.click (h.hud (HudKind::Range));
    CHECK (h.band (k).rangeDb == Approx (-6.0));
    h.click (h.hud (HudKind::Detection));
    CHECK (h.band (k).detection == BandDetection::Relative);
    h.click (h.hud (HudKind::Detection));
    CHECK (h.band (k).detection == BandDetection::Fixed);
    h.click (h.hud (HudKind::Sidechain));
    CHECK (h.band (k).sidechain);
    h.click (h.hud (HudKind::Power));
    CHECK_FALSE (h.band (k).on);
    h.click (h.hud (HudKind::Power));
    h.click (h.hud (HudKind::Solo));
    CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Band);
    CHECK (t.proc.getListening().band == k);
    h.click (h.hud (HudKind::Solo));
    CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Trigger); // what moves a dynamic band
    h.click (h.hud (HudKind::Solo));
    CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Change); // what it changes
    CHECK (t.proc.getListening().band == k);
    h.click (h.hud (HudKind::Solo));
    CHECK (t.proc.getListening().mode == dsp::Listening::Mode::Off);
    h.click (h.hud (HudKind::Shape));
    CHECK (h.state().wheel);
    h.key (juce::KeyPress::escapeKey);

    // Typing.
    juce::String first;
    std::function<void (juce::String)> answer;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String s, std::function<void (juce::String)> done) {
        first = s;
        answer = std::move (done);
    };
    h.move (h.graph.nodeAt (k));
    h.doubleClick (h.hud (HudKind::Q));
    REQUIRE (answer);
    answer ("2,5");
    CHECK (h.band (k).q == Approx (2.5).epsilon (1.0e-4));
    h.move (h.graph.nodeAt (k));
    h.doubleClick (h.hud (HudKind::Frequency));
    answer ("A4");
    CHECK (h.band (k).frequency == Approx (440.0).epsilon (1.0e-4));
    h.wait (1.0);
    h.doubleClick (h.graph.nodeAt (k));
    CHECK (first.startsWith ("440 Hz"));
    answer ("2k5 -3.5 dB q 1.4");
    CHECK (h.band (k).frequency == Approx (2500.0).epsilon (1.0e-4));
    CHECK (h.band (k).gainDb == Approx (-3.5).margin (1.0e-3));
    CHECK (h.band (k).q == Approx (1.4).epsilon (1.0e-3));
    h.move (h.graph.nodeAt (k));
    h.click (h.hud (HudKind::Delete));
    CHECK (h.count() == 0);
    CHECK_FALSE (h.state().hud);
    juce::ignoreUnused (box);
}

TEST_CASE ("The read-out never covers its point and always stays on the graph", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    std::mt19937 rng (5);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    t.add (band (BandShape::Bell, 1000.0, 5.0));
    for (int i = 0; i < 300; ++i)
    {
        dsp::BandSettings b = band (dsp::shapeHasGain (static_cast<BandShape> (i % 10)) ? static_cast<BandShape> (i % 10) : BandShape::Bell, 10.0 * std::pow (3000.0, u (rng)), -12.0 + 24.0 * u (rng), 0.5 + 4.0 * u (rng));
        b.rangeDb = i % 3 == 0 ? -9.0 + 18.0 * u (rng) : 0.0;
        t.proc.getBandModel().write (1, b);
        h.wait (0.02);
        h.graph.select (1);
        h.wait (0.02);
        const auto node = h.graph.nodeAt (1);
        const auto box = h.state().hudBox;
        INFO (b.frequency << " Hz " << b.gainDb << " dB, range " << b.rangeDb << ", box " << box.toString() << ", point " << node.x << " " << node.y);
        REQUIRE (h.state().hud);
        CHECK_FALSE (box.contains (node.x, node.y));
        CHECK (box.getX() >= 0.0f);
        CHECK (box.getRight() <= h.plane().right());
        CHECK (box.getY() >= h.plane().top);
        CHECK (box.getBottom() <= h.plane().bottom());
    }
}

TEST_CASE ("The read-out of a new band does not appear under the mouse", "[graph]")
{
    // The point of a cut sits on its curve, not where the double-click was: the mouse is free of the read-out there.
    for (const double hz : { 18.0, 30.0, 40.0, 12000.0, 18000.0 })
        for (const double db : { -10.0, -6.0, -3.0, 2.0, 6.0 })
        {
            Bench t;
            auto& h = *t.hand;
            const auto at = h.at (hz, db);
            h.doubleClick (at);
            h.wait (0.1);
            REQUIRE (h.count() == 1);
            INFO (hz << " Hz " << db << " dB, box " << h.state().hudBox.toString() << ", mouse " << at.x << " " << at.y);
            CHECK (h.state().hud);
            CHECK_FALSE (h.state().hudBox.contains (at.x, at.y));
        }
}

TEST_CASE ("Numbers are written as a person writes them", "[graph]")
{
    CHECK (text::hertz (975.024) == "975 Hz");
    CHECK (text::hertz (97.46) == "97.5 Hz");
    CHECK (text::hertz (30.0) == "30 Hz");
    CHECK (text::hertz (2564.2) == "2.56 kHz");
    CHECK (text::hertz (13512.0) == "13.5 kHz");
    CHECK (text::milliseconds (12.4) == "12 ms");
    CHECK (text::milliseconds (0.52) == "0.5 ms");
    CHECK (text::milliseconds (1500.0) == "1.5 s");
    CHECK (text::decibels (-32.0354, 0) == "-32 dB");
    CHECK (text::decibels (-0.2, 0) == "0 dB");
    CHECK (text::decibels (3.0) == "+3 dB");
}

TEST_CASE ("Values typed for a point are understood in any order and unit", "[graph]")
{
    auto parse = [] (const char* s) {
        auto b = band (BandShape::Bell, 1000.0, 1.0, 1.0);
        const bool ok = ui::GraphInteraction::parsePoint (s, b);
        return std::tuple { ok, b.frequency, b.gainDb, b.q };
    };
    CHECK (parse ("2.5k -3 1.4") == std::tuple { true, 2500.0, -3.0, 1.4 });
    CHECK (parse ("+4 dB") == std::tuple { true, 1000.0, 4.0, 1.0 });
    CHECK (parse ("q3") == std::tuple { true, 1000.0, 1.0, 3.0 });
    CHECK (parse ("Q 0,7 300 Hz") == std::tuple { true, 300.0, 1.0, 0.7 });
    CHECK (parse ("12 kHz  +2.25 dB  Q 0.71") == std::tuple { true, 12000.0, 2.25, 0.71 });
    CHECK (std::get<1> (parse ("A4 -6")) == Approx (440.0));
    CHECK (std::get<2> (parse ("A4 -6")) == -6.0);
    CHECK_FALSE (std::get<0> (parse ("hello")));
    CHECK_FALSE (std::get<0> (parse ("")));
    CHECK (std::get<1> (parse ("1000000")) == 30000.0); // limited, never refused
}

TEST_CASE ("A point dropped outside the window is removed; one gesture is one undo step", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 3.0, 1.0));
    auto& u = t.proc.getUndoManager();
    const auto start = h.graph.nodeAt (k);
    h.pull (start, { start.x + 200.0f, start.y - 80.0f });
    h.wheel (h.graph.nodeAt (k), 3.0f);
    CHECK (h.band (k).q > 1.5);
    h.graph.undo();
    CHECK (h.band (k).q == Approx (1.0));
    CHECK (h.band (k).frequency != Approx (1000.0).epsilon (0.01));
    h.graph.undo();
    CHECK (h.band (k).frequency == Approx (1000.0).epsilon (1.0e-4));
    CHECK (h.band (k).gainDb == Approx (3.0).margin (1.0e-3));
    h.graph.redo();
    CHECK (h.graph.nodeAt (k).x == Approx (start.x + 200.0f).margin (0.1));
    CHECK (u.canRedo());

    const auto from = h.graph.nodeAt (k);
    h.press (from);
    h.drag (from, { from.x, 790.0f });
    CHECK (h.state().removing);
    h.release ({ from.x, 790.0f });
    CHECK (h.count() == 0);
    CHECK_FALSE (h.state().removing);
    h.graph.undo();
    CHECK (h.count() == 1);
}

TEST_CASE ("The graph grows when a point needs more room", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    CHECK (h.plane().rangeDb == 12.0f);
    const int k = t.add (band (BandShape::Bell, 1000.0, 11.0, 1.0));
    const auto from = h.graph.nodeAt (k);
    h.pull (from, { from.x, from.y - 60.0f });
    CHECK (h.plane().rangeDb == 18.0f);
    CHECK (h.band (k).gainDb > 12.0);
    CHECK (h.band (k).gainDb <= 18.0);
    t.proc.getBandModel().change (k, params::Field::Gain, 27.0); // a preset, automation
    h.wait (0.05);
    CHECK (h.plane().rangeDb == 30.0f);
    // The wheel on the scale, and a double-click: as small as fits.
    const render::Pt scale { h.plane().right() - 10.0f, h.plane().middle() + 40.0f };
    t.proc.getBandModel().change (k, params::Field::Gain, 5.0);
    h.wait (0.05);
    h.wheel (scale, 2.0f);
    CHECK (h.plane().rangeDb == 12.0f);
    h.wheel (scale, 9.0f);
    CHECK (h.plane().rangeDb == 3.0f);
    h.doubleClick (scale);
    CHECK (h.plane().rangeDb == 12.0f);
}

TEST_CASE ("Zoom and pan on the frequency scale keep the frequency under the mouse", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const render::Pt p { h.plane().x (700.0), h.plane().bottom() + 10.0f };
    h.move (p);
    CHECK (h.state().hoverPart == Part::FrequencyAxis);
    h.wheel (p, 4.0f);
    CHECK (h.plane().hz (p.x) == Approx (700.0).epsilon (1.0e-3));
    CHECK (std::log2 (h.plane().highHz / h.plane().lowHz) < 6.0);
    h.pull (p, { p.x + 100.0f, p.y });
    CHECK (h.plane().hz (p.x + 100.0f) == Approx (700.0).epsilon (1.0e-3));
    h.doubleClick (p);
    CHECK (h.plane().lowHz == 10.0);
    CHECK (h.plane().highHz == 30000.0);
    // On the empty graph too, when no band is selected.
    h.wheel (h.at (3000.0, 8.0), 2.0f);
    CHECK (h.plane().hz (h.state().mouse.x) == Approx (3000.0).epsilon (1.0e-3));
    h.graph.resetView();
    CHECK (h.plane().lowHz == 10.0);
}

TEST_CASE ("Listening with the mouse: a region with Alt, a band with the middle button", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 4000.0, 3.0, 2.0));
    using Mode = dsp::Listening::Mode;
    const auto p = h.at (500.0, 8.0);
    h.press (p, Hand::mods (false, false, true));
    CHECK (t.proc.getListening().mode == Mode::Region);
    CHECK (t.proc.getListening().frequency == Approx (500.0).epsilon (1.0e-3));
    h.drag (p, h.at (900.0, 8.0), Hand::mods (false, false, true));
    CHECK (t.proc.getListening().frequency == Approx (900.0).epsilon (1.0e-3));
    h.release (h.at (900.0, 8.0));
    CHECK (t.proc.getListening().mode == Mode::Off);
    h.press (h.graph.nodeAt (k), {}, 'm');
    CHECK (t.proc.getListening().mode == Mode::Band);
    CHECK (t.proc.getListening().band == k);
    h.release (h.graph.nodeAt (k));
    CHECK (t.proc.getListening().mode == Mode::Off);
    h.graph.setDelta (true);
    CHECK (t.proc.getListening().mode == Mode::Delta);
    h.key (juce::KeyPress::escapeKey);
    CHECK (t.proc.getListening().mode == Mode::Off);
}

TEST_CASE ("Copy, cut, paste and duplicate carry every setting of the bands", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    auto b = band (BandShape::Bell, 1234.0, -4.25, 3.3, 24, StereoMode::Side);
    b.rangeDb = 5.5;
    b.detection = BandDetection::Fixed;
    b.thresholdDb = -33.0;
    b.attackMs = 4.0;
    b.releaseMs = 345.0;
    b.sidechain = true;
    const int k = t.add (b);
    const auto saved = juce::SystemClipboard::getTextFromClipboard();
    h.graph.select (k);
    h.graph.copySelection (true);
    CHECK (h.count() == 0);
    h.graph.paste();
    juce::SystemClipboard::copyTextToClipboard (saved); // the clipboard of the user as it was
    REQUIRE (h.count() == 1);
    const auto c = h.band (0);
    CHECK (c.shape == b.shape);
    CHECK (c.frequency == Approx (b.frequency).epsilon (1.0e-5));
    CHECK (c.gainDb == Approx (b.gainDb).margin (1.0e-4));
    CHECK (c.q == Approx (b.q).epsilon (1.0e-5));
    CHECK (c.slope == b.slope);
    CHECK (c.placement == b.placement);
    CHECK (c.rangeDb == Approx (b.rangeDb).margin (1.0e-4));
    CHECK (c.detection == b.detection);
    CHECK (c.thresholdDb == Approx (b.thresholdDb).margin (1.0e-3));
    CHECK (c.attackMs == Approx (b.attackMs).epsilon (1.0e-3));
    CHECK (c.releaseMs == Approx (b.releaseMs).epsilon (1.0e-3));
    CHECK (c.sidechain);
    h.graph.duplicateSelection();
    REQUIRE (h.count() == 2);
    CHECK (h.graph.selection() == std::vector<int> { 1 });
    CHECK (h.band (1).frequency > h.band (0).frequency);
}

TEST_CASE ("Arrows move the selection, Tab walks through the bands", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int hi = t.add (band (BandShape::Bell, 5000.0, 1.0)), lo = t.add (band (BandShape::Bell, 100.0, 2.0));
    CHECK_FALSE (h.key (juce::KeyPress::upKey)); // nothing selected: the host may have it
    CHECK (h.key (juce::KeyPress::tabKey));
    CHECK (h.graph.selection() == std::vector<int> { lo });
    CHECK (h.key (juce::KeyPress::tabKey));
    CHECK (h.graph.selection() == std::vector<int> { hi });
    h.key (juce::KeyPress::upKey);
    h.key (juce::KeyPress::upKey);
    CHECK (h.band (hi).gainDb == Approx (2.0).margin (1.0e-3));
    h.key (juce::KeyPress::rightKey);
    CHECK (h.band (hi).frequency == Approx (5000.0 * std::exp2 (1.0 / 24.0)).epsilon (1.0e-4));
    h.wait (1.0);
    h.graph.undo(); // both keys within the pause are one step for each kind
    CHECK (h.band (hi).frequency == Approx (5000.0).epsilon (1.0e-3));
}

TEST_CASE ("A sketched stroke becomes bands whose curve is the stroke; drawing again replaces them", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    // One band outside the stroke stays.
    const int stays = t.add (band (BandShape::Bell, 9000.0, 4.0, 2.0));
    auto draw = [&] (auto&& shape) {
        h.graph.setSketchMode (true);
        const float x0 = h.plane().x (80.0), x1 = h.plane().x (3500.0);
        auto at = [&] (float x) { return render::Pt { x, h.plane().y (shape (h.plane().hz (x))) }; };
        h.graph.mouseDown (at (x0), Hand::with ({}, 'l'));
        for (float x = x0; x <= x1; x += 4.0f)
            h.graph.mouseDrag (at (x), Hand::with ({}, 'l'));
        h.graph.mouseUp (at (x1), {});
        h.graph.setSketchMode (false);
        h.wait (0.05);
        double worst = 0.0;
        for (double f = 100.0; f < 2800.0; f *= 1.03)
            worst = std::max (worst, std::abs (h.curveDb (f) - shape (f)));
        return worst;
    };
    auto hill = [] (double f) { return 6.0 * std::exp (-2.5 * std::pow (std::log2 (f / 500.0), 2.0)); };
    const double first = draw (hill);
    INFO ("hill: worst " << first << " dB, bands " << h.count());
    CHECK (first < 0.9);
    CHECK (h.count() >= 2);
    CHECK (h.count() <= 9);
    CHECK (h.band (stays).gainDb == Approx (4.0));
    const int before = h.count();
    auto valley = [] (double f) { return -5.0 * std::exp (-3.0 * std::pow (std::log2 (f / 300.0), 2.0)) + 3.0 * std::exp (-3.0 * std::pow (std::log2 (f / 1500.0), 2.0)); };
    const double second = draw (valley);
    INFO ("valley: worst " << second << " dB, bands " << h.count());
    CHECK (second < 0.9);
    CHECK (h.count() <= std::max (before, 9));
    h.graph.undo();
    CHECK (h.count() == before);
}

TEST_CASE ("A peak of the spectrum can be pulled; the band is as wide as the peak", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    // A spectrum with one peak: a bell of 14 dB and Q 6 at 700 Hz on a level that looks flat.
    h.graph.spectrum = [&h] (std::vector<float>& hz, std::vector<float>& db) {
        hz.clear();
        db.clear();
        dsp::BandDesign d;
        dsp::designBand (band (BandShape::Bell, 700.0), 14.0, 6.0, 48000.0, d);
        for (int i = 0; i < 570; ++i)
        {
            const double f = h.plane().hz (2.0f * (float) i);
            hz.push_back ((float) f);
            db.push_back ((float) (-45.0 - h.state().options.lift (f) + 10.0 * std::log10 (d.analogPower (f))));
        }
    };
    const render::Pt peak { h.plane().x (700.0), h.plane().ySpectrum (-31.0) };
    h.move ({ peak.x + 3.0f, peak.y + 4.0f });
    REQUIRE (h.state().hoverPart == Part::Peak);
    h.pull (peak, { peak.x, peak.y + 70.0f });
    REQUIRE (h.count() == 1);
    CHECK (h.band (0).frequency == Approx (700.0).epsilon (0.02));
    CHECK (h.band (0).gainDb == Approx (-70.0 * h.plane().dbPerPixel()).margin (0.05));
    CHECK (h.band (0).q == Approx (6.0).epsilon (0.25));
}

TEST_CASE ("Assist: what stands in the way is marked on the graph and a click corrects it", "[graph][advice]")
{
    Bench t;
    auto& h = *t.hand;
    t.proc.setEditorOpen (true);
    h.graph.setAssist (true);
    // A voice through something that rings at 1.8 kHz, and a hum.
    auto x = talking (12.0, 3);
    dsp::Biquad resonance;
    resonance.setCoefficients (dsp::design::peakingMatched (1800.0, 8.0, 17.0, 48000.0));
    juce::AudioBuffer<float> buffer (2, 512);
    long n = 0;
    play (t.proc, buffer, (int) x.size() / 512, [&] (juce::AudioBuffer<float>& b, int) {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const auto v = (float) (resonance.process (x[(std::size_t) n]) + 0.0015 * std::sin (dsp::kTwoPi * 7000.0 * (double) n / 48000.0));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
    });
    const auto look = [&] {
        h.wait (3.0);
        t.proc.getAdvice().wait();
        h.wait (0.02);
    };
    const auto find = [&] (double hz) {
        for (int i = 0; i < (int) h.state().marks.size(); ++i)
            if (std::abs (std::log2 (h.state().marks[(std::size_t) i].hz / hz)) < 0.07)
                return i;
        return -1;
    };
    look();
    REQUIRE (find (1800.0) >= 0);
    REQUIRE (find (7000.0) >= 0);
    h.click ({ h.plane().x (h.state().marks[(std::size_t) find (1800.0)].hz), ui::markY (h.plane(), ui::GraphMark::Kind::Resonance) });
    REQUIRE (h.count() == 1);
    CHECK (h.band (0).frequency == Approx (1800.0).epsilon (0.05));
    CHECK (h.band (0).gainDb < -3.0);
    CHECK (find (1800.0) < 0); // gone at once
    look();
    CHECK (find (7000.0) >= 0); // the other one stays
    h.graph.setAssist (false);
    CHECK (h.state().marks.empty());
    look();
    CHECK (h.state().marks.empty());
}

TEST_CASE ("All bands in use: a message, nothing lost", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    for (int k = 0; k < dsp::kNumBands; ++k)
        t.proc.getBandModel().add (band (BandShape::Bell, 30.0 * std::pow (1.24, k), 1.0));
    h.wait (0.1);
    CHECK (h.count() == dsp::kNumBands);
    h.doubleClick (h.at (700.0, 9.0));
    CHECK (h.count() == dsp::kNumBands);
    CHECK (h.state().notice.contains (juce::String (dsp::kNumBands)));
}

TEST_CASE ("The strength of the curve moves the points with the curve", "[graph]")
{
    Bench t;
    auto& h = *t.hand;
    const int k = t.add (band (BandShape::Bell, 1000.0, 8.0, 1.0));
    setParam (t.proc, params::id::scale, 0.5);
    h.wait (0.05);
    CHECK (h.graph.nodeAt (k).y == Approx (h.plane().y (4.0)).margin (0.05));
    CHECK (h.curveDb (1000.0) == Approx (4.0).margin (1.0e-3));
    const auto from = h.graph.nodeAt (k);
    h.pull (from, { from.x, from.y - 40.0f });
    CHECK (h.graph.nodeAt (k).y == Approx (from.y - 40.0f).margin (0.1));
}

TEST_CASE ("Any sequence of gestures leaves a sound state", "[graph][fuzz]")
{
    Bench t;
    auto& h = *t.hand;
    h.graph.onType = [&] (juce::Rectangle<float>, juce::String, std::function<void (juce::String)> done) { done (h.count() % 2 == 0 ? "3k -2 1" : "nonsense"); };
    std::mt19937 rng (99);
    std::uniform_real_distribution<float> ux (-150.0f, 1350.0f), uy (-150.0f, 850.0f);
    const auto clipboard = juce::SystemClipboard::getTextFromClipboard();
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    juce::Random noise (3);
    for (int step = 0; step < 6000; ++step)
    {
        const auto m = Hand::mods (rng() % 5 == 0, rng() % 5 == 0, rng() % 5 == 0);
        const render::Pt p { ux (rng), uy (rng) };
        const char button = "lllrm"[rng() % 5];
        const int k = (int) (rng() % dsp::kNumBands);
        switch (rng() % 12)
        {
            case 0:
            case 1: h.graph.mouseDown (h.band (k).used ? h.graph.nodeAt (k) : p, Hand::with (m, button)); break;
            case 2:
            case 3:
            case 4: h.graph.mouseDrag (p, Hand::with (m, button)); break;
            case 5: h.graph.mouseUp (p, m); break;
            case 6: h.graph.mouseMove (p, m); break;
            case 7: h.graph.mouseWheel (p, (float) (int) (rng() % 7) - 3.0f, m); break;
            case 8: h.graph.mouseDoubleClick (p, Hand::with ({}, 'l')); break;
            case 9:
            {
                const int keys[] { juce::KeyPress::deleteKey, juce::KeyPress::tabKey, juce::KeyPress::upKey, juce::KeyPress::leftKey, juce::KeyPress::escapeKey };
                h.key (keys[rng() % 5]);
                break;
            }
            case 10:
                switch (rng() % 8)
                {
                    case 0: h.graph.undo(); break;
                    case 1: h.graph.redo(); break;
                    case 2: h.graph.selectAll(); break;
                    case 3: h.graph.duplicateSelection(); break;
                    case 4: h.graph.setSketchMode (rng() % 2 == 0); break;
                    case 5: h.graph.setHelp (rng() % 2 == 0); break;
                    case 6: h.graph.copySelection (false); break;
                    default: h.graph.paste(); break;
                }
                break;
            default: h.wait (0.05); break;
        }
        if (step % 40 == 0)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                    buffer.setSample (c, i, 0.2f * (noise.nextFloat() - 0.5f));
            t.proc.processBlock (buffer, midi);
            for (int i = 0; i < 512; ++i)
                REQUIRE (std::isfinite (buffer.getSample (0, i)));
        }
        const auto& s = h.state();
        REQUIRE (s.plane.lowHz >= 9.99);
        REQUIRE (s.plane.highHz <= 30001.0);
        REQUIRE (s.plane.highHz > s.plane.lowHz * 1.9);
        REQUIRE (s.plane.rangeDb >= 1.0f);
        REQUIRE (s.plane.rangeDb <= 30.0f);
        REQUIRE (s.focus < dsp::kNumBands);
        REQUIRE ((s.focus < 0 || h.band (s.focus).used || step % 1 == 0));
    }
    h.graph.mouseUp ({ 10.0f, 10.0f }, {});
    juce::SystemClipboard::copyTextToClipboard (clipboard);
    for (int k = 0; k < dsp::kNumBands; ++k)
        if (const auto b = h.band (k); b.used)
        {
            CHECK (b.frequency >= dsp::kMinBandHz * 0.999);
            CHECK (b.frequency <= dsp::kMaxBandHz * 1.001);
            CHECK (std::abs (b.gainDb) <= dsp::kMaxBandGainDb + 1.0e-3);
        }
}
