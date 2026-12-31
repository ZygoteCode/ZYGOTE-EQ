// The picture is the sound: what the graph draws against what the plug-in does to the audio, in every phase
// mode, with placed and dynamic bands; and the drawing itself (triangles, fonts, processor renderer).

#include "Support/PluginTestTools.h"

#include "PluginEditor/PluginEditor.h"
#include "Render/SoftwareRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandShape;
using dsp::StereoMode;

namespace
{
/** Largest distance between the drawn curve and the measured one up to top * fs, where the level is above floorDb. */
double worstDistance (const Drawing& drawing, const ui::GraphPlane& plane, const std::vector<double>& ir, double fs, StereoMode placement, double floorDb, double& atHz, double top = 0.497)
{
    // One transform instead of a sum for every frequency.
    int order = 10;
    while ((1 << order) < (int) ir.size())
        ++order;
    order = std::max (order, 17);
    dsp::RealFft fft (order);
    std::vector<double> x ((std::size_t) 1 << order, 0.0);
    std::copy (ir.begin(), ir.end(), x.begin());
    std::vector<std::complex<double>> bins (x.size() / 2 + 1);
    fft.forward (x.data(), bins.data());
    double worst = 0.0;
    for (std::size_t k = 1; k < bins.size(); k += 1 + k / 400)
    {
        const double f = (double) k * fs / (double) x.size();
        if (f < plane.lowHz * 1.01 || f > top * fs || f > plane.highHz * 0.99)
            continue;
        const double measured = 20.0 * std::log10 (std::max (std::abs (bins[k]), 1.0e-9)), drawn = drawing.scene.drawnCurveDb (f, placement);
        if (measured < floorDb && drawn < floorDb)
            continue;
        if (const double d = std::abs (measured - drawn); d > worst)
        {
            worst = d;
            atHz = f;
        }
    }
    return worst;
}
} // namespace

TEST_CASE ("The drawn curve is the sound: zero latency, random settings, every sample rate", "[scene][one-to-one]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    std::mt19937 rng (17);
    for (int trial = 0; trial < 6; ++trial)
    {
        ZygoteEqProcessor proc;
        auto p = trial == 0 ? vocalSetting() : randomSetting (rng, 3 + trial, false);
        for (const auto& b : p.bands)
            if (b.used && b.shape != BandShape::Notch && b.shape != BandShape::BandPass) // their depths leave the numbers of a float
                proc.getBandModel().add (b);
        prepare (proc, fs);
        Hand hand (proc);
        Drawing drawing (proc);
        drawing.settle (hand.state());
        double at = 0.0;
        const auto ir = pluginImpulse (proc, 1 << 16);
        const double worst = worstDistance (drawing, hand.plane(), ir, fs, StereoMode::Stereo, -48.0, at);
        INFO ("rate " << fs << ", setting " << trial << ": worst " << worst << " dB at " << at << " Hz");
        CHECK (worst < 0.05); // the width of a line on the screen is ten times this
        // Exactly on the points.
        for (int k = 0; k < dsp::kNumBands; ++k)
            if (const auto b = proc.getBandModel().get (k); b.used && b.frequency < 0.45 * fs && b.frequency > 25.0)
                if (const double drawn = drawing.scene.drawnCurveDb (b.frequency); drawn > -40.0)
                {
                    INFO ("band " << k << " at " << b.frequency << " Hz");
                    CHECK (responseDb (ir, b.frequency, fs) == Approx (drawn).margin (0.01));
                }
    }
}

