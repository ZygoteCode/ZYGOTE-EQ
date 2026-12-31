#pragma once

#include "DSP/Advice/Duel.h"
#include "PluginProcessor/PluginProcessor.h"
#include "UI/GraphState.h"

#include <functional>
#include <memory>
#include <vector>

namespace zygote::eq::ui
{
/** Everything the mouse and the keyboard do on the graph (docs/GRAPH_EQ.md section 3). Message thread. It knows
    nothing of windows: the view forwards the events, publishes state() to the thread that draws and opens the
    text field when asked, so every gesture can be tested without a screen. */
class GraphInteraction
{
public:
    struct Mods
    {
        bool shift = false, ctrl = false, alt = false;
        bool left = false, right = false, middle = false;
    };
    using Pt = render::Pt;

    explicit GraphInteraction (ZygoteEqProcessor& processor);
    ~GraphInteraction();

    /** The graph fills the window between the two bars; the level meters take the right edge. */
    void setLayout (float width, float height, float topBar, float bottomBar);
    /** Room at the left for the preset browser: the graph makes way. */
    void setSidePanel (float width);
    [[nodiscard]] const GraphState& state() const noexcept { return s; }

    // ---- mouse ---------------------------------------------------------------------------------
    void mouseMove (Pt p, Mods m);
    void mouseDown (Pt p, Mods m);
    void mouseDrag (Pt p, Mods m);
    void mouseUp (Pt p, Mods m);
    void mouseDoubleClick (Pt p, Mods m);
    void mouseExit();
    /** notches: up is positive. */
    void mouseWheel (Pt p, float notches, Mods m);
    bool keyPressed (const juce::KeyPress& key);
    [[nodiscard]] juce::MouseCursor::StandardCursorType cursor() const noexcept;

    /** The click before did its work there and then: the second one of a double-click has nothing to do. */
    [[nodiscard]] bool isUsedUp (Pt p) const { return clock() - usedUpAt < 0.7 && std::hypot (p.x - usedUpPlace.x, p.y - usedUpPlace.y) < 6.0f; }

    /** About 60 times a second: follows the parameters, places the read-out, refreshes the findings. */
    void tick();

    // ---- commands (bars, menus) ----------------------------------------------------------------
    void setOptions (const GraphOptions& o);
    [[nodiscard]] const GraphOptions& options() const noexcept { return s.options; }
    void setColourBlind (bool on);
    void setSketchMode (bool on);
    void setHelp (bool on);
    void setAssist (bool on);
    void setMatchOverlay (std::vector<float> hz, std::vector<float> db);
    /** over: how much the other instance covers this one at each frequency, 0 .. 1. */
    void setExternalSpectrum (juce::String name, std::vector<float> hz, std::vector<float> db, std::vector<float> over = {});
    void setLearning (juce::String text);
    void setNotice (const juce::String& text, double seconds = 2.2);
    void setDelta (bool on);
    [[nodiscard]] bool isDelta() const noexcept { return s.listening.mode == dsp::Listening::Mode::Delta; }
    /** Keeps the spectrum of this moment as a dashed line, or takes it away. */
    void keepSpectrum (bool on);
    // ---- advice (GraphAdvice.cpp) --------------------------------------------------------------
    /** Tries settings on the last seconds of sound and proposes the bands that help. */
    void askAdvice();
    /** Proposes the bands that bring the sound closer to a signature. */
    void askSignature (const juce::String& name);
    /** Asks for the better of two sounds, up to a dozen times, and proposes the curve that comes out. */
    void askDuel();
    /** Learns a signature from finished tracks. */
    void learnSignature (const juce::String& name, const juce::StringArray& files);
    /** Shows where the average spectrum of a signature lies; an empty name takes it away. */
    void showSignature (const juce::String& name);
    [[nodiscard]] bool isOffering() const noexcept { return s.offer.on; }
    /** Keeps the proposed bands that were not dropped, as one step of the undo history. */
    void keepOffer();
    /** Takes the proposal (or the question, or the job behind it) away. */
    void closeOffer();

    void setRange (float db);      // 3, 6, 12, 18 or 30 dB
    void resetView();
    void selectAll();
    void deselect();
    void select (int band, bool add = false);
    [[nodiscard]] std::vector<int> selection() const;
    void removeSelection();
    void copySelection (bool cut);
    void paste();
    void duplicateSelection();
    void undo();
    void redo();
    void clearAll();
    void openWheel (Pt at, int band);

