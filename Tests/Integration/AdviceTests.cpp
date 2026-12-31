// The advice in the plug-in: what is remembered, what is heard while something is proposed, what stays of it.

#include "Support/PluginTestTools.h"

#include "Render/SoftwareRenderer.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandShape;
using ui::GraphOffer;
using ui::Part;

namespace
{
struct Studio
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    std::unique_ptr<Hand> hand;
    juce::AudioBuffer<float> buffer { 2, 512 };

    explicit Studio (bool open = true)
    {
        prepare (proc);
        proc.setEditorOpen (open);
        hand = std::make_unique<Hand> (proc);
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
    void finishJob()
    {
        proc.getAdvice().wait();
        hand->wait (0.02);
    }
    [[nodiscard]] render::Pt button (GraphOffer::Action a) const
    {
        for (const auto& b : hand->state().offer.buttons)
            if (b.action == a)
                return { b.box.getCentreX(), b.box.getCentreY() };
        FAIL ("the card has no such button");
        return {};
    }
    [[nodiscard]] bool has (GraphOffer::Action a) const
    {
        const auto& v = hand->state().offer.buttons;
        return std::any_of (v.begin(), v.end(), [a] (const auto& b) { return b.action == a; });
    }
};

/** A voice over a rumble that never stops. */
std::vector<float> rumblingVoice (double seconds)
{
    auto x = talking (seconds, 3);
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
}
} // namespace

TEST_CASE ("A preview is heard and drawn, and leaves no trace: parameters, undo and the sound afterwards", "[plugin][advice][one-to-one]")
{
    const auto phase = GENERATE (dsp::PhaseMode::Minimum, dsp::PhaseMode::Natural);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.getBandModel().add (band (BandShape::Bell, 300.0, -3.0, 1.0));
    proc.getBandModel().closeUndoStep ("first");
    setParam (proc, params::id::phase, params::phaseChoices().indexOf (dsp::phaseModeName (phase)));
    prepare (proc);
    const auto before = pluginImpulse (proc, 4096);
    const auto steps = proc.getUndoManager().getUndoDescriptions().size();

    auto bands = proc.getBandModel().read().bands;
    bands[1] = band (BandShape::Bell, 2000.0, 5.0, 2.0);
    bands[2] = band (BandShape::HighShelf, 9000.0, -4.0, 0.7071);
    proc.setPreview (bands, -1.5);
    CHECK (proc.isPreviewing());
    const auto heard = pluginImpulse (proc, 1 << 15);
    Hand hand (proc);
    Drawing drawing (proc);
    drawing.settle (hand.state());
    for (const double f : { 60.0, 300.0, 1000.0, 2000.0, 5000.0, 12000.0 })
    {
        INFO (dsp::phaseModeName (phase) << " at " << f << " Hz");
        CHECK (responseDb (heard, f, 48000.0) == Approx (drawing.scene.drawnCurveDb (f) - 1.5).margin (0.03)); // the curve, and the trim that keeps it as loud
    }
    CHECK (responseDb (heard, 2000.0, 48000.0) > 2.0);
    CHECK (proc.getBandModel().numUsed() == 1);
    CHECK (proc.getUndoManager().getUndoDescriptions().size() == steps);

    // A bounce while the question is still open: the session, without the proposal.
    proc.setNonRealtime (true);
    CHECK (pluginImpulse (proc, 4096) == before);
    proc.setNonRealtime (false);

    proc.clearPreview();
    CHECK (pluginImpulse (proc, 4096) == before); // bit for bit
    drawing.settle (hand.state());
    CHECK (drawing.scene.drawnCurveDb (2000.0) == Approx (dsp::makeDesign (proc.getBandModel().read(), 48000.0).magnitudeDb (2000.0)).margin (0.03));
}