TEST_CASE ("The drawn curve is the sound: linear and natural phase", "[scene][one-to-one][linear]")
{
    const auto mode = GENERATE (dsp::PhaseMode::Linear, dsp::PhaseMode::Natural);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.setNonRealtime (true);
    for (const auto& b : vocalSetting().bands)
        if (b.used)
            proc.getBandModel().add (b);
    setParam (proc, params::id::phase, params::phaseChoices().indexOf (dsp::phaseModeName (mode)));
    prepare (proc);
    Hand hand (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    play (proc, buffer, 80, [] (juce::AudioBuffer<float>& b, int) { b.clear(); }, 1);
    Drawing drawing (proc);
    drawing.settle (hand.state());
    double at = 0.0;
    const double worst = worstDistance (drawing, hand.plane(), pluginImpulse (proc, 1 << 16), 48000.0, StereoMode::Stereo, -45.0, at, 0.49); // the last two pixels below half the rate are left out
    INFO (dsp::phaseModeName (mode) << ": worst " << worst << " dB at " << at << " Hz");
    CHECK (worst < 0.05);
}

TEST_CASE ("The drawn curves of mid and side, left and right are the sound of each", "[scene][one-to-one][placement]")
{
    const bool middleSide = GENERATE (true, false);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    const auto first = middleSide ? StereoMode::Mid : StereoMode::Left, second = middleSide ? StereoMode::Side : StereoMode::Right;
    for (const auto& b : { band (BandShape::LowCut, 50.0, 0.0, 0.7071, 24), band (BandShape::Bell, 400.0, -6.0, 1.5, 12, first), band (BandShape::Bell, 3000.0, 5.0, 1.0, 12, second),
                           band (BandShape::HighShelf, 9000.0, 4.0, 0.7071) })
        proc.getBandModel().add (b);
    prepare (proc);
    Hand hand (proc);
    Drawing drawing (proc);
    drawing.settle (hand.state());
    double at = 0.0;
    // Mid: the same on both channels; side: opposite signs.
    const auto a = pluginImpulse (proc, 1 << 15, 1.0, middleSide ? 1.0 : 0.0, 0), b = pluginImpulse (proc, 1 << 15, middleSide ? 1.0 : 0.0, middleSide ? -1.0 : 1.0, middleSide ? 0 : 1);
    const double worstA = worstDistance (drawing, hand.plane(), a, 48000.0, first, -48.0, at), worstB = worstDistance (drawing, hand.plane(), b, 48000.0, second, -48.0, at);
    INFO (dsp::stereoModeName (first) << " " << worstA << " dB, " << dsp::stereoModeName (second) << " " << worstB << " dB");
    CHECK (worstA < 0.05);
    CHECK (worstB < 0.05);
    CHECK (drawing.scene.drawnCurveDb (400.0, first) < drawing.scene.drawnCurveDb (400.0, second) - 4.0);
}

TEST_CASE ("The drawn group delay is the delay of the sound, latency included", "[scene][one-to-one][delay]")
{
    const auto mode = GENERATE (dsp::PhaseMode::Minimum, dsp::PhaseMode::Natural, dsp::PhaseMode::Linear);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.setNonRealtime (true);
    for (const auto& b : { band (BandShape::LowCut, 60.0, 0.0, 0.7071, 24), band (BandShape::Bell, 900.0, 6.0, 2.0), band (BandShape::HighShelf, 6000.0, -4.0, 0.7071) })
        proc.getBandModel().add (b);
    setParam (proc, params::id::phase, params::phaseChoices().indexOf (dsp::phaseModeName (mode)));
    prepare (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    play (proc, buffer, 80, [] (juce::AudioBuffer<float>& b, int) { b.clear(); }, 1);
    Hand hand (proc);
    auto o = hand.graph.options();
    o.phaseView = 2;
    hand.graph.setOptions (o);
    Drawing drawing (proc);
    drawing.settle (hand.state());
    const auto ir = pluginImpulse (proc, 1 << 16);
    for (double f = 45.0; f < 15000.0; f *= 1.31)
    {
        // Re (sum n h e^-jwn / sum h e^-jwn).
        std::complex<double> h (0.0, 0.0), nh (0.0, 0.0);
        const double w = dsp::kTwoPi * f / 48000.0;
        for (std::size_t n = 0; n < ir.size(); ++n)
        {
            const auto e = std::polar ((double) ir[n], -w * (double) n);
            h += e;
            nh += (double) n * e;
        }
        const double measured = 1000.0 * (nh / h).real() / 48000.0;
        INFO (dsp::phaseModeName (mode) << " at " << f << " Hz");
        CHECK (drawing.scene.drawnDelayMs (f) == Approx (measured).margin (0.01).epsilon (0.01));
    }
}

TEST_CASE ("A dynamic band is drawn where it is now: the level of a tone moves as the curve says", "[scene][one-to-one][dynamics]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto b = band (BandShape::Bell, 1000.0, 2.0, 1.4);
    b.rangeDb = -9.0;
    b.detection = dsp::BandDetection::Fixed;
    b.thresholdDb = -24.0;
    proc.getBandModel().add (b);
    prepare (proc);
    Hand hand (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    for (const double levelDb : { -40.0, -21.0, -10.0 }) // below the threshold, on the knee, above
    {
        const double amplitude = std::pow (10.0, levelDb / 20.0);
        double in = 0.0, out = 0.0;
        long n = 0;
        juce::MidiBuffer midi;
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 512; ++i, ++n)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, (float) (amplitude * std::sin (dsp::kTwoPi * 1000.0 * (double) n / 48000.0)));
            const double before = buffer.getRMSLevel (0, 0, 512);
            proc.processBlock (buffer, midi);
            if (blk >= 150)
            {
                in += before * before;
                const double after = buffer.getRMSLevel (0, 0, 512);
                out += after * after;
            }
        }
        Drawing drawing (proc);
        drawing.settle (hand.state());
        const double heard = 10.0 * std::log10 (out / in), drawn = drawing.scene.drawnCurveDb (1000.0);
        INFO (levelDb << " dBFS: heard " << heard << " dB, drawn " << drawn << " dB");
        CHECK (drawn == Approx (heard).margin (0.06));
    }
}

