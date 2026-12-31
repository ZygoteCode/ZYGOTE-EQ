// A film of the graph being played with the mouse, for the documents: every move goes through the gestures a hand
// uses, the picture is the one of the processor renderer (nothing is read from a screen), the pointer is drawn on
// top. The pictures go straight into ffmpeg (found on the PATH).

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <cstdio>
#include <functional>

using namespace zygote::eq;

namespace
{
class Film
{
public:
    using Pt = render::Pt;
    using Mods = ui::GraphInteraction::Mods;
    static constexpr int kRate = 30;

    Film (ZygoteEqProcessor& p, ZygoteEqEditor& e, std::function<void (double)> music, std::function<void (double)> voice, FILE* pipe, float pictureScale)
        : processor (p), editor (e), mouse (e.graph().interaction()), play (std::move (music)), speak (std::move (voice)), out (pipe), scale (pictureScale)
    {
        mouse.clock = [this] { return now; };
        hand = { 0.62f * (float) e.getWidth(), 0.80f * (float) e.getHeight() };
    }

    void run()
    {
        const auto& plane = mouse.state().plane;
        const auto at = [&plane] (double hz, double db) { return Pt { plane.x (hz), plane.y (db) }; };

        hold (0.9);
        // A bell in the lows: double-click, drag, wheel.
        doubleClick (at (150.0, 2.5));
        pull (at (150.0, 2.5), at (105.0, 4.4), 0.8, "drag: frequency and gain");
        wheel (-1, 4, "wheel: width");
        wheel (1, 3, "wheel: width");
        // Air: a double-click near the end is a shelf.
        doubleClick (at (13500.0, 1.2));
        pull (at (13500.0, 1.2), at (9000.0, 1.9), 0.7, "drag");
        // The rumble: low on the left, a cut; the wheel makes it steeper.
        doubleClick (at (30.0, -6.0));
        wheel (1, 3, "wheel: slope");
        // The resonance: its peak in the spectrum is pulled down.
        auto peak = strongest (2550.0);
        glide (peak, 0.7);
        hold (0.35);
        peak = strongest (2550.0);
        const double peakHz = plane.hz (peak.x);
        pull (peak, { peak.x, peak.y + 96.0f }, 0.9, "pull a peak of the spectrum down");
        hold (0.5);
        // The curve itself can be pulled.
        const double here = curveDb (620.0);
        pull (at (620.0, here), at (560.0, here - 3.4), 0.9, "pull the curve: a new band");
        hold (0.3);
        // The arrow of the bass band: it now moves with the music.
        const int bass = nearest (105.0);
        glide (mouse.nodeAt (bass), 0.6);
        click();
        const auto arrow = mouse.rangeAt (bass);
        pull (arrow, { arrow.x, arrow.y + 92.0f }, 0.9, "arrow: how far it moves with the music");
        hold (0.9);
        // Its line on the spectrum: from there on it acts.
        const auto line = find (ui::Part::Threshold, mouse.nodeAt (bass).x + 16.0f);
        pull (line, { line.x, line.y + 34.0f }, 0.8, "line on the spectrum: when it acts");
        hold (1.2);
        // The round menu.
        const auto cut = mouse.nodeAt (nearest (560.0));
        glide (cut, 0.6);
        rightButton (cut);
        overShape (dsp::BandShape::HighShelf);
        overShape (dsp::BandShape::Tilt);
        overShape (dsp::BandShape::Notch);
        overShape (dsp::BandShape::Bell);
        press();
        release();
        hold (0.3);
        // Only what stands out of the sound moves.
        const auto peakBand = mouse.nodeAt (nearest (peakHz));
        glide (peakBand, 0.6);
        rightButton (peakBand);
        overAction (ui::WheelAction::Spectral);
        press();
        release();
        say ("spectral: only what stands out moves");
        hold (1.5);
        // Everything together.
        glide ({ plane.x (60.0), plane.y (9.6) }, 0.5);
        pull ({ plane.x (60.0), plane.y (9.6) }, { plane.x (14000.0), plane.y (-9.0) }, 0.8, "box: select");
        const auto air = mouse.nodeAt (nearest (9000.0));
        pull (air, { air.x, air.y - 34.0f }, 0.8, "drag one: all of them");
        hold (0.4);
        mouse.deselect();
        // A drawing.
        say ("D: draw");
        mouse.setSketchMode (true);
        const auto wave = [&] (double t) { return at (170.0 * std::pow (5200.0 / 170.0, t), 4.6 * std::sin (6.6 * t + 0.3) * (1.0 - 0.35 * t)); };
        glide (wave (0.0), 0.6);
        press();
        for (int i = 1; i <= 48; ++i)
        {
            hand = wave (i / 48.0);
            mouse.mouseDrag (hand, held());
            say ("D: draw");
            picture();
        }
        release();
        mouse.setSketchMode (false);
        hold (0.6);
        glide ({ hand.x + 70.0f, hand.y + 120.0f }, 0.6);
        hold (0.8);
        // A voice with faults, and somebody who listens.
        mouse.selectAll();
        say ("Ctrl + A, Delete");
        hold (0.3);
        mouse.removeSelection();
        hold (0.5);
        play = speak;
        processor.getAdvice().forgetHeard();
        play (16.0);
        hold (0.8);
        say ("Advise");
        mouse.askAdvice();
        for (int i = 0; i < 400 && ! ready(); ++i)
        {
            if (i < 30)
                picture();
            else
                juce::Thread::sleep (20);
            mouse.tick();
        }
        say ("what would help: you hear it already");
        hold (1.6);
        if (! mouse.state().offer.items.empty())
        {
            glide (mouse.offerAt (0), 0.7);
            hold (1.0);
        }
        press (ui::GraphOffer::Action::Before, "before");
        hold (0.8);
        press (ui::GraphOffer::Action::After, "after, just as loud");
        hold (0.9);
        press (ui::GraphOffer::Action::Keep, "keep: ordinary bands");
        hold (1.6);
    }

private:
    Mods held() const
    {
        Mods m;
        m.left = down;
        return m;
    }
    double curveDb (double hz) const { return dsp::makeDesign (processor.getBandModel().read(), processor.getCurrentSampleRate()).magnitudeDb (hz); }
    int nearest (double hz) const
    {
        const auto p = processor.getBandModel().read();
        int best = 0;
        double distance = 1.0e9;
        for (int k = 0; k < dsp::kNumBands; ++k)
            if (const auto& b = p.bands[(std::size_t) k]; b.used && std::abs (std::log2 (b.frequency / hz)) < distance)
            {
                distance = std::abs (std::log2 (b.frequency / hz));
                best = k;
            }
        return best;
    }
    /** The highest point of the spectrum near a frequency. */
    Pt strongest (double hz) const
    {
        std::vector<float> f, db;
        if (mouse.spectrum)
            mouse.spectrum (f, db);
        const auto& s = mouse.state();
        Pt best { s.plane.x (hz), s.plane.bottom() };
        for (std::size_t i = 0; i < f.size() && i < db.size(); ++i)
            if (std::abs (std::log2 (f[i] / hz)) < 0.12)
                if (const float y = s.plane.ySpectrum (db[i] + s.options.lift (f[i])); y < best.y)
                    best = { s.plane.x (f[i]), y };
        return best;
    }

