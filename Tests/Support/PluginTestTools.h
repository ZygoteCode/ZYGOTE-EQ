#pragma once

#include "PluginProcessor/PluginProcessor.h"
#include "Support/EqTestTools.h"
#include "UI/GraphInteraction.h"
#include "UI/GraphScene.h"

#include <catch2/catch_test_macros.hpp>

#include <functional>

namespace zygote::eq::test
{
/** Presets, favourites and preferences of the user stay untouched while a test runs. */
struct TempFolder
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zygote_eq_test_" + juce::String (juce::Random::getSystemRandom().nextInt()));
    TempFolder() { presets::PresetManager::setRootDirectoryOverride (dir); }
    ~TempFolder()
    {
        presets::PresetManager::setRootDirectoryOverride ({});
        dir.deleteRecursively();
    }
};

inline void setParam (ZygoteEqProcessor& proc, const juce::String& id, double value)
{
    auto* p = proc.getValueTreeState().getParameter (id);
    REQUIRE (p != nullptr);
    p->setValueNotifyingHost (p->convertTo0to1 ((float) value));
}
inline double getParam (ZygoteEqProcessor& proc, const juce::String& id) { return proc.getValueTreeState().getRawParameterValue (id)->load(); }

inline void prepare (ZygoteEqProcessor& proc, double fs = 48000.0, int block = 512)
{
    proc.setPlayConfigDetails (2, 2, fs, block);
    proc.prepareToPlay (fs, block);
}

inline void play (ZygoteEqProcessor& proc, juce::AudioBuffer<float>& buffer, int blocks, const std::function<void (juce::AudioBuffer<float>&, int)>& fill, int serviceEvery = 8)
{
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        fill (buffer, b);
        proc.processBlock (buffer, midi);
        if (serviceEvery > 0 && b % serviceEvery == 0)
            proc.runServiceOnce();
    }
}

/** What the plug-in does to an impulse on one channel (or on both, with signs), after it has settled. */
inline std::vector<double> pluginImpulse (ZygoteEqProcessor& proc, int length, double left = 1.0, double right = 0.0, int outChannel = 0)
{
    constexpr int kBlock = 512;
    juce::AudioBuffer<float> buffer (2, kBlock);
    play (proc, buffer, 60, [] (juce::AudioBuffer<float>& b, int) { b.clear(); }, 1);
    std::vector<double> ir;
    constexpr double kAmplitude = 0.5;
    juce::MidiBuffer midi;
    for (int b = 0; (int) ir.size() < length; ++b)
    {
        buffer.clear();
        if (b == 0)
        {
            buffer.setSample (0, 0, (float) (kAmplitude * left));
            buffer.setSample (1, 0, (float) (kAmplitude * right));
        }
        proc.processBlock (buffer, midi);
        for (int i = 0; i < kBlock; ++i)
            ir.push_back (buffer.getSample (outChannel, i) / kAmplitude);
    }
    return ir;
}

/** The mouse on the graph, without a window. */
struct Hand
{
    using Pt = render::Pt;
    using Mods = ui::GraphInteraction::Mods;

    explicit Hand (ZygoteEqProcessor& p) : proc (p), graph (p)
    {
        graph.clock = [this] { return now; };
        graph.copyText = [this] (const juce::String& t) { clipboard = t; }; // never the one of the user
        graph.copiedText = [this] { return clipboard; };
        graph.setLayout (1200.0f, 700.0f, 46.0f, 40.0f);
    }

    [[nodiscard]] const ui::GraphState& state() const { return graph.state(); }
    [[nodiscard]] const ui::GraphPlane& plane() const { return graph.state().plane; }
    [[nodiscard]] Pt at (double hz, double db) const { return { plane().x (hz), plane().y (db) }; }
    [[nodiscard]] dsp::BandSettings band (int k) const { return proc.getBandModel().get (k); }
    [[nodiscard]] int count() const { return proc.getBandModel().numUsed(); }
    [[nodiscard]] double curveDb (double hz) const { return dsp::makeDesign (proc.getBandModel().read(), proc.getCurrentSampleRate()).magnitudeDb (hz); }