    /** Asks the view for a text field: where, what it starts with, what to do with the answer. */
    std::function<void (juce::Rectangle<float>, juce::String, std::function<void (juce::String)>)> onType;
    /** A right-click on a value of the read-out: MIDI learn and the like. */
    std::function<void (juce::String parameterId, juce::Rectangle<float>)> onParameterMenu;
    /** The region of the match was changed on the graph. */
    std::function<void()> onMatchChanged;
    /** The picture has to be drawn again. */
    std::function<void()> onChange;
    /** Width of a text (the view measures with the fonts of the picture). */
    std::function<float (render::Font, const juce::String&)> measure;
    /** Seconds, monotonic (tests replace it). */
    std::function<double()> clock;
    /** The clipboard; a test brings its own. */
    std::function<void (const juce::String&)> copyText = [] (const juce::String& t) { juce::SystemClipboard::copyTextToClipboard (t); };
    std::function<juce::String()> copiedText = [] { return juce::SystemClipboard::getTextFromClipboard(); };
    /** The spectrum of the output as shown: frequencies and dB. */
    std::function<void (std::vector<float>&, std::vector<float>&)> spectrum;

    /** Where the point of a band is. */
    [[nodiscard]] Pt nodeAt (int band) const noexcept;
    [[nodiscard]] Pt edgeAt (int band, bool high) const noexcept;
    [[nodiscard]] Pt rangeAt (int band) const noexcept;
    /** Where the point of a proposed band is. */
    [[nodiscard]] Pt offerAt (int item) const noexcept;
    /** The shape a new band gets at a place. */
    [[nodiscard]] dsp::BandSettings bandFor (Pt p) const noexcept;
    /** "2.5k -3 1.4": frequency, gain, Q, in this order or marked by their units. */
    static bool parsePoint (const juce::String& text, dsp::BandSettings& b);

private:
    enum class Drag
    {
        None,
        Bands,
        LowEdge,
        HighEdge,
        Range,
        Threshold,
        Full,
        DetectLow,
        DetectHigh,
        MatchLow,
        MatchHigh,
        Rubber,
        Frequency, // the axis: zoom and pan
        Gain,      // the axis: range
        Hud,
        Listen,
        Wheel,     // the round menu, right button held
        Sketch,
        Output,
        Input
    };
    struct Hit
    {
        Part part = Part::None;
        int band = -1, item = -1;
        bool operator== (const Hit&) const = default;
    };

    [[nodiscard]] Hit hitTest (Pt p) const;
    /** The lines and sides of the zone of a dynamic band. */
    [[nodiscard]] Part zoneAt (int band, Pt p) const;
    [[nodiscard]] juce::Rectangle<float> zoneBox (int band) const;
    /** Is the hand on (or drag) something that belongs to one band? */
    [[nodiscard]] static bool belongsToBand (Part part) noexcept;
    [[nodiscard]] bool dragsBand() const noexcept;
    void applyHover (Hit h, Pt p);
    void refreshBands();
    void showEverything();
    [[nodiscard]] bool canAsk (int places);
    /** Puts bands into the free places, from the first one on. */
    static void place (std::array<dsp::BandSettings, (std::size_t) dsp::kNumBands>& bands, const std::vector<dsp::BandSettings>& more);
    void chooseDetection (int band, dsp::BandDetection next);
    [[nodiscard]] std::vector<int> grouped() const;
    void updateFocus (double now);
    void placeHud();
    void updateHint();
    void updatePeaks (Pt p);
    void updateFindings (double now);
    void showFindings (const dsp::Advice& advice);
    void changed();