TEST_CASE ("Bands that move with the music are drawn as they are heard: whole bands and spectral ones, in every phase", "[scene][one-to-one][dynamics]")
{
    const auto phase = GENERATE (dsp::PhaseMode::Minimum, dsp::PhaseMode::Natural, dsp::PhaseMode::Linear);
    const auto kind = GENERATE (dsp::BandSpectral::Off, dsp::BandSpectral::Narrow, dsp::BandSpectral::Medium);
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.setNonRealtime (true);
    proc.getBandModel().add (band (BandShape::LowCut, 60.0, 0.0, 0.7071, 24));
    proc.getBandModel().add (band (BandShape::HighShelf, 7000.0, 3.0, 0.7071));
    auto b = band (BandShape::Bell, 1500.0, 1.5, 0.5);
    b.rangeDb = -10.0;
    b.detection = dsp::BandDetection::Relative;
    b.thresholdDb = 3.0;
    b.spectral = kind;
    if (kind == dsp::BandSpectral::Off)
    {
        b.detection = dsp::BandDetection::Fixed;
        b.thresholdDb = -38.0;
        b.q = 1.6;
    }
    proc.getBandModel().add (b);
    auto side = band (BandShape::Bell, 4000.0, 0.0, 2.0);
    side.rangeDb = 5.0;
    side.detection = dsp::BandDetection::Fixed;
    side.thresholdDb = -50.0;
    proc.getBandModel().add (side);
    setParam (proc, params::id::phase, params::phaseChoices().indexOf (dsp::phaseModeName (phase)));
    prepare (proc);
    Hand hand (proc);
    // Seven tones a third of an octave and more apart; two of them stand out.
    const double tones[] { 180.0, 520.0, 1010.0, 1490.0, 2230.0, 3950.0, 9100.0 }, levels[] { 0.02, 0.02, 0.15, 0.02, 0.12, 0.03, 0.02 };
    std::vector<double> in, out;
    juce::AudioBuffer<float> buffer (2, 480);
    long n = 0;
    juce::MidiBuffer midi;
    for (int blk = 0; blk < 260; ++blk)
    {
        for (int i = 0; i < 480; ++i, ++n)
        {
            double x = 0.0;
            for (int k = 0; k < 7; ++k)
                x += levels[k] * std::sin (dsp::kTwoPi * tones[k] * (double) n / 48000.0 + 1.3 * k);
            for (int c = 0; c < 2; ++c)
                buffer.setSample (c, i, (float) x);
            if (blk >= 210)
                in.push_back (x);
        }
        proc.processBlock (buffer, midi);
        if (blk < 60)
            proc.runServiceOnce();
        if (blk >= 210)
            for (int i = 0; i < 480; ++i)
                out.push_back (buffer.getSample (0, i));
    }
    Drawing drawing (proc);
    drawing.settle (hand.state());
    auto toneOf = [] (const std::vector<double>& x, double f) {
        std::complex<double> sum (0.0, 0.0);
        for (std::size_t i = 0; i < x.size(); ++i) // a window without side lobes between the tones
            sum += x[i] * (0.5 - 0.5 * std::cos (dsp::kTwoPi * (double) i / (double) x.size())) * std::polar (1.0, -dsp::kTwoPi * f * (double) i / 48000.0);
        return 20.0 * std::log10 (std::abs (sum));
    };
    double deepest = 0.0;
    for (const double f : tones)
    {
        const double heard = toneOf (out, f) - toneOf (in, f), drawn = drawing.scene.drawnCurveDb (f);
        INFO (dsp::phaseModeName (phase) << ", spectral " << (int) kind << ", " << f << " Hz: heard " << heard << " dB, drawn " << drawn << " dB");
        CHECK (drawn == Approx (heard).margin (0.05));
        deepest = std::min (deepest, heard);
    }
    CHECK (deepest < -3.0); // something did move
}