    [[nodiscard]] bool ready() const { return mouse.state().offer.on && mouse.state().offer.progress < 0.0f; }
    /** Where a part of the graph can be grabbed on a vertical line. */
    Pt find (ui::Part part, float x)
    {
        const auto& plane = mouse.state().plane;
        float first = -1.0f, last = -1.0f;
        for (float y = plane.top; y < plane.bottom(); y += 1.0f)
        {
            mouse.mouseMove ({ x, y }, {});
            if (mouse.state().hoverPart == part)
            {
                first = first < 0.0f ? y : first;
                last = y;
            }
        }
        mouse.mouseMove (hand, {});
        return first < 0.0f ? hand : Pt { x, 0.5f * (first + last) };
    }
    void press (ui::GraphOffer::Action action, const juce::String& what)
    {
        for (const auto& b : mouse.state().offer.buttons)
            if (b.action == action)
            {
                const auto c = b.box.getCentre();
                glide ({ c.x, c.y }, 0.55);
                hold (0.1);
                say (what);
                click();
                return;
            }
    }

    void say (const juce::String& text)
    {
        label = text;
        labelUntil = now + 0.9;
    }
    void hold (double seconds)
    {
        for (int i = 0; i < juce::roundToInt (seconds * kRate); ++i)
            picture();
    }
    void glide (Pt to, double seconds)
    {
        const auto from = hand;
        const int steps = std::max (2, juce::roundToInt (seconds * kRate));
        for (int i = 1; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps, e = t * t * (3.0f - 2.0f * t);
            hand = { from.x + e * (to.x - from.x), from.y + e * (to.y - from.y) };
            if (down)
                mouse.mouseDrag (hand, held());
            else
                mouse.mouseMove (hand, {});
            picture();
        }
    }
    void press()
    {
        down = true;
        rippleAt = now;
        mouse.mouseDown (hand, held());
    }
    void release()
    {
        down = false;
        mouse.mouseUp (hand, {});
    }
    void click()
    {
        press();
        picture();
        release();
        hold (0.15);
    }
    void doubleClick (Pt p)
    {
        glide (p, 0.7);
        hold (0.15);
        say ("double-click");
        press();
        picture();
        release();
        picture();
        press();
        release();
        mouse.mouseDoubleClick (hand, held());
        hold (0.55);
    }
    void pull (Pt from, Pt to, double seconds, const juce::String& what)
    {
        if (std::hypot (hand.x - from.x, hand.y - from.y) > 2.0f)
            glide (from, 0.55);
        say (what);
        press();
        picture();
        glide (to, seconds);
        labelUntil = now + 0.4;
        release();
        hold (0.25);
    }
    void wheel (int direction, int notches, const juce::String& what)
    {
        for (int i = 0; i < notches; ++i)
        {
            say (what);
            turned = now;
            turn = direction;
            mouse.mouseWheel (hand, (float) direction, {});
            hold (0.13);
        }
        hold (0.35);
    }
    void rightButton (Pt p)
    {
        say ("right button: shapes and the rest");
        Mods m;
        m.right = true;
        rippleAt = now;
        mouse.mouseDown (p, m);
        picture();
        mouse.mouseUp (p, {});
        hold (0.5);
    }
    void overShape (dsp::BandShape shape)
    {
        using W = ui::WheelShape;
        const auto& s = mouse.state();
        for (const auto& i : s.wheelItems)
            if (i.action == ui::WheelAction::Shape && i.value == static_cast<int> (shape))
            {
                const float a = 0.5f * (i.from + i.to), r = 0.5f * (W::inner + W::middle);
                glide ({ s.wheelAt.x + r * std::cos (a), s.wheelAt.y + r * std::sin (a) }, 0.3);
                hold (0.38);
                return;
            }
    }