TEST_CASE ("The last twenty seconds are remembered while the editor is open, pauses left out", "[plugin][advice]")
{
    Studio t (false);
    const auto x = talking (6.0);
    t.listen (x);
    CHECK (t.proc.getAdvice().secondsHeard() == 0.0); // closed: nothing
    t.proc.setEditorOpen (true);
    t.listen (x);
    const double first = t.proc.getAdvice().secondsHeard();
    CHECK (first == Approx (6.0).margin (0.2));
    t.listen (std::vector<float> (48000 * 8, 0.0f)); // the transport stands still
    CHECK (t.proc.getAdvice().secondsHeard() == Approx (first + 0.5).margin (0.1));
    for (int i = 0; i < 4; ++i)
        t.listen (x);
    CHECK (t.proc.getAdvice().secondsHeard() == Approx (20.0).margin (0.02));
    t.proc.prepareToPlay (48000.0, 512); // every start of the transport
    CHECK (t.proc.getAdvice().secondsHeard() == Approx (20.0).margin (0.02));
    t.proc.prepareToPlay (44100.0, 512); // another rate: another memory
    CHECK (t.proc.getAdvice().secondsHeard() == 0.0);
    t.hand->graph.askAdvice(); // nothing heard: a message, no job
    CHECK_FALSE (t.hand->state().offer.on);
    CHECK (t.hand->state().notice.isNotEmpty());
}

TEST_CASE ("Advice from asking to keeping: heard at once, compared, dropped one by one, one step of undo", "[plugin][advice]")
{
    Studio t;
    auto& h = *t.hand;
    t.listen (rumblingVoice (12.0));
    h.graph.askAdvice();
    REQUIRE (h.state().offer.on);
    CHECK (h.state().offer.progress >= 0.0f);
    CHECK (t.has (GraphOffer::Action::Drop));
    CHECK_FALSE (t.has (GraphOffer::Action::Keep));
    t.finishJob();
    const auto& o = h.state().offer;
    REQUIRE (o.on);
    REQUIRE_FALSE (o.items.empty());
    CHECK (o.progress < 0.0f);
    CHECK (std::any_of (o.items.begin(), o.items.end(), [] (const auto& i) { return i.band.shape == BandShape::LowCut; }));
    for (const auto& i : o.items)
    {
        CHECK (i.title.isNotEmpty());
        CHECK (i.detail.isNotEmpty());
    }
    // It plays already; the parameters know nothing.
    CHECK (t.proc.isPreviewing());
    CHECK (h.count() == 0);
    CHECK (t.proc.heardParameters().bands[0].used);
    h.click (t.button (GraphOffer::Action::Before));
    CHECK_FALSE (t.proc.isPreviewing());
    CHECK_FALSE (h.state().offer.after);
    h.click (t.button (GraphOffer::Action::After));
    CHECK (t.proc.isPreviewing());

    // A point is dropped and taken again.
    const auto at = h.graph.offerAt (0);
    h.move (at);
    CHECK (h.state().hoverPart == Part::Offer);
    h.click (at);
    CHECK_FALSE (h.state().offer.items[0].kept);
    const auto used = [&] { const auto p = t.proc.heardParameters(); return std::count_if (p.bands.begin(), p.bands.end(), [] (const auto& b) { return b.used; }); };
    CHECK (used() == (int) h.state().offer.items.size() - 1);
    h.click (at);
    CHECK (used() == (int) h.state().offer.items.size());

    // An edit meanwhile: the proposal goes on top of it.
    t.proc.getBandModel().add (band (BandShape::Bell, 5000.0, 4.0, 1.0));
    t.proc.getBandModel().closeUndoStep ("mine");
    h.wait (0.05);
    CHECK (used() == (int) h.state().offer.items.size() + 1);

    const auto items = h.state().offer.items;
    const auto heard = t.proc.heardParameters();
    h.click (t.button (GraphOffer::Action::Keep));
    CHECK_FALSE (h.state().offer.on);
    CHECK_FALSE (t.proc.isPreviewing());
    CHECK (h.count() == (int) items.size() + 1);
    const auto now = t.proc.getBandModel().read();
    for (int k = 0; k < dsp::kNumBands; ++k)
        if (heard.bands[(std::size_t) k].used)
        {
            CHECK (now.bands[(std::size_t) k].shape == heard.bands[(std::size_t) k].shape);
            CHECK (now.bands[(std::size_t) k].frequency == Approx (heard.bands[(std::size_t) k].frequency).epsilon (1.0e-4)); // in the same place: nothing jumps
        }
    h.graph.undo();
    CHECK (h.count() == 1); // one step
}