TEST_CASE ("The picture settles on the parameters exactly, whatever moved before", "[scene]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    prepare (proc);
    Hand hand (proc);
    Drawing drawing (proc);
    drawing.settle (hand.state(), 10);
    std::mt19937 rng (3);
    for (int round = 0; round < 12; ++round)
    {
        // Presets, undo, automation: everything changes at once while the picture is still gliding.
        const auto p = randomSetting (rng, 1 + round % 9, round % 3 == 0);
        std::vector<dsp::BandSettings> bands;
        for (const auto& b : p.bands)
            if (b.used)
                bands.push_back (b);
        proc.getBandModel().replaceAll (bands);
        hand.wait (0.05);
        drawing.settle (hand.state(), 7);
    }
    drawing.settle (hand.state(), 200);
    CHECK_FALSE (drawing.scene.isMoving());
    CHECK_FALSE (drawing.scene.hasNews());
    const auto design = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
    for (double f = 20.0; f < 20000.0; f *= 1.01)
        if (const double want = design.magnitudeDb (f); want > -60.0)
            CHECK (drawing.scene.drawnCurveDb (f) == Approx (want).margin (0.02));
    proc.getBandModel().change (0, params::Field::Gain, 1.25);
    CHECK (drawing.scene.hasNews());
}

TEST_CASE ("Silence is no news, sound wakes the resting picture", "[scene]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    prepare (proc);
    proc.setEditorOpen (true);
    Hand hand (proc);
    Drawing drawing (proc);
    drawing.settle (hand.state(), 200);
    REQUIRE_FALSE (drawing.scene.isMoving());
    juce::AudioBuffer<float> buffer (2, 512);
    play (proc, buffer, 4, [] (juce::AudioBuffer<float>& b, int) { b.clear(); });
    CHECK_FALSE (drawing.scene.hasNews());
    play (proc, buffer, 4, [] (juce::AudioBuffer<float>& b, int) {
        for (int i = 0; i < 512; ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.1f * (float) std::sin (0.1 * i));
    });
    CHECK (drawing.scene.hasNews());
    drawing.settle (hand.state(), 1);
    CHECK (drawing.scene.isMoving());
}