    void overAction (ui::WheelAction action)
    {
        using W = ui::WheelShape;
        const auto& s = mouse.state();
        for (const auto& i : s.wheelItems)
            if (i.action == action)
            {
                const float a = 0.5f * (i.from + i.to), r = 0.5f * (W::middle + W::outer);
                glide ({ s.wheelAt.x + r * std::cos (a), s.wheelAt.y + r * std::sin (a) }, 0.4);
                hold (0.4);
                return;
            }
    }

    void picture()
    {
        play (1.0 / kRate);
        now += 1.0 / kRate;
        auto image = editor.drawPicture (2, scale);
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (scale));
            if (const double age = now - rippleAt; age < 0.35)
            {
                const float r = 6.0f + 60.0f * (float) age;
                g.setColour (juce::Colours::white.withAlpha ((float) (0.55 * (1.0 - age / 0.35))));
                g.drawEllipse (hand.x - r, hand.y - r, 2.0f * r, 2.0f * r, 2.0f);
            }
            if (const double left = labelUntil - now; left > 0.0 && label.isNotEmpty())
            {
                const float alpha = (float) std::min (1.0, left / 0.25);
                const juce::Font font (juce::FontOptions (16.0f));
                const float w = juce::GlyphArrangement::getStringWidth (font, label) + 26.0f;
                // Where it covers neither the read-out nor the round menu nor the card of the advice.
                const auto& s = mouse.state();
                auto box = juce::Rectangle<float> (w, 30.0f);
                for (const float y : { (float) editor.getHeight() - 96.0f, 88.0f, 0.5f * (float) editor.getHeight() })
                {
                    box = box.withCentre ({ 0.5f * (float) editor.getWidth(), y });
                    const auto wheelBox = juce::Rectangle<float> (360.0f, 380.0f).withCentre ({ s.wheelAt.x, s.wheelAt.y });
                    if (! (s.hud && box.intersects (s.hudBox)) && ! (s.wheel && box.intersects (wheelBox)) && ! (s.offer.on && box.intersects (s.offer.box)))
                        break;
                }
                g.setColour (juce::Colour (0xff0c1018).withAlpha (0.86f * alpha));
                g.fillRoundedRectangle (box, 15.0f);
                g.setColour (juce::Colours::white.withAlpha (0.92f * alpha));
                g.setFont (font);
                g.drawText (label, box, juce::Justification::centred, false);
            }
            juce::Path arrow;
            arrow.startNewSubPath (0.0f, 0.0f);
            for (const auto& [x, y] : { std::pair { 0.0f, 17.0f }, { 4.1f, 13.2f }, { 6.8f, 19.4f }, { 9.6f, 18.2f }, { 6.9f, 12.1f }, { 12.4f, 12.1f } })
                arrow.lineTo (x, y);
            arrow.closeSubPath();
            arrow.applyTransform (juce::AffineTransform::scale (1.15f).translated (hand.x, hand.y));
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.strokePath (arrow, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
            g.setColour (juce::Colours::white);
            g.fillPath (arrow);
            if (now - turned < 0.13)
            {
                // The wheel turns: a chevron next to the pointer.
                const float x = hand.x + 25.0f, y = hand.y + 9.0f, d = turn > 0 ? -5.0f : 5.0f;
                juce::Path chevron;
                chevron.startNewSubPath (x - 6.0f, y);
                chevron.lineTo (x, y + d);
                chevron.lineTo (x + 6.0f, y);
                g.strokePath (chevron, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        const juce::Image::BitmapData data (image, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < data.height; ++y)
            std::fwrite (data.getLinePointer (y), 1, (std::size_t) (3 * data.width), out);
        ++pictures;
    }

    ZygoteEqProcessor& processor;
    ZygoteEqEditor& editor;
    ui::GraphInteraction& mouse;
    std::function<void (double)> play, speak;
    FILE* out;
    float scale;
    Pt hand;
    bool down = false;
    double now = 10.0, rippleAt = -10.0, labelUntil = 0.0, turned = -10.0;
    int turn = 1, pictures = 0;
    juce::String label;
};
} // namespace

int makeFilm (ZygoteEqProcessor& processor, ZygoteEqEditor& editor, std::function<void (double)> music, std::function<void (double)> voice, const juce::File& out, float scale)
{
    const int w = juce::roundToInt (scale * (float) editor.getWidth()), h = juce::roundToInt (scale * (float) editor.getHeight());
    const auto command = "ffmpeg -loglevel error -y -f rawvideo -pix_fmt bgr24 -s " + juce::String (w) + "x" + juce::String (h) + " -r " + juce::String (Film::kRate)
                         + " -i - -c:v libx264 -preset slow -crf 17 -pix_fmt yuv420p -movflags +faststart \"" + out.getFullPathName() + "\"";
    FILE* pipe = _popen (command.toRawUTF8(), "wb");
    if (pipe == nullptr)
        return 1;
    Film (processor, editor, std::move (music), std::move (voice), pipe, scale).run();
    return _pclose (pipe);
}