    static Mods mods (bool shift = false, bool ctrl = false, bool alt = false) { return { shift, ctrl, alt, false, false, false }; }
    static Mods with (Mods m, char button)
    {
        m.left = button == 'l';
        m.right = button == 'r';
        m.middle = button == 'm';
        return m;
    }

    void wait (double seconds)
    {
        now += seconds;
        graph.tick();
    }
    void move (Pt p, Mods m = {}) { graph.mouseMove (p, m); }
    void press (Pt p, Mods m = {}, char button = 'l')
    {
        move (p, m);
        graph.mouseDown (p, with (m, button));
    }
    /** Moves the held button in small steps, as a hand does. */
    void drag (Pt from, Pt to, Mods m = {}, int steps = 12)
    {
        for (int i = 1; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps;
            now += 0.008;
            graph.mouseDrag ({ from.x + t * (to.x - from.x), from.y + t * (to.y - from.y) }, with (m, 'l'));
        }
    }
    void release (Pt p, Mods m = {}) { graph.mouseUp (p, m); }
    void pull (Pt from, Pt to, Mods m = {})
    {
        press (from, m);
        drag (from, to, m);
        release (to, m);
        wait (0.02);
    }
    void click (Pt p, Mods m = {}, char button = 'l')
    {
        press (p, m, button);
        release (p, m);
        wait (0.02);
    }
    /** As GraphView passes it on: the second press is left out where the first click has done its work. */
    void doubleClick (Pt p)
    {
        click (p);
        now += 0.1;
        if (! graph.isUsedUp (p))
        {
            press (p);
            release (p);
        }
        graph.mouseDoubleClick (p, with ({}, 'l'));
        wait (0.02);
    }
    /** Steps of the wheel, then a pause that ends the gesture. */
    void wheel (Pt p, float notches, Mods m = {})
    {
        move (p, m);
        for (int i = 0; i < (int) std::abs (notches); ++i)
        {
            now += 0.03;
            graph.mouseWheel (p, notches > 0.0f ? 1.0f : -1.0f, m);
        }
        wait (1.0);
    }
    bool key (int code, juce::ModifierKeys m = {}, juce::juce_wchar text = 0) { return graph.keyPressed (juce::KeyPress (code, m, text)); }
    [[nodiscard]] Pt hud (ui::HudKind kind) const
    {
        for (const auto& i : state().hudItems)
            if (i.kind == kind)
                return { state().hudBox.getX() + i.box.getCentreX(), state().hudBox.getY() + i.box.getCentreY() };
        FAIL ("the read-out has no such value");
        return {};
    }
    [[nodiscard]] Pt wheelItem (ui::WheelAction action, int value = 0) const
    {
        using W = ui::WheelShape;
        for (const auto& i : state().wheelItems)
            if (i.action == action && (action != ui::WheelAction::Shape && action != ui::WheelAction::Placement ? true : i.value == value))
            {
                const float a = 0.5f * (i.from + i.to), r = i.ring == 0 ? 0.5f * (W::inner + W::middle) : 0.5f * (W::outerFrom + W::outer);
                return { state().wheelAt.x + r * std::cos (a), state().wheelAt.y + r * std::sin (a) };
            }
        FAIL ("the menu has no such item");
        return {};
    }

    ZygoteEqProcessor& proc;
    juce::String clipboard;
    double now = 10.0;
    ui::GraphInteraction graph;
};

/** The picture of the graph after everything has settled. */
struct Drawing
{
    explicit Drawing (ZygoteEqProcessor& p) : scene (p)
    {
        atlas.build (1.0f);
        frame = std::make_unique<render::Frame> (atlas);
    }
    void settle (const ui::GraphState& s, int frames = 120)
    {
        for (int i = 0; i < frames; ++i)
            scene.frame (now += 1.0 / 60.0, s, *frame, 1.0f);
    }
    render::Atlas atlas;
    std::unique_ptr<render::Frame> frame;
    ui::GraphScene scene;
    double now = 1.0;
};

} // namespace zygote::eq::test