TEST_CASE ("The processor draws the same picture: the curve is bright where it should be", "[scene][render]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.getBandModel().add (band (BandShape::Bell, 1000.0, 8.0, 1.0));
    proc.getBandModel().add (band (BandShape::Bell, 150.0, -6.0, 1.4));
    prepare (proc);
    Hand hand (proc);
    Drawing drawing (proc);
    drawing.settle (hand.state());
    juce::Image image (juce::Image::RGB, 1200, 700, true, juce::SoftwareImageType());
    render::SoftwareRenderer software;
    software.render (image, 1.0f, *drawing.frame);
    auto brightness = [&] (float x, float y) { return image.getPixelAt (juce::roundToInt (x), juce::roundToInt (y)).getBrightness(); };
    for (const double f : { 60.0, 300.0, 600.0, 2500.0, 8000.0 })
    {
        const float x = hand.plane().x (f), y = hand.plane().y (drawing.scene.drawnCurveDb (f));
        INFO (f << " Hz");
        CHECK (std::max ({ brightness (x, y - 1.0f), brightness (x, y), brightness (x, y + 1.0f) }) > 0.75f);
        CHECK (brightness (x, y - 45.0f) < 0.45f);
    }
    for (const auto* l : { &drawing.frame->scene, &drawing.frame->glass, &drawing.frame->overlay })
    {
        const auto n = (std::uint32_t) l->getVertices().size();
        CHECK (l->getIndices().size() % 3 == 0);
        for (const auto i : l->getIndices())
            REQUIRE (i < n);
        for (const auto& v : l->getVertices())
        {
            REQUIRE (std::isfinite (v.x));
            REQUIRE (std::isfinite (v.y));
        }
    }
}

TEST_CASE ("Rounded boxes are even inside, also when their ends are half circles", "[render][detail]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    for (const float scale : { 1.0f, 1.5f, 2.0f })
    {
        render::Atlas atlas;
        atlas.build (scale);
        render::Frame frame (atlas);
        frame.begin (scale);
        frame.vignette = frame.bloom = 0.0f;
        const render::Rgba half { 1.0f, 1.0f, 1.0f, 0.4f };
        struct Box
        {
            float x, y, w, h, radius;
        };
        const Box boxes[] { { 10.0f, 10.0f, 70.0f, 27.0f, 13.5f }, { 100.3f, 10.7f, 52.0f, 27.0f, 13.5f }, { 170.0f, 10.0f, 20.0f, 60.0f, 10.0f }, { 10.0f, 80.0f, 90.0f, 40.0f, 11.0f }, { 120.5f, 80.5f, 30.0f, 30.0f, 15.0f } };
        for (const auto& b : boxes)
            frame.overlay.roundedRect (b.x, b.y, b.w, b.h, b.radius, half, half);
        juce::Image image (juce::Image::RGB, (int) (220.0f * scale), (int) (140.0f * scale), true);
        render::SoftwareRenderer software;
        software.render (image, scale, frame);
        for (const auto& b : boxes)
        {
            const auto level = [&] (float x, float y) { return image.getPixelAt ((int) (x * scale), (int) (y * scale)).getBrightness(); };
            const float centre = level (b.x + 0.5f * b.w, b.y + 0.35f * b.h);
            CHECK (centre > 0.2f);
            float least = 1.0f, most = 0.0f;
            for (float y = b.y + 0.15f * b.h; y < b.y + 0.85f * b.h; y += 0.5f / scale) // the middle third, from the top to the bottom, and along the middle
            {
                least = std::min (least, level (b.x + 0.4f * b.w, y));
                most = std::max (most, level (b.x + 0.4f * b.w, y));
            }
            for (float x = b.x + 3.0f; x < b.x + b.w - 3.0f; x += 0.5f / scale)
                for (const float y : { -0.8f, 0.0f, 0.8f })
                {
                    least = std::min (least, level (x, b.y + 0.5f * b.h + y));
                    most = std::max (most, level (x, b.y + 0.5f * b.h + y));
                }
            INFO (b.w << " x " << b.h << " at " << scale << ": from " << least << " to " << most);
            CHECK (most - least < 0.02f);
        }
    }
}

