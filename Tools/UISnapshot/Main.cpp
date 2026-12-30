// zygote_eq_ui_snapshot - draws the editor off-screen to a PNG after processing a synthetic signal, so the
// interface can be reviewed (and photographed for the documents) without a host or a window.
//
//   zygote_eq_ui_snapshot <out.png> [width height] [scale] [state]
//
// state: plain, empty, node (a dynamic band with its read-out), drag, wheel (the round menu), add (the menu on the
// empty graph), help, sketch, browser, piano, assist, meter, phase, delay, placed (mid and side), linear, safe
// (colour-blind palette), birth, death (moments of the animations), many (32 bands, with the time a picture takes),
// zone, free, spectral, classic (dynamic bands with their zone on the spectrum), input, mask, match,
// advice, advice_hot, busy, duel, sound (what is proposed, with a voice that has a few faults),
// film (a demonstration, <out.mp4>, needs ffmpeg), gpu and gpu_... (drawn by the graphics card in a window on a
// hidden desktop, with the rate). The mouse is moved, pressed and turned through the same code as in a host.

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"
#include "UI/PresetBrowser.h"

#include "DSP/Filters/BiquadDesign.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <thread>

/** HiddenDesktop.cpp: runs this program again, with one more argument, on a desktop nobody sees. */
int runOnHiddenDesktop (const char* marker, int timeoutSeconds);
/** RealMouse.cpp: a Windows mouse message. */
void postMouse (void* window, char kind, int x, int y);
bool answerForWindow (void* window, void* module);
double processSeconds();
/** Film.cpp: the graph played with the mouse, as a film. */
int makeFilm (zygote::eq::ZygoteEqProcessor& processor, zygote::eq::ZygoteEqEditor& editor, std::function<void (double)> play, const juce::File& out, float scale);

using namespace zygote::eq;