    void put (int band, params::Field f, double value);
    void finish (const juce::String& name); // ends the open gestures as one undo step
    void beginBandDrag (Pt p, int band);
    void dragBands (Pt p, Mods m);
    int create (const dsp::BandSettings& b, const juce::String& name);
    void changeQ (const std::vector<int>& which, double factor);
    void moveThreshold (const std::vector<int>& which, int leader, double db);
    void moveFull (const std::vector<int>& which, double db);
    void moveDetection (const std::vector<int>& which, bool high, float pixels);
    void toggleSpectral (const std::vector<int>& which, dsp::BandSpectral mode);
    void swapQuietAndLoud (const std::vector<int>& which);
    void useNewDynamics (const std::vector<int>& which);
    void renew (int band);
    void useUp(); // this click has done its work
    /** The second click of a double-click belongs to the value of the first one, also when the row has moved under the mouse. */
    [[nodiscard]] int sameValue (Pt p, int item) const;
    void cycleListening (int band);
    void changeInput (double db);
    // Advice.
    void followAdvice();                 // every tick: progress and results
    void placeOffer();
    void hearOffer (bool after);
    void runOffer (GraphOffer::Action action);
    void toggleOffer (int item);
    void showOffer (juce::String title, juce::String detail, std::vector<GraphOffer::Item> items, double trimDb);
    void showAdvice (const dsp::Advice& advice, const juce::String& signature);
    void nextQuestion();
    void hearDuel (bool a);
    void endDuel();
    [[nodiscard]] double trimOf (const std::vector<dsp::BandSettings>& bands) const;
    void stepSlope (const std::vector<int>& which, int steps);
    void setShape (const std::vector<int>& which, dsp::BandShape shape);
    [[nodiscard]] std::vector<int> targets (int band) const; // the selection when the band belongs to it
    [[nodiscard]] double effectiveQ (int band) const noexcept;
    [[nodiscard]] double curveNear (Pt p) const noexcept;
    void hudWheel (int item, float notches, bool fine);
    void hudClick (int item, Pt p);
    void hudType (int item);
    void adjust (HudKind kind, double steps, bool fine);
    void wheelMove (Pt p);
    void wheelRun (int item);
    void closeWheel();
    void buildWheel();
    void finishSketch();
    void listen (const dsp::Listening& l);
    void growRange (double db);
    [[nodiscard]] dsp::BandSettings bandFromPeak (double hz) const;
    void runMark (int mark);

    ZygoteEqProcessor& processor;
    params::BandModel& model;
    GraphState s;
    dsp::EqParameters now;     // the parameters as last read
    dsp::EqDesign design;
    double designRate = 0.0;

    Drag drag = Drag::None;
    Pt start, last;
    float offX = 0.0f, offY = 0.0f, offQ = 0.0f;
    bool moved = false, altLock = false, altHorizontal = true, selectedOnPress = false, created = false, pressAlt = false, pressCtrl = false, pressShift = false;
    int primary = -1, dragBand = -1, dragItem = -1;
    std::vector<int> group;                       // the bands a drag moves: chosen when it begins
    HudKind dragKind = HudKind::Frequency, wheelKind = HudKind::Frequency, clickedKind = HudKind::Frequency;
    bool hudTurns = false; // the open turn of the wheel is one on the read-out
    std::array<dsp::BandSettings, (std::size_t) dsp::kNumBands> clickedBefore, clickedEarlier; // before the last click on the read-out, and before the one before it
    Pt clickedPlace;
    dsp::EqParameters lookedOn;
    double clickedAt = -10.0, usedUpAt = -10.0; // usedUpAt: a click that did its work there and then; its double-click must not fall through
    std::uint64_t lookedAt = ~0ull;
    Pt usedUpPlace;
    bool staleLook = false;
    dsp::EqDesign heard;                          // while a proposal plays
    Hit hover;
    std::array<dsp::BandSettings, (std::size_t) dsp::kNumBands> before;
    std::array<std::uint32_t, (std::size_t) dsp::kNumBands> open {};
    double outputBefore = 0.0, inputBefore = 0.0, closeAt = 0.0, lingerUntil = 0.0, createdAt = -10.0;
    juce::String closeName;
    float slopeNotches = 0.0f, rangeNotches = 0.0f, hudNotches = 0.0f;
    double lowBefore = 10.0, highBefore = 30000.0, anchorHz = 1000.0;
    float rangeBefore = 12.0f;
    bool wheelByHold = false, listenByMouse = false;
    Hit wheelHit; // what the wheel turns while the mouse stands still
    Pt wheelPos;
    int hudPlace = 0; // where the read-out stands around its point
    float sidePanel = 0.0f;
    Pt wheelPress;

    std::unique_ptr<dsp::Duel> duel;
    dsp::Signature::Levels heardLevels {};   // average levels of the sound the advice was given on
    double offerTrim = 0.0, heardTrim = 0.0; // of all the proposed bands together; of those that are heard
    double askedOn = 0.0;                    // seconds of sound the question was put on
    bool offersZero = false, takesZero = false, hearsA = true;
    dsp::EqParameters offeredOn;             // the parameters the preview was made from

    std::vector<GraphMark> findings;
    GraphMark peak;
    bool peakOn = false;
    double nextFindings = 0.0, lookBegan = 0.0, lookTook = 0.0;
};

} // namespace zygote::eq::ui