TEST_CASE ("The fonts of the graph hold every sign it writes, at every display scale", "[render]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    for (const float scale : { 1.0f, 1.25f, 1.5f, 2.0f, 3.0f })
    {
        render::Atlas atlas;
        atlas.build (scale);
        CHECK (atlas.builtFor() == scale);
        for (int f = 0; f < render::kNumFonts; ++f)
        {
            for (juce::juce_wchar c = 32; c < 127; ++c)
                CHECK (atlas.glyph (static_cast<render::Font> (f), c) != nullptr);
            for (const juce::juce_wchar c : { 0xb0, 0xb7, 0x2212, 0x221e, 0x2195 })
                CHECK (atlas.glyph (static_cast<render::Font> (f), c) != nullptr);
        }
        CHECK (atlas.width (render::Font::Strong, "1.24 kHz") > 40.0f);
        CHECK (atlas.width (render::Font::Strong, "1.24 kHz") < 80.0f); // logical pixels, whatever the scale
    }
}

TEST_CASE ("The editor opens, draws, remembers its size and preferences, and closes", "[plugin][gui]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    {
        ZygoteEqProcessor proc;
        prepare (proc);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ZygoteEqEditor*> (ed.get());
        REQUIRE (editor != nullptr);
        CHECK (editor->getWidth() == 1200);
        editor->setSize (1340, 780);
        auto o = editor->graph().interaction().options();
        editor->graph().interaction().mouseDoubleClick ({ editor->graph().interaction().state().plane.x (1000.0), 200.0f }, {});
        CHECK (proc.getBandModel().numUsed() == 1);
        const auto image = editor->drawPicture (30);
        CHECK (image.getWidth() == 1340);
        CHECK (image.getHeight() == 780);
        // Something of every part is there: the bar above, the curve, the bar below.
        juce::Colour first = image.getPixelAt (3, 3);
        int different = 0;
        for (int y = 0; y < 780; y += 13)
            for (int x = 0; x < 1340; x += 17)
                different += image.getPixelAt (x, y) != first ? 1 : 0;
        CHECK (different > 3000);
        CHECK (o.piano == false);
        editor->setUserZoom (1.5f);
        CHECK (editor->getTransform().mat00 == Approx (1.5f));
        editor->setScaleFactor (2.0f); // the host's display scale multiplies
        CHECK (editor->getTransform().mat00 == Approx (3.0f));
        editor->setUserZoom (5.0f); // limited to 200 %
        CHECK (editor->getUserZoom() == 2.0f);
        editor->setPalette (ui::Palette::ColourBlindSafe);
        editor->openPresetBrowser();
        CHECK (editor->isBrowserOpen());
        CHECK (editor->graph().interaction().state().plane.left > 300.0f); // the graph makes way
        editor->openPresetBrowser(); // again: closes
        CHECK_FALSE (editor->isBrowserOpen());
        CHECK (editor->graph().interaction().state().plane.left == 0.0f);
        proc.editorBeingDeleted (ed.get());
    }
    {
        ZygoteEqProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ZygoteEqEditor*> (ed.get());
        REQUIRE (editor != nullptr);
        CHECK (editor->getUserZoom() == 2.0f);
        CHECK (editor->getWidth() == 1340);
        CHECK (editor->getHeight() == 780);
        CHECK (editor->graph().interaction().state().colourBlind);
        editor->setPalette (ui::Palette::Standard);
        proc.editorBeingDeleted (ed.get());
    }
}