TEST_CASE ("No, thanks: Escape takes a proposal away, a running search stops, the sound is as before", "[plugin][advice]")
{
    Studio t;
    auto& h = *t.hand;
    const auto x = rumblingVoice (10.0);
    t.listen (x);
    h.graph.askAdvice();
    h.click (t.button (GraphOffer::Action::Drop)); // while it is still trying
    CHECK_FALSE (h.state().offer.on);
    CHECK (t.proc.getAdvice().running() == AdviceService::Job::None);
    t.finishJob();
    CHECK_FALSE (h.state().offer.on); // nothing comes afterwards
    h.graph.askAdvice();
    t.finishJob();
    REQUIRE (h.state().offer.on);
    CHECK (t.proc.isPreviewing());
    CHECK (h.key (juce::KeyPress::escapeKey));
    CHECK_FALSE (h.state().offer.on);
    CHECK_FALSE (t.proc.isPreviewing());
    CHECK (h.count() == 0);
    // Enter keeps.
    h.graph.askAdvice();
    t.finishJob();
    CHECK (h.key (juce::KeyPress::returnKey));
    CHECK (h.count() > 0);
}

TEST_CASE ("A linear phase that nobody can hear: the advice offers the same curve without the wait", "[plugin][advice]")
{
    Studio t;
    auto& h = *t.hand;
    setParam (t.proc, params::id::phase, params::phaseChoices().indexOf ("Linear Phase"));
    t.proc.getBandModel().add (band (BandShape::Bell, 900.0, -3.0, 1.0));
    t.proc.getBandModel().closeUndoStep ("mine");
    h.wait (0.02);
    t.listen (noise (48000 * 9, 5, 0.2f)); // nothing wrong with it
    h.graph.askAdvice();
    t.finishJob();
    REQUIRE (h.state().offer.on);
    REQUIRE (h.state().offer.items.empty());
    REQUIRE (t.has (GraphOffer::Action::Zero)); // the only thing on the card is chosen already
    h.click (t.button (GraphOffer::Action::Keep));
    CHECK (t.proc.getBandModel().read().phase == dsp::PhaseMode::Minimum);
}

TEST_CASE ("A duel: the mouse switches between two equally loud sounds, a click answers, the taste comes out and is remembered", "[plugin][advice]")
{
    Studio t;
    auto& h = *t.hand;
    t.listen (talking (9.0, 4));
    h.graph.askDuel();
    t.finishJob();
    REQUIRE (h.state().offer.duel);
    CHECK (h.state().offer.blind);
    CHECK (t.proc.isPreviewing());
    // Somebody who wants 4 dB more presence.
    int questions = 0;
    while (h.state().offer.duel && questions < 20)
    {
        h.move (t.button (GraphOffer::Action::A));
        const auto a = dsp::makeDesign (t.proc.heardParameters(), 48000.0);
        h.move (t.button (GraphOffer::Action::B));
        const auto b = dsp::makeDesign (t.proc.heardParameters(), 48000.0);
        const double presenceA = a.magnitudeDb (3000.0) - a.magnitudeDb (900.0), presenceB = b.magnitudeDb (3000.0) - b.magnitudeDb (900.0);
        ++questions;
        const auto choice = std::abs (presenceA - presenceB) < 0.8 ? GraphOffer::Action::Same : (std::abs (presenceA - 4.0) < std::abs (presenceB - 4.0) ? GraphOffer::Action::A : GraphOffer::Action::B);
        h.click (t.button (choice));
    }
    CHECK (questions >= dsp::Duel::kFewestQuestions);
    CHECK (questions <= dsp::Duel::kMostQuestions);
    REQUIRE (h.state().offer.on);
    CHECK_FALSE (h.state().offer.blind);
    CHECK (std::any_of (h.state().offer.items.begin(), h.state().offer.items.end(), [] (const auto& i) { return std::abs (i.band.frequency - 3000.0) < 1.0 && i.band.gainDb > 1.0; }));
    h.key (juce::KeyPress::returnKey);
    CHECK (h.count() > 0);
    const auto taste = AdviceService::loadTaste();
    REQUIRE (taste.has_value());
    CHECK (taste->answers == questions);
    CHECK (taste->t[3] > 1.0);
    AdviceService::forgetTaste();
    CHECK_FALSE (AdviceService::loadTaste().has_value());
}