namespace
{
/** Pink noise with a resonance, a bass and a few tones. */
class Music
{
public:
    explicit Music (double sampleRate) : fs (sampleRate), peak (dsp::design::peakingMatched (2550.0, 14.0, 9.0, sampleRate)) {}
    float next()
    {
        const double white = random.nextDouble() * 2.0 - 1.0;
        pink[0] = 0.99765 * pink[0] + white * 0.0990460;
        pink[1] = 0.96300 * pink[1] + white * 0.2965164;
        pink[2] = 0.57000 * pink[2] + white * 1.0526913;
        const double t = (double) n++ / fs, beat = std::fmod (t, 0.5);
        double x = 0.045 * (pink[0] + pink[1] + pink[2] + white * 0.1848);
        x += 0.16 * std::exp (-9.0 * beat) * std::sin (2.0 * dsp::kPi * 58.0 * t) + 0.05 * std::sin (2.0 * dsp::kPi * 110.0 * t) + 0.035 * std::sin (2.0 * dsp::kPi * 440.0 * t)
             + 0.022 * std::sin (2.0 * dsp::kPi * 660.0 * t);
        const double y = peak.b0 * x + z1;
        z1 = peak.b1 * x - peak.a1 * y + z2;
        z2 = peak.b2 * x - peak.a2 * y;
        return (float) (0.8 * y);
    }

private:
    double fs;
    dsp::BiquadCoefficients peak;
    juce::Random random { 7 };
    double pink[3] {}, z1 = 0.0, z2 = 0.0;
    std::int64_t n = 0;
};

/** A voice with faults: rumble, a hum, hard S sounds. */
class Voice
{
public:
    explicit Voice (double sampleRate) : fs (sampleRate) {}
    float next()
    {
        if (--left <= 0)
        {
            const double what = random.nextDouble();
            hissing = what > 0.84;
            want = what < 0.14 || hissing ? 0.0 : 0.45 + 0.55 * random.nextDouble();
            left = (int) (fs * (what < 0.14 ? 0.3 : (hissing ? 0.10 : 0.11 + 0.12 * random.nextDouble())));
            target = 110.0 + 90.0 * random.nextDouble();
            goal[0] = 300.0 + 500.0 * random.nextDouble();
            goal[1] = 900.0 + 1300.0 * random.nextDouble();
            goal[2] = 2300.0 + 900.0 * random.nextDouble();
        }
        const double w = random.nextDouble() * 2.0 - 1.0;
        f0 += 0.0004 * (target - f0);
        envelope += 0.0012 * (want - envelope);
        phase += f0 / fs;
        double source = 0.02 * w;
        if (phase >= 1.0)
        {
            phase -= 1.0;
            source += 6.0;
        }
        low1 += 0.16 * (source - low1);
        low2 += 0.22 * (low1 - low2);
        double y = 0.25 * low2;
        for (int k = 0; k < 3; ++k)
        {
            formant[k] += 0.0006 * (goal[k] - formant[k]);
            const double r = std::exp (-dsp::kPi * (60.0 + 50.0 * k) / fs), c = 2.0 * r * std::cos (2.0 * dsp::kPi * formant[k] / fs);
            const double v = (1.0 - r) * low2 * 14.0 + c * s1[k] - r * r * s2[k];
            s2[k] = s1[k];
            s1[k] = v;
            y += v * (k == 0 ? 1.0 : (k == 1 ? 0.6 : 0.4));
        }
        hiss1 += 0.45 * (w - hiss1);
        hiss2 += 0.45 * (hiss1 - hiss2);
        r1 += 0.004 * (w - r1);
        r2 += 0.004 * (r1 - r2);
        const double t = (double) n++ / fs;
        return (float) (0.13 * envelope * y + (hissing ? 0.95 * (w - hiss2) : 0.0) * 0.55 + 1.0 * r2 + 0.004 * w + 0.004 * std::sin (2.0 * dsp::kPi * 100.0 * t));
    }

private:
    double fs, phase = 0.0, f0 = 120.0, target = 120.0, envelope = 0.0, want = 0.0, low1 = 0.0, low2 = 0.0, hiss1 = 0.0, hiss2 = 0.0, r1 = 0.0, r2 = 0.0;
    double formant[3] { 500.0, 1500.0, 2600.0 }, goal[3] { 500.0, 1500.0, 2600.0 }, s1[3] {}, s2[3] {};
    int left = 0;
    bool hissing = false;
    std::int64_t n = 0;
    juce::Random random { 11 };
};

dsp::BandSettings band (dsp::BandShape shape, double f, double g, double q, int slope = 12)
{
    dsp::BandSettings b;
    b.used = true;
    b.shape = shape;
    b.frequency = f;
    b.gainDb = g;
    b.q = q;
    b.slope = slope;
    return b;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: zygote_eq_ui_snapshot <out.png> [width height] [scale] [state]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : 1200, height = argc >= 4 ? std::atoi (argv[3]) : 700;
    const float scale = argc >= 5 ? (float) std::atof (argv[4]) : 1.0f;
    const juce::String state = argc >= 6 ? argv[5] : "plain";

    const bool gpu = state.startsWith ("gpu");
    if (gpu && argc < 7)
        return runOnHiddenDesktop ("hidden", 40);
    juce::SystemStats::setApplicationCrashHandler ([] (void*) {
        std::printf ("CRASH\n%s\n", juce::SystemStats::getStackBacktrace().toRawUTF8());
        std::fflush (stdout);
        std::_Exit (99);
    });
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zygote_eq_snapshot_" + state);
    folder.deleteRecursively();
    presets::PresetManager::setRootDirectoryOverride (folder);
    ZygoteEqProcessor processor;
    auto& model = processor.getBandModel();
    int dynamicBand = -1;
    const bool advice = state.startsWith ("advice") || state == "busy" || state == "duel" || state == "sound";
    if (state != "empty" && state != "film" && ! advice)
    {
        model.add (band (dsp::BandShape::LowCut, 32.0, 0.0, 0.8, 24));
        model.add (band (dsp::BandShape::Bell, 125.0, 3.4, 1.0));
        auto body = band (dsp::BandShape::Bell, 380.0, -4.6, 1.5);
        if (state == "placed")
            body.placement = dsp::StereoMode::Side;
        model.add (body);
        auto resonance = band (dsp::BandShape::Bell, 2550.0, 1.5, 2.6);
        resonance.rangeDb = -7.0;
        resonance.detection = dsp::BandDetection::Fixed;
        resonance.thresholdDb = -34.0;
        if (state == "zone" || state == "free" || state == "classic")
            resonance.detection = dsp::BandDetection::Auto;
        if (state == "classic")
        {
            resonance.classic = true;
            resonance.detection = dsp::BandDetection::Relative;
            resonance.thresholdDb = 3.0;
        }
        if (state == "free")
        {
            resonance.freeDetection = true;
            resonance.detectLowHz = 45.0;
            resonance.detectHighHz = 160.0;
        }
        if (state == "spectral")
        {
            resonance.q = 0.45;
            resonance.frequency = 1500.0;
            resonance.gainDb = 0.0;
            resonance.rangeDb = -9.0;
            resonance.detection = dsp::BandDetection::Auto;
            resonance.spectral = dsp::BandSpectral::Medium;
        }
        dynamicBand = model.add (resonance);
        auto presence = band (dsp::BandShape::Bell, 5400.0, 3.2, 1.2);
        if (state == "placed")
            presence.placement = dsp::StereoMode::Mid;
        model.add (presence);
        model.add (band (dsp::BandShape::HighShelf, 11000.0, 5.0, 0.7071));
    }
    if (state == "linear")
        model.changeGlobal (params::id::phase, params::phaseChoices().indexOf ("Linear Phase"));
    processor.getPresetManager();

    const double fs = 48000.0;
    const int block = 240;
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.setEditorOpen (true);
    processor.prepareToPlay (fs, block);
    Music music (fs);
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    std::function<void (double)> play = [&] (double seconds) {
        for (int i = 0; i < (int) (seconds * fs / block); ++i)
        {
            for (int n = 0; n < block; ++n)
            {
                const float x = music.next();
                buffer.setSample (0, n, x);
                buffer.setSample (1, n, 0.93f * x);
            }
            processor.processBlock (buffer, midi);
            if (i % 8 == 0)
                processor.runServiceOnce();
        }
    };

    if (state == "many")
        for (int k = processor.getBandModel().numUsed(); k < dsp::kNumBands; ++k)
            model.add (band (static_cast<dsp::BandShape> (k % 3), 25.0 * std::pow (1.23, k), k % 2 == 0 ? 3.0 : -3.0, 1.0 + 0.2 * k, 12 + 12 * (k % 8)));
    std::unique_ptr<juce::AudioProcessorEditor> made (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ZygoteEqEditor*> (made.get());
    editor->setSize (width, height);
    if (gpu)
    {
        // A host in small: audio on its own thread in real time, a window, the message loop for four seconds.
        editor->addToDesktop (0);
        editor->setVisible (true);
        std::atomic<bool> run { true };
        std::thread audio ([&] {
            auto next = std::chrono::steady_clock::now();
            while (run)
            {
                if (state != "gpu_silent")
                    play (block / fs + 1.0e-6);
                next += std::chrono::microseconds ((int) (1.0e6 * block / fs));
                std::this_thread::sleep_until (next);
            }
        });
        juce::Image grabbed;
        double rate = 0.0, ms = 0.0;
        // gpu_many: two more plug-ins with their editors, one of them opened and closed and resized all the time.
        std::vector<std::unique_ptr<ZygoteEqProcessor>> others;
        std::vector<std::unique_ptr<juce::AudioProcessorEditor>> windows;
        struct Stress final : juce::Timer
        {
            std::function<void()> work;
            void timerCallback() override { work(); }
        } stress;
        if (state == "gpu_many")
        {
            for (int i = 0; i < 2; ++i)
            {
                others.push_back (std::make_unique<ZygoteEqProcessor>());
                others.back()->getBandModel().add (band (dsp::BandShape::Bell, 500.0 + 2000.0 * i, 5.0, 1.0));
                others.back()->prepareToPlay (fs, block);
                windows.emplace_back (others.back()->createEditorAndMakeActive());
                windows.back()->addToDesktop (0);
                windows.back()->setVisible (true);
            }
            stress.work = [&, step = 0]() mutable {
                ++step;
                if (step % 4 == 0)
                    windows[0]->setSize (900 + 60 * (step % 11), 500 + 30 * (step % 7));
                if (step % 9 == 0)
                {
                    others[1]->editorBeingDeleted (windows[1].get()); // as a host does
                    windows[1].reset();
                    windows[1].reset (others[1]->createEditorAndMakeActive());
                    windows[1]->addToDesktop (0);
                    windows[1]->setVisible (true);
                }
            };
            stress.startTimer (70);
        }
        // gpu_calm: the mouse stays away and the picture slows down to half the rate.
        const int length = state == "gpu_calm" ? 9000 : 4000;
        double usedBefore = 0.0, usedAfter = 0.0;
        juce::Timer::callAfterDelay (length - 2000, [&] { usedBefore = processSeconds(); });
        juce::Timer::callAfterDelay (length - 100, [&] { usedAfter = processSeconds(); });
        juce::Timer::callAfterDelay (1500, [&] {
            if (state == "gpu_calm")
                return;
            const auto at = editor->graph().interaction().nodeAt (std::max (0, dynamicBand));
            editor->graph().interaction().mouseMove (at, {});
        });
        juce::Timer::callAfterDelay (1700, [&] { editor->graph().grabNext ([&] (juce::Image i) { grabbed = i; }); });
        juce::Timer::callAfterDelay (length, [&] {
            rate = editor->graph().framesPerSecond();
            ms = editor->graph().millisecondsPerFrame();
            juce::MessageManager::getInstance()->stopDispatchLoop();
        });
        if (state == "gpu_mouse")
        {
            // Real messages, with the inside of the plug-in in view.
            auto* w = editor->getWindowHandle();
            auto say = [&] (const char* what) {
                const auto& s = editor->graph().interaction().state();
                std::printf ("%-18s part %d band %d used %d mouse %.0f %.0f inside %d down %d wheel %d\n", what, (int) s.hoverPart, s.hoverBand, processor.getBandModel().numUsed(), s.mouse.x, s.mouse.y,
                             (int) s.mouseInside, (int) s.mouseDown, (int) s.wheel);
            };
            int at = 1600;
            auto later = [&] (std::function<void()> f) { juce::Timer::callAfterDelay (at += 40, std::move (f)); };
            answerForWindow (w, nullptr);
            later ([=] { postMouse (w, 'm', 700, 150); });
            later ([=] { say ("move"); postMouse (w, 'd', 700, 150); });
            later ([=] { say ("down"); postMouse (w, 'u', 700, 150); });
            later ([=] { say ("up"); postMouse (w, 'd', 700, 150); });
            later ([=] { say ("down"); postMouse (w, 'u', 700, 150); });
            later ([=] { say ("up"); });
            later ([=] { say ("after"); });
        }
        juce::MessageManager::getInstance()->runDispatchLoop();
        std::printf ("%s | %.0f pictures per second, %.2f ms each, program %.0f %% of one core (audio included) | gpu %d\n", editor->graph().getGraphicsInfo().toRawUTF8(), rate, ms,
                     100.0 * (usedAfter - usedBefore) / 1.9, (int) editor->graph().isUsingGpu());
        run = false;
        audio.join();
        stress.stopTimer();
        for (std::size_t i = 0; i < windows.size(); ++i)
            others[i]->editorBeingDeleted (windows[i].get());
        windows.clear();
        processor.editorBeingDeleted (made.get());
        made.reset();
        if (grabbed.isNull())
            return 4;
        out.deleteFile();
        juce::FileOutputStream stream (out);
        return juce::PNGImageFormat().writeImageToStream (grabbed, stream) ? 0 : 1;
    }
    auto& mouse = editor->graph().interaction();
    using Pt = render::Pt;
    ui::GraphInteraction::Mods none, left, right;
    left.left = true;
    right.right = true;
    const auto& plane = mouse.state().plane;
    if (state == "safe")
        editor->setPalette (ui::Palette::ColourBlindSafe);
    if (state == "piano")
    {
        auto o = mouse.options();
        o.piano = true;
        mouse.setOptions (o);
    }
    if (state == "assist")
    {
        mouse.setAssist (true);
        play (14.0);
    }
    for (int i = 0; i < 120; ++i)
    {
        play (0.015);
        editor->graph().drawNow (1, 0.25f);
    }
    if (state == "film")
    {
        const int result = makeFilm (processor, *editor, play, out, scale);
        processor.editorBeingDeleted (made.get());
        made.reset();
        return result;
    }
    if (state == "match")
    {
        processor.setMatchCapture (true, false, true);
        play (5.0);
        processor.runServiceOnce();
        auto m = processor.getMatchSettings();
        m.lowHz = 90.0;
        m.highHz = 9000.0;
        processor.setMatchSettings (m);
    }
    if (state == "mask")
    {
        std::vector<float> hz, db, over;
        for (int k = 0; k < 61; ++k)
        {
            const double f = 20.0 * std::exp2 (k / 6.0);
            hz.push_back ((float) f);
            db.push_back ((float) (-38.0 - 6.0 * std::abs (std::log2 (f / 190.0)) + 3.0 * std::sin (0.9 * k)));
            over.push_back (f > 120.0 && f < 420.0 ? 1.0f : (f > 85.0 && f < 700.0 ? 0.4f : 0.0f));
        }
        mouse.setExternalSpectrum ("Bass", hz, db, over);
    }
    if (advice)
    {
        // A voice over a rumble, with a hum and hard S sounds.
        Voice voice (fs);
        auto speak = [&] (double seconds) {
            for (int i = 0; i < (int) (seconds * fs / block); ++i)
            {
                for (int n = 0; n < block; ++n)
                {
                    const float x = voice.next();
                    buffer.setSample (0, n, x);
                    buffer.setSample (1, n, x);
                }
                processor.processBlock (buffer, midi);
                if (i % 8 == 0)
                    processor.runServiceOnce();
            }
        };
        processor.getAdvice().forgetHeard();
        speak (16.0);
        if (state == "sound")
        {
            dsp::Signature mine;
            for (int k = 0; k < 6; ++k)
            {
                dsp::Signature::Track track;
                for (int b = 0; b < dsp::Signature::B; ++b)
                    track.level[(std::size_t) b] = 4.0 - 0.33 * std::max (0, b - 14) - 0.9 * std::max (0, 12 - b) + 1.5 * std::sin (0.5 * b + k);
                mine.tracks.push_back (track);
            }
            AdviceService::save ("My sound", mine);
            mouse.showSignature ("My sound");
            mouse.askSignature ("My sound");
        }
        else if (state == "duel")
            mouse.askDuel();
        else
            mouse.askAdvice();
        if (state != "busy")
        {
            processor.getAdvice().wait();
            mouse.tick();
        }
        for (int i = 0; i < 80; ++i)
        {
            speak (0.015);
            editor->graph().drawNow (1, 0.25f);
        }
        if (state == "advice_hot" && ! mouse.state().offer.items.empty())
            mouse.mouseMove (mouse.offerAt (0), none);
        if (state == "duel" && ! mouse.state().offer.buttons.empty())
            mouse.mouseMove ({ mouse.state().offer.buttons[1].box.getCentreX(), mouse.state().offer.buttons[1].box.getCentreY() }, none);
        play = speak;
    }
    if (state == "input")
    {
        processor.getBandModel().changeGlobal (params::id::inputGain, 3.5);
        mouse.mouseMove ({ mouse.state().meter.getX() + 8.0f, 0.5f * (float) height }, none);
    }
    if (state == "node" || state == "drag" || state == "wheel" || state == "zone" || state == "free" || state == "spectral" || state == "classic")
    {
        const auto at = mouse.nodeAt (dynamicBand);
        mouse.mouseMove (at, none);
        mouse.mouseDown (at, left);
        if (state == "drag")
        {
            mouse.mouseDrag ({ at.x - 20.0f, at.y - 20.0f }, left);
            mouse.mouseDrag ({ at.x - 60.0f, at.y - 60.0f }, left);
        }
        else
            mouse.mouseUp (at, left);
        if (state == "wheel")
        {
            mouse.mouseDown (at, right);
            mouse.mouseUp (at, right);
            mouse.mouseMove ({ mouse.state().wheelAt.x + 60.0f, mouse.state().wheelAt.y - 46.0f }, none);
        }
    }
    if (state == "add")
    {
        const Pt at { plane.x (900.0), plane.y (4.0) };
        mouse.mouseDown (at, right);
        mouse.mouseUp (at, right);
        mouse.mouseMove ({ at.x, at.y - 70.0f }, none);
    }
    if (state == "help")
        mouse.setHelp (true);
    if (state == "meter")
        mouse.mouseMove ({ (float) width - 20.0f, 0.4f * (float) height }, none);
    if (state == "delay" || state == "phase")
    {
        auto o = mouse.options();
        o.phaseView = state == "delay" ? 2 : 1;
        mouse.setOptions (o);
        mouse.keepSpectrum (true);
    }
    if (state == "sketch")
    {
        mouse.setSketchMode (true);
        for (int i = 0; i <= 60; ++i)
        {
            const float x = plane.x (90.0) + (float) i * (plane.x (9000.0) - plane.x (90.0)) / 60.0f;
            const Pt p { x, plane.y (5.0 * std::sin (i * 0.12) + 1.5 * std::sin (i * 0.31)) };
            i == 0 ? mouse.mouseDown (p, left) : mouse.mouseDrag (p, left);
        }
    }
    if (state == "empty" || state == "plain" || state == "linear")
        mouse.mouseMove ({ plane.x (900.0), plane.y (0.05 + (state == "empty" ? 0.0 : mouse.state().plane.db (plane.middle()))) }, none);
    if (state == "browser")
    {
        editor->openPresetBrowser();
        for (auto* c : editor->getChildren())
            if (auto* list = dynamic_cast<ui::PresetBrowser*> (c))
            {
                list->setSearchText ("de-ess");
                list->preview (1);
            }
    }
    int settle = 90;
    if (state == "birth" || state == "death")
    {
        // A moment of the animation: a new band 0.12 s after it appeared, a removed one 0.10 s after it went.
        const Pt at { plane.x (900.0), plane.y (6.0) };
        if (state == "birth")
            mouse.mouseDoubleClick (at, {});
        else
        {
            mouse.select (2);
            mouse.removeSelection();
        }
        settle = 5;
    }
    for (int i = 0; i < settle; ++i)
    {
        play (0.015);
        editor->graph().drawNow (1, 0.25f);
    }
    const auto image = editor->drawPicture (2, scale); // more pictures without sound would let the spectrum fall
    if (state == "many")
    {
        // Every band on the move: what one picture costs on the thread that draws.
        ui::GraphScene scene (processor);
        render::Atlas atlas;
        atlas.build (1.0f);
        render::Frame frame (atlas);
        double now = 1.0;
        for (int i = 0; i < 30; ++i)
            scene.frame (now += 0.005, mouse.state(), frame, 1.0f);
        double total = 0.0, worst = 0.0;
        for (int i = 0; i < 200; ++i)
        {
            for (int k = 0; k < dsp::kNumBands; ++k)
                model.set (k, params::Field::Gain, 6.0 * std::sin (0.05 * i + k));
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            scene.frame (now += 0.005, mouse.state(), frame, 1.0f);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            total += ms;
            worst = std::max (worst, ms);
        }
        std::printf ("32 bands moving: %.2f ms a picture, worst %.2f ms, %d triangles\n", total / 200.0, worst, (int) frame.scene.getIndices().size() / 3);
    }
    out.deleteFile();
    juce::FileOutputStream stream (out);
    const bool ok = juce::PNGImageFormat().writeImageToStream (image, stream);
    processor.editorBeingDeleted (made.get());
    made.reset();
    return ok ? 0 : 1;
}