TEST_CASE ("While two sounds are compared the curve is not drawn; afterwards it is again", "[scene][advice]")
{
    Studio t;
    auto& h = *t.hand;
    t.proc.getBandModel().add (band (BandShape::Bell, 1000.0, 9.0, 1.0));
    h.wait (0.02);
    t.listen (talking (7.0, 4));
    Drawing drawing (t.proc);
    juce::Image image (juce::Image::RGB, 1200, 700, true, juce::SoftwareImageType());
    render::SoftwareRenderer software;
    const auto bright = [&] {
        drawing.settle (h.state());
        software.render (image, 1.0f, *drawing.frame);
        const float x = h.plane().x (760.0), y = h.plane().y (drawing.scene.drawnCurveDb (760.0));
        return std::max ({ image.getPixelAt (juce::roundToInt (x), juce::roundToInt (y) - 1).getBrightness(), image.getPixelAt (juce::roundToInt (x), juce::roundToInt (y)).getBrightness(),
                           image.getPixelAt (juce::roundToInt (x), juce::roundToInt (y) + 1).getBrightness() });
    };
    CHECK (bright() > 0.7f);
    h.graph.askDuel();
    t.finishJob();
    REQUIRE (h.state().offer.blind);
    h.move ({ 5.0f, 600.0f });
    CHECK (bright() < 0.6f);
    h.key (juce::KeyPress::escapeKey);
    CHECK (bright() > 0.7f);
}

TEST_CASE ("A signature: learnt from files, kept in the folder, shown, brought closer to, forgotten", "[plugin][advice]")
{
    Studio t;
    auto& h = *t.hand;
    // Three "finished tracks": the same voice brighter than what is played.
    juce::StringArray files;
    dsp::EqProcessor eq;
    eq.setParameters (setting ({ band (BandShape::HighShelf, 2500.0, 9.0, 0.7071) }));
    eq.prepare (48000.0, 512, 1);
    for (int k = 0; k < 3; ++k)
    {
        auto x = talking (12.0, (std::uint32_t) (20 + k));
        for (std::size_t at = 0; at + 512 <= x.size(); at += 512)
        {
            float* io[1] { x.data() + at };
            eq.process (io, 1, 512);
        }
        const auto file = t.folder.dir.getChildFile ("track " + juce::String (k + 1) + ".wav");
        t.folder.dir.createDirectory();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        const float* data[1] { x.data() };
        writer->writeFromFloatArrays (data, 1, (int) x.size());
        files.add (file.getFullPathName());
    }
    const auto broken = t.folder.dir.getChildFile ("broken.wav");
    broken.replaceWithText ("not a wave file");
    files.add (broken.getFullPathName());

    h.graph.learnSignature ("Bright: voice?", files); // a name no file can have
    t.finishJob();
    REQUIRE (AdviceService::signatures().size() == 1);
    const auto name = AdviceService::signatures()[0];
    const auto sound = AdviceService::load (name);
    REQUIRE (sound.tracks.size() == 3);
    CHECK (h.state().soundHz.size() > 40); // shown at once
    // The same files again: still three tracks.
    h.graph.learnSignature (name, files);
    t.finishJob();
    CHECK (AdviceService::load (name).tracks.size() == 3);

    t.listen (talking (12.0, 40));
    h.graph.askSignature (name);
    t.finishJob();
    REQUIRE (h.state().offer.on);
    REQUIRE_FALSE (h.state().offer.items.empty());
    const auto design = dsp::makeDesign (t.proc.heardParameters(), 48000.0);
    INFO ("400 Hz " << design.magnitudeDb (400.0) << " dB, 5 kHz " << design.magnitudeDb (5000.0) << " dB");
    CHECK (design.magnitudeDb (5000.0) - design.magnitudeDb (400.0) > 3.0); // brighter
    h.key (juce::KeyPress::returnKey);
    CHECK (h.count() > 0);

    h.graph.showSignature ({});
    CHECK (h.state().soundHz.empty());
    CHECK (AdviceService::remove (name, true)); // the recycle bin of the user stays as it is
    CHECK (AdviceService::signatures().isEmpty());
    CHECK (AdviceService::load (name).empty());
}

TEST_CASE ("Files in the folder that are not ours do no harm", "[plugin][advice]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    AdviceService::folder().createDirectory();
    AdviceService::folder().getChildFile ("a.json").replaceWithText ("{ \"schema\": \"zygote-eq-signature\", \"tracks\": [ { \"level\": [1, 2, 3] }, 5, { \"level\": \"x\" } ] }");
    AdviceService::folder().getChildFile ("b.json").replaceWithText ("rubbish");
    CHECK (AdviceService::load ("a").empty());
    CHECK (AdviceService::load ("b").empty());
    CHECK (AdviceService::load ("../../secret").empty());
    folder.dir.getChildFile ("taste.json").replaceWithText ("{ \"taste\": [1,2], \"uncertainty\": [] }");
    CHECK_FALSE (AdviceService::loadTaste().has_value());
    // Numbers that are fine one by one and impossible together.
    dsp::Duel::Taste taste;
    taste.t = { 1.0, -2.0, 0.5, 0.0, 3.0 };
    taste.answers = 9;
    AdviceService::saveTaste (taste);
    const auto good = AdviceService::loadTaste();
    REQUIRE (good.has_value());
    CHECK (good->t[4] == Approx (3.0));
    CHECK (good->answers == 9);
    taste.p[0][1] = taste.p[1][0] = 9.0; // more in common than each one has
    AdviceService::saveTaste (taste);
    CHECK_FALSE (AdviceService::loadTaste().has_value());
}

TEST_CASE ("What a signature knows is never lost: unreadable files are left alone, two tracks may have one name", "[plugin][advice][detail]")
{
    Studio t;
    auto& h = *t.hand;
    juce::StringArray files;
    for (const int k : { 1, 2 })
    {
        const auto file = t.folder.dir.getChildFile ("album " + juce::String (k)).getChildFile ("Master.wav");
        file.getParentDirectory().createDirectory();
        const auto x = talking (8.0 + 2.0 * k, (std::uint32_t) (30 + k));
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        const float* data[1] { x.data() };
        writer->writeFromFloatArrays (data, 1, (int) x.size());
        files.add (file.getFullPathName());
    }
    h.graph.learnSignature ("Mine", files);
    t.finishJob();
    CHECK (AdviceService::load ("Mine").tracks.size() == 2);
    h.graph.learnSignature ("Mine", files);
    t.finishJob();
    CHECK (AdviceService::load ("Mine").tracks.size() == 2);

    const auto damaged = AdviceService::folder().getChildFile ("Old.json");
    damaged.replaceWithText ("half a fi");
    h.graph.learnSignature ("Old", files);
    t.finishJob();
    CHECK (h.state().notice.contains ("cannot be read"));
    CHECK (damaged.loadFileAsString() == "half a fi");
    h.graph.learnSignature (" ??? ", files); // nothing is left of this name
    CHECK (t.proc.getAdvice().running() == AdviceService::Job::None);
    CHECK (AdviceService::signatures().size() == 2);
}
