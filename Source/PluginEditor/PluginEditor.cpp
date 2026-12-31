#include "PluginEditor/PluginEditor.h"

#include "Parameters/ValueText.h"

#include <cmath>

namespace zygote::eq
{
using namespace ui;

namespace
{
    constexpr int kTopBar = 46, kBottomBar = 40, kMinWidth = 900, kMinHeight = 480, kMaxWidth = 3840, kMaxHeight = 2160;
    const char* const kSlotNames[] { "A", "B", "C" };

    juce::String milliseconds (int samples, double fs) { return text::milliseconds (1000.0 * samples / std::max (1.0, fs)); }
} // namespace

ZygoteEqEditor::ZygoteEqEditor (ZygoteEqProcessor& p)
    : AudioProcessorEditor (p), processor (p), view (p), presetBar (p.getPresetManager(), p.getValueTreeState())
{
    const auto settings = loadUiSettings();
    applyPalette (settings.getProperty ("palette", {}).toString() == "colourblind" ? Palette::ColourBlindSafe : Palette::Standard);
    look.applyColours();
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (view);
    view.setBars (kTopBar, kBottomBar);
    for (auto* c : std::initializer_list<juce::Component*> { &presetBar, &undoButton, &redoButton, &slotButtons[0], &slotButtons[1], &slotButtons[2], &morphStrip,
                                                             &helpButton, &sizeButton, &menuButton, &phaseButton, &analyserButton, &characterButton, &modelButton,
                                                             &sketchButton, &assistButton, &adviceButton, &matchButton, &deltaButton, &pianoButton, &scaleButton, &gainButton,
                                                             &outputButton, &bypassButton })
        addAndMakeVisible (c);

    auto& mouse = view.interaction();
    // ---- above the graph
    presetBar.onBrowse = [this] { openPresetBrowser(); };
    undoButton.setTooltip ("Undo (Ctrl+Z). Right-click: the history.");
    redoButton.setTooltip ("Redo (Ctrl+Y). Right-click: the history.");
    undoButton.onClick = [&mouse] { mouse.undo(); };
    redoButton.onClick = [&mouse] { mouse.redo(); };
    undoButton.onRightClick = [this] { showHistory (true); };
    redoButton.onRightClick = [this] { showHistory (false); };
    for (int s = 0; s < 3; ++s)
    {
        auto& b = slotButtons[(std::size_t) s];
        b.setBold (true);
        b.setTooltip (juce::String ("Curve ") + kSlotNames[s] + ". Right-click: copy, store, match the levels.");
        b.onClick = [this, s] {
            processor.selectSlot (s);
            refreshBars();
        };
        b.onRightClick = [this, s] { showSlotMenu (s); };
    }
    morphStrip.setMargin (15.0f);
    morphStrip.onBegin = [this] { processor.beginMorph(); };
    morphStrip.onMove = [this] (double position) { processor.morphTo (position); };
    morphStrip.onEnd = [this] { processor.endMorph(); };
    helpButton.setTooltip ("Every gesture of the graph (H)");
    helpButton.setBold (true);
    helpButton.onClick = [&mouse] { mouse.setHelp (! mouse.state().help); };
    sizeButton.setTooltip ("Size of the window");
    sizeButton.onClick = [this] {
        juce::PopupMenu m;
        struct Size
        {
            const char* name;
            int w, h;
        };
        for (const auto& z : { Size { "Compact", 960, 540 }, Size { "Normal", 1200, 700 }, Size { "Large", 1560, 900 }, Size { "Very large", 1920, 1060 } })
            m.addItem (juce::String (z.name) + "  (" + juce::String (z.w) + " x " + juce::String (z.h) + ")", true, getWidth() == z.w && getHeight() == z.h, [this, z] { setSize (z.w, z.h); });
        m.addItem ("Fill the screen", true, false, [this] {
            if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
            {
                const auto a = d->userArea.toFloat() / std::max (0.1f, hostScale * userZoom);
                setSize (juce::jlimit (kMinWidth, kMaxWidth, (int) a.getWidth() - 24), juce::jlimit (kMinHeight, kMaxHeight, (int) a.getHeight() - 80));
            }
        });
        show (m, sizeButton);
    };
    menuButton.setTooltip ("Appearance and settings");
    menuButton.onClick = [this] { showMainMenu(); };

    // ---- below it
    for (auto* b : { &phaseButton, &analyserButton, &characterButton, &modelButton, &adviceButton, &matchButton, &gainButton })
        b->setHasMenu (true);
    phaseButton.setTooltip ("Phase: zero latency, natural or linear");
    phaseButton.onClick = [this] { showPhaseMenu(); };
    analyserButton.setTooltip ("Spectrum: what is shown and how");
    analyserButton.onClick = [this] { showAnalyserMenu(); };
    characterButton.setTooltip ("Analog-style saturation after the curve; the wheel sets the drive");
    characterButton.onClick = [this] { showCharacterMenu(); };
    characterButton.onStep = [this] (double steps, bool fine) { stepGlobal (params::id::drive, steps * (fine ? 0.1 : 0.5), 0.0, 24.0, 0.1); };
    characterButton.onStepsDone = [this] { processor.getBandModel().closeUndoStep ("Character drive"); };
    modelButton.setTooltip ("How neighbouring bands add up");
    modelButton.onClick = [this] { showModelMenu(); };
    sketchButton.setTooltip ("Draw the curve by hand (D): bands follow the stroke");
    sketchButton.onClick = [&mouse] { mouse.setSketchMode (! mouse.state().sketchMode); };
    assistButton.setTooltip ("Keeps listening and marks what stands in the way on the graph; click a mark to correct it");
    assistButton.onClick = [&mouse] { mouse.setAssist (! mouse.options().assist); };
    adviceButton.setTooltip ("Tries settings on what you have just played and proposes what helps; learns your sound and your taste");
    adviceButton.onClick = [this] { showAdviceMenu(); };
    matchButton.setTooltip ("Match the spectrum of a reference");
    matchButton.onClick = [this] { showMatchMenu(); };
    deltaButton.setTooltip ("Hear only what the equalizer changes");
    deltaButton.onClick = [&mouse] { mouse.setDelta (! mouse.isDelta()); };
    pianoButton.setTooltip ("Piano keys under the graph");
    pianoButton.onClick = [this] { setOption ([] (GraphOptions& o) { o.piano = ! o.piano; }); };
    scaleButton.setTooltip ("Strength of the whole curve, 0 to 200 %: wheel or drag, double-click for 100 %");
    scaleButton.onStep = [this] (double steps, bool fine) { stepGlobal (params::id::scale, steps * (fine ? 0.01 : 0.05), 0.0, 2.0, 0.01); };
    scaleButton.onStepsDone = [this] { processor.getBandModel().closeUndoStep ("Curve strength"); };
    scaleButton.onReset = [this] {
        processor.getBandModel().changeGlobal (params::id::scale, 1.0);
        processor.getBandModel().closeUndoStep ("Curve strength");
    };
    gainButton.setTooltip ("Keeps the loudness while the curve changes");
    gainButton.onClick = [this] { showGainMenu(); };
    outputButton.setTooltip ("Output gain: wheel or drag, double-click for 0 dB");
    outputButton.onStep = [this] (double steps, bool fine) { stepGlobal (params::id::outputGain, steps * (fine ? 0.1 : 0.5), -24.0, 24.0, 0.1); };
    outputButton.onStepsDone = [this] { processor.getBandModel().closeUndoStep ("Output gain"); };
    outputButton.onReset = [this] {
        processor.getBandModel().changeGlobal (params::id::outputGain, 0.0);
        processor.getBandModel().closeUndoStep ("Output gain");
    };
    bypassButton.setTooltip ("Equalizer on or off, without a click and at the same latency");
    bypassButton.onClick = [this] {
        processor.getBandModel().changeGlobal (params::id::bypass, global (params::id::bypass) > 0.5 ? 0.0 : 1.0);
        processor.getBandModel().closeUndoStep ("Bypass");
    };

    for (const auto& [button, id] : { std::pair { &scaleButton, params::id::scale }, { &outputButton, params::id::outputGain }, { &bypassButton, params::id::bypass } })
        button->onRightClick = [this, b = button, id = id] { showParameterMenu (id, view.getLocalArea (b, b->getLocalBounds()).toFloat()); };
    mouse.onParameterMenu = [this] (juce::String id, juce::Rectangle<float> where) { showParameterMenu (id, where); };
    mouse.onMatchChanged = [this] { updateMatch(); };
    mouse.setColourBlind (currentPalette() == Palette::ColourBlindSafe);

    // ---- preferences of the user, shared by every instance
    GraphOptions o;
    const auto number = [&settings] (const char* key, double fallback) { return (double) settings.getProperty (key, fallback); };
    const auto flag = [&settings] (const char* key, bool fallback) { return (bool) settings.getProperty (key, fallback); };
    o.showPre = flag ("showInput", o.showPre);
    o.showPost = flag ("showOutput", o.showPost);
    o.showSidechain = flag ("showSidechain", o.showSidechain);
    o.showPeaks = flag ("showPeaks", o.showPeaks);
    o.resolution = juce::jlimit (11, 15, (int) number ("resolution", o.resolution));
    o.smoothing = (float) juce::jlimit (0.01, 1.0, number ("smoothing", o.smoothing));
    o.fall = (float) juce::jlimit (5.0, 300.0, number ("fall", o.fall));
    o.tilt = (float) juce::jlimit (0.0, 6.0, number ("tilt", o.tilt));
    o.span = (float) juce::jlimit (48.0, 144.0, number ("span", o.span));
    o.piano = flag ("piano", o.piano);
    o.phaseView = juce::jlimit (0, 2, (int) number ("phaseView", o.phaseView));
    o.hints = flag ("hints", o.hints);
    o.motion = flag ("motion", o.motion);
    mouse.setOptions (o);
    processor.setSidechainSpectrum (o.showSidechain);
    wantCpu = settings.getProperty ("graphics", {}).toString() == "processor";
    showMatch = processor.getMatchSpectra().referenceSeconds > 0.0;

    processor.setEditorOpen (true);
    view.onTick = [this] {
        if (++ticks % 4 == 0)
            refreshBars();
        if (ticks % 6 == 0)
            updateMasking();
        if (ticks % 15 == 0)
            updateMatch();
    };
    view.onFallback = [this] { view.interaction().setNotice ("The graphics card is not available: drawing with the processor", 5.0); };

    setResizable (true, true);
    setResizeLimits (kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    userZoom = juce::jlimit (0.75f, 2.0f, (float) number ("zoom", 1.0));
    if (userZoom != 1.0f)
        AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
    setSize (juce::jlimit (kMinWidth, kMaxWidth, (int) number ("width", 1200.0)), juce::jlimit (kMinHeight, kMaxHeight, (int) number ("height", 700.0)));
    refreshBars();
    startGraphics();
}

ZygoteEqEditor::~ZygoteEqEditor()
{
    view.onTick = nullptr;
    view.interaction().onMatchChanged = nullptr;
    view.stop();
    saveUiSetting ("width", getWidth());
    saveUiSetting ("height", getHeight());
    processor.setEditorOpen (false);
    processor.setSidechainSpectrum (false);
    setMaskingTarget (0);
    if (processor.isMorphing())
        processor.endMorph();
    delete nameWindow.getComponent(); // it is drawn with what goes now
    setLookAndFeel (nullptr);
}

void ZygoteEqEditor::startGraphics()
{
    // Off-screen editors (tests, pictures) never open a graphics context.
    if (! juce::Desktop::getInstance().isHeadless())
        view.start (*this, wantCpu ? GraphView::Graphics::Cpu : GraphView::Graphics::Gpu);
}

juce::Image ZygoteEqEditor::drawPicture (int frames, float scale)
{
    refreshBars();
    updateMatch();
    view.drawNow (frames, scale);
    juce::Image image (juce::Image::RGB, juce::roundToInt (scale * (float) getWidth()), juce::roundToInt (scale * (float) getHeight()), true, juce::SoftwareImageType());
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (scale));
    paintEntireComponent (g, true);
    return image;
}

void ZygoteEqEditor::paint (juce::Graphics&) {}

void ZygoteEqEditor::resized()
{
    view.setBounds (getLocalBounds());
    auto top = getLocalBounds().removeFromTop (kTopBar).reduced (8, 0);
    const auto put = [] (juce::Component& c, juce::Rectangle<int> r, int height = 30) { c.setBounds (r.withSizeKeepingCentre (r.getWidth(), height)); };
    put (menuButton, top.removeFromRight (32));
    put (sizeButton, top.removeFromRight (32));
    put (helpButton, top.removeFromRight (30));
    top.removeFromRight (10);
    auto slots = top.removeFromRight (3 * 31);
    for (auto& b : slotButtons)
        put (b, slots.removeFromLeft (31), 28);
    morphStrip.setBounds (slotButtons[0].getX(), kTopBar - 9, 3 * 31, 8);
    top.removeFromRight (10);
    put (redoButton, top.removeFromRight (30));
    put (undoButton, top.removeFromRight (30));
    top.removeFromRight (10);
    top.removeFromLeft (128); // the name, drawn with the graph
    const int width = juce::jlimit (240, 470, top.getWidth());
    // In the middle of the window when there is room.
    auto middle = juce::Rectangle<int> (width, kTopBar).withCentre ({ getWidth() / 2, kTopBar / 2 });
    middle.setX (juce::jlimit (top.getX(), std::max (top.getX(), top.getRight() - width), middle.getX()));
    put (presetBar, middle);

    auto bottom = getLocalBounds().removeFromBottom (kBottomBar).reduced (8, 0);
    bottom.removeFromRight (14); // the corner that resizes the window
    auto fromLeft = [&] (Button& b, int least = 0) {
        put (b, bottom.removeFromLeft (std::max (least, b.idealWidth())), 29);
        bottom.removeFromLeft (1);
    };
    auto fromRight = [&] (Button& b, int least = 0) {
        put (b, bottom.removeFromRight (std::max (least, b.idealWidth())), 29);
        bottom.removeFromRight (1);
    };
    fromRight (bypassButton, 34);
    fromRight (outputButton, 98);
    fromRight (gainButton, 88);
    fromRight (scaleButton, 86);
    fromLeft (phaseButton);
    fromLeft (analyserButton);
    fromLeft (characterButton);
    fromLeft (modelButton);
    for (auto* b : { &adviceButton, &sketchButton, &assistButton, &matchButton, &deltaButton, &pianoButton })
    {
        const bool room = bottom.getWidth() >= b->idealWidth();
        b->setVisible (room);
        if (room)
            fromLeft (*b);
    }
    if (browser != nullptr)
    {
        // Beside the graph: the curve of a preset is seen while it is tried.
        const int width1 = juce::jlimit (360, 460, getWidth() * 38 / 100);
        browser->setBounds (getLocalBounds().withTrimmedTop (kTopBar).withTrimmedBottom (kBottomBar).withWidth (width1));
        view.interaction().setSidePanel (browser->isVisible() ? (float) width1 : 0.0f);
    }
}

// ---- values -------------------------------------------------------------------------------------

double ZygoteEqEditor::global (const char* id) const
{
    return processor.getValueTreeState().getRawParameterValue (id)->load();
}

void ZygoteEqEditor::stepGlobal (const char* id, double by, double low, double high, double grid)
{
    // Small movements of a drag add up until they reach the next step.
    if (id != steppedId)
        stepRest = 0.0;
    steppedId = id;
    const double wanted = global (id) + by + stepRest, next = juce::jlimit (low, high, std::round (wanted / grid) * grid);
    stepRest = next == low || next == high ? 0.0 : wanted - next;
    processor.getBandModel().changeGlobal (id, next);
    refreshBars();
}

void ZygoteEqEditor::refreshBars()
{
    const auto p = processor.getBandModel().read();
    const auto& s = view.interaction().state();
    const double fs = processor.getCurrentSampleRate();
    const int before = phaseButton.idealWidth() + characterButton.idealWidth() + modelButton.idealWidth() + gainButton.idealWidth();

    phaseButton.setText (dsp::phaseModeName (p.phase));
    const int latency = processor.latencyForCurrentParameters();
    phaseButton.setValue (latency > 0 ? milliseconds (latency, fs) : juce::String());
    characterButton.setText (params::characterChoices()[static_cast<int> (p.character)]);
    characterButton.setValue (p.character != dsp::CharacterMode::Clean ? text::decibels (p.driveDb) : juce::String());
    characterButton.setOn (p.character != dsp::CharacterMode::Clean);
    modelButton.setText (params::modelChoices()[static_cast<int> (p.model)]);
    modelButton.setOn (p.model != dsp::GainModel::Sum);
    analyserButton.setOn (s.options.frozen);
    analyserButton.setValue (s.options.frozen ? "frozen" : juce::String());
    sketchButton.setOn (s.sketchMode);
    assistButton.setOn (s.options.assist);
    matchButton.setOn (showMatch || processor.isCapturingReference() || processor.isCapturingSource());
    adviceButton.setOn (view.interaction().isOffering());
    deltaButton.setOn (view.interaction().isDelta());
    pianoButton.setOn (s.options.piano);
    scaleButton.setValue (juce::String (juce::roundToInt (p.scale * 100.0)) + " %");
    scaleButton.setOn (std::abs (p.scale - 1.0) > 0.001);
    const float comp = processor.getMeters().gainCompDb.load (std::memory_order_relaxed);
    gainButton.setOn (p.gainComp != dsp::GainCompMode::Off);
    gainButton.setValue (p.gainComp != dsp::GainCompMode::Off ? text::decibels (comp) : juce::String());
    outputButton.setValue (text::decibels (p.outputGainDb));
    bypassButton.setOn (! p.bypass);
    helpButton.setOn (s.help);

    auto& u = processor.getUndoManager();
    undoButton.setEnabled (u.canUndo());
    redoButton.setEnabled (u.canRedo());
    for (int i = 0; i < 3; ++i)
        slotButtons[(std::size_t) i].setOn (processor.getActiveSlot() == i);
    morphStrip.setState (processor.getMorphPosition(), processor.isLiveBlend(), processor.isMorphing());
    presetBar.update();

    const auto learning = processor.midiLearnTarget();
    juce::String t;
    if (learning.isNotEmpty())
        if (auto* parameter = processor.getValueTreeState().getParameter (learning))
            t = "move a MIDI controller for " + parameter->getName (40);
    view.interaction().setLearning (t);

    if (before != phaseButton.idealWidth() + characterButton.idealWidth() + modelButton.idealWidth() + gainButton.idealWidth())
        resized();
}

void ZygoteEqEditor::setOption (const std::function<void (GraphOptions&)>& change)
{
    auto o = view.interaction().options();
    change (o);
    view.interaction().setOptions (o);
    processor.setSidechainSpectrum (o.showSidechain);
    saveUiSetting ("showInput", o.showPre);
    saveUiSetting ("showOutput", o.showPost);
    saveUiSetting ("showSidechain", o.showSidechain);
    saveUiSetting ("showPeaks", o.showPeaks);
    saveUiSetting ("resolution", o.resolution);
    saveUiSetting ("smoothing", o.smoothing);
    saveUiSetting ("fall", o.fall);
    saveUiSetting ("tilt", o.tilt);
    saveUiSetting ("span", o.span);
    saveUiSetting ("piano", o.piano);
    saveUiSetting ("phaseView", o.phaseView);
    saveUiSetting ("hints", o.hints);
    saveUiSetting ("motion", o.motion);
    refreshBars();
}

// ---- menus --------------------------------------------------------------------------------------

void ZygoteEqEditor::show (juce::PopupMenu& menu, juce::Component& target)
{
    menu.setLookAndFeel (&look);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withDeletionCheck (*this).withMinimumWidth (190));
}

void ZygoteEqEditor::showPhaseMenu()
{
    auto& model = processor.getBandModel();
    const auto p = model.read();
    const double fs = processor.getCurrentSampleRate();
    auto choose = [&model] (const char* id, int index, const char* name) {
        model.changeGlobal (id, index);
        model.closeUndoStep (name);
    };
    juce::PopupMenu m;
    using dsp::PhaseMode;
    const auto mode = [&] (PhaseMode phase, const juce::String& detail) {
        m.addItem (juce::String (dsp::phaseModeName (phase)) + "   " + detail, true, p.phase == phase, [choose, phase] { choose (params::id::phase, params::phaseChoices().indexOf (dsp::phaseModeName (phase)), "Phase"); });
    };
    mode (PhaseMode::Minimum, "no delay, the phase of an analog equalizer");
    mode (PhaseMode::Natural, milliseconds (dsp::LinearPhaseEngine::naturalDelay (fs), fs) + ", the analog response up to the last octave");
    mode (PhaseMode::Linear, "no phase shift, more delay");
    m.addSeparator();
    m.addSectionHeader ("Length of the linear phase filter");
    for (const int q : params::qualityDisplayOrder())
    {
        const int samples = dsp::LinearPhaseEngine::latencyFor (fs, static_cast<dsp::LinearQuality> (q));
        m.addItem (params::qualityChoices()[q] + "   " + milliseconds (samples, fs), true, static_cast<int> (p.linearQuality) == q, [choose, q] { choose (params::id::linQuality, q, "Filter length"); });
    }
    show (m, phaseButton);
}

void ZygoteEqEditor::showAnalyserMenu()
{
    const auto o = view.interaction().options();
    juce::PopupMenu m;
    auto flag = [&] (const juce::String& name, bool on, bool GraphOptions::* member) { m.addItem (name, true, on, [this, member] { setOption ([member] (GraphOptions& x) { x.*member = ! (x.*member); }); }); };
    flag ("Output", o.showPost, &GraphOptions::showPost);
    flag ("Input", o.showPre, &GraphOptions::showPre);
    flag ("Side-chain", o.showSidechain, &GraphOptions::showSidechain);
    flag ("Highest levels", o.showPeaks, &GraphOptions::showPeaks);
    m.addItem ("Freeze", true, o.frozen, [this] {
        auto x = view.interaction().options();
        x.frozen = ! x.frozen;
        view.interaction().setOptions (x);
        refreshBars();
    });
    m.addSeparator();
    auto choices = [&] (const juce::String& title, float now, float GraphOptions::* member, std::initializer_list<std::pair<const char*, float>> list) {
        juce::PopupMenu sub;
        for (const auto& [name, v] : list)
            sub.addItem (name, true, std::abs (now - v) < 1.0e-3f, [this, member, v = v] { setOption ([member, v] (GraphOptions& x) { x.*member = v; }); });
        m.addSubMenu (title, sub);
    };
    juce::PopupMenu resolution;
    for (const auto& [name, v] : { std::pair { "Low (fast)", 11 }, { "Medium", 12 }, { "High", 13 }, { "Very high", 14 }, { "Maximum (slow lows)", 15 } })
        resolution.addItem (name, true, o.resolution == v, [this, v = v] { setOption ([v] (GraphOptions& x) { x.resolution = v; }); });
    m.addSubMenu ("Resolution", resolution);
    choices ("Smoothing", o.smoothing, &GraphOptions::smoothing, { { "1/24 octave", 1.0f / 24.0f }, { "1/12 octave", 1.0f / 12.0f }, { "1/6 octave", 1.0f / 6.0f }, { "1/3 octave", 1.0f / 3.0f } });
    choices ("Speed", o.fall, &GraphOptions::fall, { { "Slow", 12.0f }, { "Medium", 30.0f }, { "Fast", 70.0f }, { "Very fast", 160.0f } });
    choices ("Tilt", o.tilt, &GraphOptions::tilt, { { "0 dB per octave (white noise is flat)", 0.0f }, { "3 dB per octave (pink noise is flat)", 3.0f }, { "4.5 dB per octave (music is flat)", 4.5f }, { "6 dB per octave", 6.0f } });
    choices ("Range", o.span, &GraphOptions::span, { { "60 dB", 60.0f }, { "96 dB", 96.0f }, { "120 dB", 120.0f } });
    juce::PopupMenu others;
    others.addItem ("None", true, maskingTarget == 0, [this] { setMaskingTarget (0); });
    const auto entries = MaskingRegistry::instance().others (processor.getMaskingId(), 1.0e9, false);
    for (const auto& e : entries)
        others.addItem (e.name, true, e.id == maskingTarget, [this, id = e.id] { setMaskingTarget (id); });
    if (entries.empty())
        others.addItem ("(no other ZYGOTE EQ in this host)", false, false, nullptr);
    m.addSubMenu ("Compare with", others);
    const bool kept = view.interaction().state().showKept;
    m.addItem (kept ? "Keep this moment instead" : "Keep this moment to compare", true, false, [this] { view.interaction().keepSpectrum (true); });
    if (kept)
        m.addItem ("Forget the kept spectrum", true, false, [this] { view.interaction().keepSpectrum (false); });
    m.addSeparator();
    for (const auto& [name, v] : { std::pair { "Phase of the curve", 1 }, { "Group delay", 2 } })
        m.addItem (name, true, o.phaseView == v, [this, v = v] { setOption ([v] (GraphOptions& x) { x.phaseView = x.phaseView == v ? 0 : v; }); });
    show (m, analyserButton);
}

void ZygoteEqEditor::showCharacterMenu()
{
    auto& model = processor.getBandModel();
    const auto p = model.read();
    juce::PopupMenu m;
    static const char* const details[] { "the signal stays untouched", "soft and symmetric", "second harmonic, like a tube", "the highs saturate first" };
    for (int i = 0; i < params::characterChoices().size(); ++i)
        m.addItem (params::characterChoices()[i] + "   " + (i < (int) std::size (details) ? details[i] : ""), true, static_cast<int> (p.character) == i, [&model, i] {
            model.changeGlobal (params::id::character, i);
            model.closeUndoStep ("Character");
        });
    m.addItem ("MIDI learn for the drive...", true, false, [this] { showParameterMenu (params::id::drive, view.getLocalArea (&characterButton, characterButton.getLocalBounds()).toFloat()); });
    m.addSeparator();
    m.addSectionHeader ("Drive (or the wheel on the button)");
    for (const double d : { 0.0, 3.0, 6.0, 9.0, 12.0, 18.0 })
        m.addItem (text::decibels (d), p.character != dsp::CharacterMode::Clean, std::abs (p.driveDb - d) < 0.05, [&model, d] {
            model.changeGlobal (params::id::drive, d);
            model.closeUndoStep ("Character drive");
        });
    show (m, characterButton);
}

void ZygoteEqEditor::showModelMenu()
{
    auto& model = processor.getBandModel();
    const int now = static_cast<int> (model.read().model);
    juce::PopupMenu m;
    static const char* const details[] { "every band is one filter, neighbours add up", "gentle moves are wide, strong ones narrow", "the curve passes through every point" };
    for (int i = 0; i < params::modelChoices().size(); ++i)
        m.addItem (params::modelChoices()[i] + "   " + (i < (int) std::size (details) ? details[i] : ""), true, now == i, [&model, i] {
            model.changeGlobal (params::id::model, i);
            model.closeUndoStep ("Gain model");
        });
    show (m, modelButton);
}

void ZygoteEqEditor::showGainMenu()
{
    auto& model = processor.getBandModel();
    const auto p = model.read();
    juce::PopupMenu m;
    static const char* const names[] { "Off", "From the curve   the same for every signal", "From the music   weighted with what is playing" };
    for (int i = 0; i < 3; ++i)
        m.addItem (names[i], true, static_cast<int> (p.gainComp) == i, [&model, i] {
            model.changeGlobal (params::id::gainComp, i);
            model.closeUndoStep ("Auto gain");
        });
    m.addSeparator();
    for (int i = 1; i >= 0; --i)
        m.addItem (i == 1 ? "Keep the loudness (as the ear weighs it)" : "Keep the power (RMS)", p.gainComp != dsp::GainCompMode::Off, p.gainCompLoudness == (i == 1), [&model, i] {
            model.changeGlobal (params::id::gainCompWeight, i);
            model.closeUndoStep ("Auto gain");
        });
    show (m, gainButton);
}

void ZygoteEqEditor::showSlotMenu (int slot)
{
    juce::PopupMenu m;
    for (int i = 0; i < 3; ++i)
        if (i != slot)
            m.addItem (juce::String ("Copy ") + kSlotNames[slot] + " to " + kSlotNames[i], true, false, [this, slot, i] { processor.copySlot (slot, i); });
    m.addItem (juce::String ("Store what is playing in ") + kSlotNames[slot], processor.isLiveBlend() || processor.getActiveSlot() != slot, false, [this, slot] { processor.storeToSlot (slot); });
    m.addSeparator();
    m.addItem ("Same loudness for A, B and C", true, processor.isLevelMatched(), [this] { processor.setLevelMatched (! processor.isLevelMatched()); });
    show (m, slotButtons[(std::size_t) slot]);
}

void ZygoteEqEditor::showHistory (bool isUndo)
{
    // The named history; choosing a step undoes (or redoes) every step up to it.
    auto& u = processor.getUndoManager();
    const auto steps = isUndo ? u.getUndoDescriptions() : u.getRedoDescriptions();
    juce::PopupMenu m;
    m.addSectionHeader (isUndo ? "Undo up to" : "Redo up to");
    for (int i = 0; i < steps.size() && i < 40; ++i)
        m.addItem (juce::String (i + 1) + ".  " + (steps[i].isNotEmpty() ? steps[i] : juce::String ("Change")), true, false, [this, isUndo, count = i + 1] {
            for (int k = 0; k < count; ++k)
                isUndo ? view.interaction().undo() : view.interaction().redo();
        });
    if (steps.isEmpty())
        m.addItem ("(nothing)", false, false, nullptr);
    show (m, isUndo ? undoButton : redoButton);
}

void ZygoteEqEditor::showParameterMenu (const juce::String& id, juce::Rectangle<float> where)
{
    auto* p = processor.getValueTreeState().getParameter (id);
    if (p == nullptr)
        return;
    const int key = processor.midiKeyFor (id);
    const bool learning = processor.midiLearnTarget() == id;
    juce::PopupMenu m;
    m.setLookAndFeel (&look);
    m.addSectionHeader (p->getName (64));
    m.addItem (learning ? "Cancel MIDI learn" : "MIDI learn: move a controller", true, false, [this, id, learning] {
        if (learning)
            processor.cancelMidiLearn();
        else
            processor.startMidiLearn (id);
    });
    if (key >= 0)
        m.addItem ("Forget MIDI CC " + juce::String (key % 128) + " (channel " + juce::String (key / 128 + 1) + ")", true, false, [this, id] { processor.forgetMidi (id); });
    m.addSeparator();
    m.addItem ("Usual value (" + p->getText (p->getDefaultValue(), 32) + ")", true, false, [this, p] {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
        processor.getBandModel().closeUndoStep ("Usual value");
    });
    const auto area = view.localAreaToGlobal (where.toNearestInt());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withDeletionCheck (*this));
}

void ZygoteEqEditor::showMainMenu()
{
    juce::PopupMenu m;
    const auto o = view.interaction().options();
    juce::PopupMenu size;
    for (const int percent : { 75, 100, 125, 150, 175, 200 })
        size.addItem (juce::String (percent) + " %", true, juce::roundToInt (userZoom * 100.0f) == percent, [this, percent] { setUserZoom ((float) percent / 100.0f); });
    m.addSubMenu ("Size of the interface", size);
    juce::PopupMenu colour;
    colour.addItem ("Standard", true, currentPalette() == Palette::Standard, [this] { setPalette (Palette::Standard); });
    colour.addItem ("Safe for colour blindness", true, currentPalette() == Palette::ColourBlindSafe, [this] { setPalette (Palette::ColourBlindSafe); });
    m.addSubMenu ("Colours", colour);
    m.addItem ("Hints on the graph", true, o.hints, [this] { setOption ([] (GraphOptions& x) { x.hints = ! x.hints; }); });
    m.addItem ("Animations", true, o.motion, [this] { setOption ([] (GraphOptions& x) { x.motion = ! x.motion; }); });
    juce::PopupMenu graphics;
    auto choose = [this] (bool cpu) {
        wantCpu = cpu;
        saveUiSetting ("graphics", cpu ? "processor" : "card");
        startGraphics();
        repaint();
    };
    graphics.addItem ("Graphics card", true, view.isUsingGpu(), [choose] { choose (false); });
    graphics.addItem ("Processor", true, ! view.isUsingGpu(), [choose] { choose (true); });
    graphics.addSeparator();
    graphics.addItem (view.getGraphicsInfo().isNotEmpty() ? view.getGraphicsInfo() : juce::String ("starting"), false, false, nullptr);
    graphics.addItem (view.framesPerSecond() > 1.0 ? juce::String (juce::roundToInt (view.framesPerSecond())) + " pictures per second" : juce::String ("resting"), false, false, nullptr);
    m.addSubMenu ("Drawn by", graphics);
    m.addSeparator();
    m.addItem ("Remove every band", processor.getBandModel().numUsed() > 0, false, [this] { view.interaction().clearAll(); });
    m.addItem ("The whole view again", true, false, [this] { view.interaction().resetView(); });
    m.addSeparator();
    m.addItem ("Gestures of the graph", true, false, [this] { view.interaction().setHelp (true); });
    m.addItem (juce::String ("ZYGOTE EQ ") + ZYGOTE_EQ_VERSION_STRING + "   github.com/ZygoteCode/ZYGOTE-EQ", true, false, [] { juce::URL ("https://github.com/ZygoteCode/ZYGOTE-EQ").launchInDefaultBrowser(); });
    show (m, menuButton);
}

// ---- advice -------------------------------------------------------------------------------------

namespace
{
    const char* const kAudioFiles = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
    juce::StringArray audioOnly (const juce::StringArray& files)
    {
        juce::StringArray out;
        for (const auto& f : files)
            if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"))
                out.add (f);
        return out;
    }
} // namespace

void ZygoteEqEditor::showAdviceMenu()
{
    auto& mouse = view.interaction();
    const double heard = processor.getAdvice().secondsHeard();
    const bool enough = heard >= dsp::Advisor::kShortestSeconds;
    const auto last = enough ? "   on your last " + juce::String (juce::roundToInt (heard)) + " seconds" : juce::String ("   play at least five seconds first");
    juce::PopupMenu m;
    m.addSectionHeader ("What does it need?");
    m.addItem ("Try settings and propose the best" + last, enough, false, [&mouse] { mouse.askAdvice(); });
    m.addSectionHeader ("My sound");
    const auto names = AdviceService::signatures();
    for (const auto& name : names)
    {
        const auto tracks = (int) AdviceService::load (name).tracks.size();
        juce::PopupMenu sub;
        sub.addItem ("Bring this sound closer", enough, false, [&mouse, name] { mouse.askSignature (name); });
        const bool shown = mouse.state().soundName == name;
        sub.addItem ("Show it over the spectrum", true, shown, [&mouse, name, shown] { mouse.showSignature (shown ? juce::String() : name); });
        sub.addItem ("Add finished tracks...", true, false, [this, name] {
            chooser = std::make_unique<juce::FileChooser> ("Finished tracks for " + name, juce::File(), kAudioFiles);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                                  [safe = juce::Component::SafePointer<ZygoteEqEditor> (this), name] (const juce::FileChooser& c) {
                                      juce::StringArray files;
                                      for (const auto& f : c.getResults())
                                          files.add (f.getFullPathName());
                                      if (safe != nullptr && ! files.isEmpty())
                                          safe->view.interaction().learnSignature (name, audioOnly (files));
                                  });
        });
        sub.addSeparator();
        sub.addItem ("Forget it", true, false, [this, name] {
            AdviceService::remove (name);
            if (view.interaction().state().soundName == name)
                view.interaction().showSignature ({});
        });
        m.addSubMenu (name + "   " + juce::String (tracks) + (tracks == 1 ? " track" : " tracks"), sub);
    }
    m.addItem ("Learn it from finished tracks...   (or drop them on the graph)", true, false, [this] {
        chooser = std::make_unique<juce::FileChooser> ("Tracks that sound the way you like", juce::File(), kAudioFiles);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [safe = juce::Component::SafePointer<ZygoteEqEditor> (this)] (const juce::FileChooser& c) {
                                  juce::StringArray files;
                                  for (const auto& f : c.getResults())
                                      files.add (f.getFullPathName());
                                  if (safe != nullptr)
                                      safe->learnFrom (files);
                              });
    });
    m.addSectionHeader ("My taste");
    m.addItem ("Which one sounds better?   a dozen choices at most", enough, false, [&mouse] { mouse.askDuel(); });
    if (AdviceService::loadTaste().has_value())
        m.addItem ("Forget what I chose before", true, false, [this] {
            AdviceService::forgetTaste();
            view.interaction().setNotice ("Next time it starts from nothing");
        });
    show (m, adviceButton);
}

void ZygoteEqEditor::learnFrom (const juce::StringArray& files)
{
    const auto tracks = audioOnly (files);
    if (tracks.isEmpty())
        return;
    // A new name; one that exists learns more.
    delete nameWindow.getComponent();
    auto* window = new juce::AlertWindow ("Name this sound", juce::String (tracks.size()) + (tracks.size() == 1 ? " track" : " tracks"), juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", "My sound");
    window->addButton ("Learn", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->setLookAndFeel (&look);
    nameWindow = window;
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ZygoteEqEditor> (this), window = nameWindow, tracks] (int result) {
                                 if (window == nullptr)
                                     return; // it went with the editor
                                 window->setLookAndFeel (nullptr);
                                 if (result == 1 && safe != nullptr)
                                     if (const auto name = window->getTextEditorContents ("name").trim(); name.isNotEmpty())
                                         safe->view.interaction().learnSignature (name, tracks);
                             }),
                             true);
}

bool ZygoteEqEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! audioOnly (files).isEmpty();
}

void ZygoteEqEditor::filesDropped (const juce::StringArray& files, int, int)
{
    learnFrom (files);
}

// ---- match --------------------------------------------------------------------------------------

void ZygoteEqEditor::showMatchMenu()
{
    const auto spectra = processor.getMatchSpectra();
    const auto s = processor.getMatchSettings();
    const bool ready = spectra.referenceSeconds > 0.0 && spectra.sourceSeconds > 0.0;
    auto seconds = [] (double t) { return t > 0.0 ? "   (" + juce::String (t, 1) + " s)" : juce::String(); };
    juce::PopupMenu m;
    m.addSectionHeader ("1. The reference" + (spectra.referenceName.isNotEmpty() ? ": " + spectra.referenceName : juce::String()) + seconds (spectra.referenceSeconds));
    m.addItem ("From an audio file...", processor.getMatchLoadProgress() < 0.0f, false, [this] { loadReferenceFile(); });
    const bool capturing = processor.isCapturingReference(), fromSide = processor.isReferenceFromSidechain(), source = processor.isCapturingSource();
    m.addItem ("Listen to the side-chain", true, capturing && fromSide, [this, capturing, fromSide, source] { processor.setMatchCapture (! (capturing && fromSide), true, source); });
    m.addItem ("Listen to this track now", true, capturing && ! fromSide, [this, capturing, fromSide, source] { processor.setMatchCapture (! (capturing && ! fromSide), false, source); });
    m.addSectionHeader ("2. The sound to change" + seconds (spectra.sourceSeconds));
    m.addItem ("Listen to this track", true, source, [this, capturing, fromSide, source] { processor.setMatchCapture (capturing, fromSide, ! source); });
    m.addSectionHeader ("3. The curve");
    juce::PopupMenu amount, detail, most;
    for (const int percent : { 25, 50, 75, 100 })
        amount.addItem (juce::String (percent) + " %", true, juce::roundToInt (s.amount * 100.0) == percent, [this, percent] {
            auto x = processor.getMatchSettings();
            x.amount = percent / 100.0;
            processor.setMatchSettings (x);
            updateMatch();
        });
    for (const auto& [name, v] : { std::pair { "Broad (1 octave)", 1.0 }, { "Medium (1/2 octave)", 0.5 }, { "Fine (1/3 octave)", 1.0 / 3.0 }, { "Very fine (1/6 octave)", 1.0 / 6.0 } })
        detail.addItem (name, true, std::abs (s.smoothingOctaves - v) < 0.01, [this, v = v] {
            auto x = processor.getMatchSettings();
            x.smoothingOctaves = v;
            processor.setMatchSettings (x);
            updateMatch();
        });
    for (const double db : { 3.0, 6.0, 9.0, 12.0, 18.0, 24.0 })
        most.addItem (text::decibels (db), true, std::abs (s.rangeDb - db) < 0.05, [this, db] {
            auto x = processor.getMatchSettings();
            x.rangeDb = db;
            processor.setMatchSettings (x);
            updateMatch();
        });
    m.addSubMenu ("Amount", amount);
    m.addSubMenu ("Detail", detail);
    m.addSubMenu ("Largest change", most);
    m.addItem ("From " + text::hertz (s.lowHz) + " to " + text::hertz (s.highHz) + "   (drag the sides on the graph; click: everything)", ready, false, [this] {
        const dsp::SpectrumMatcher::Settings usual;
        auto x = processor.getMatchSettings();
        x.lowHz = usual.lowHz;
        x.highHz = usual.highHz;
        processor.setMatchSettings (x);
        updateMatch();
    });
    m.addItem ("Make the bands", ready, false, [this] {
        processor.setMatchCapture (false, false, false);
        const int n = processor.applyMatch (processor.getMatchSettings());
        processor.clearMatch (false, true); // it listens to the new sound next time
        view.interaction().setNotice (n > 0 ? juce::String (n) + (n == 1 ? " band brings" : " bands bring") + " the sound to the reference" : "Nothing to change");
        updateMatch();
    });
    m.addSeparator();
    m.addItem ("Forget both", spectra.referenceSeconds > 0.0 || spectra.sourceSeconds > 0.0, false, [this] {
        processor.setMatchCapture (false, false, false);
        processor.clearMatch (true, true);
        updateMatch();
    });
    show (m, matchButton);
}

void ZygoteEqEditor::loadReferenceFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Reference for the match", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe = juce::Component::SafePointer<ZygoteEqEditor> (this)] (const juce::FileChooser& c) {
        if (safe == nullptr || ! c.getResult().existsAsFile())
            return;
        if (safe->processor.loadMatchReference (c.getResult()))
        {
            safe->view.interaction().setNotice ("Reading " + c.getResult().getFileName());
            safe->processor.setMatchCapture (false, false, true); // meanwhile it listens to the sound to change
        }
    });
}

void ZygoteEqEditor::updateMatch()
{
    const auto spectra = processor.getMatchSpectra();
    showMatch = spectra.referenceSeconds > 0.0 && spectra.sourceSeconds > 0.5;
    if (! showMatch)
    {
        view.interaction().setMatchOverlay ({}, {});
        return;
    }
    // The curve that would bring the output to the reference, on top of what the bands do already.
    const auto curve = dsp::SpectrumMatcher::matchCurve (spectra.reference, spectra.source, processor.getMatchSettings());
    std::vector<float> hz, db;
    const auto p = processor.getBandModel().read();
    const auto design = dsp::makeDesign (p, processor.getCurrentSampleRate());
    const bool analog = dsp::isFirPhase (p.phase);
    for (int i = 0; i <= 240; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, i / 240.0);
        if (f > 0.49 * processor.getCurrentSampleRate())
            break;
        hz.push_back ((float) f);
        db.push_back ((float) (dsp::SpectrumMatcher::curveAt (curve, f) + design.magnitudeDb (f, dsp::StereoMode::Stereo, analog)));
    }
    view.interaction().setMatchOverlay (std::move (hz), std::move (db));
}

// ---- masking ------------------------------------------------------------------------------------

void ZygoteEqEditor::setMaskingTarget (std::uint64_t id)
{
    if ((maskingTarget != 0) != (id != 0))
    {
        if (id != 0)
            MaskingRegistry::instance().addViewer();
        else
            MaskingRegistry::instance().removeViewer();
    }
    maskingTarget = id;
    updateMasking();
}

void ZygoteEqEditor::updateMasking()
{
    if (maskingTarget == 0)
    {
        view.interaction().setExternalSpectrum ({}, {}, {});
        return;
    }
    MaskingRegistry::Entry other;
    if (! MaskingRegistry::instance().find (maskingTarget, other))
    {
        setMaskingTarget (0);
        return;
    }
    if (! other.hasSpectrum)
        return;
    const double now = juce::Time::getMillisecondCounterHiRes() * 1.0e-3;
    if (now - other.updated > 1.5)
    {
        view.interaction().setExternalSpectrum (other.name, {}, {}, {}); // that track has stopped
        return;
    }
    // Where the other one is within 3 dB of this one, or above it, it covers it: from there to 6 dB above the red grows.
    MaskingRegistry::Entry own;
    const bool both = MaskingRegistry::instance().find (processor.getMaskingId(), own) && own.hasSpectrum && now - own.updated < 1.5;
    std::vector<float> hz, db, over;
    for (int k = 0; k < MaskingRegistry::kBands; ++k)
    {
        const float theirs = other.db[(std::size_t) k], mine = own.db[(std::size_t) k];
        hz.push_back ((float) MaskingRegistry::bandHz (k));
        db.push_back (theirs);
        over.push_back (both && theirs > -80.0f && mine > -80.0f ? juce::jlimit (0.0f, 1.0f, (theirs - mine + 3.0f) / 9.0f) : 0.0f);
    }
    view.interaction().setExternalSpectrum (other.name, std::move (hz), std::move (db), std::move (over));
}

// ---- appearance ---------------------------------------------------------------------------------

void ZygoteEqEditor::openPresetBrowser()
{
    if (browser == nullptr)
    {
        browser = std::make_unique<PresetBrowser> (processor.getPresetManager(), processor.getValueTreeState());
        browser->onClose = [this] {
            browser->setVisible (false);
            view.interaction().setSidePanel (0.0f);
            if (isShowing())
                view.grabKeyboardFocus();
        };
        addChildComponent (*browser);
        resized();
    }
    if (browser->isVisible())
    {
        browser->commit();
        return;
    }
    browser->setVisible (true);
    resized();
    browser->toFront (true);
    browser->open();
}

void ZygoteEqEditor::setPalette (Palette palette)
{
    applyPalette (palette);
    look.applyColours();
    view.interaction().setColourBlind (palette == Palette::ColourBlindSafe);
    saveUiSetting ("palette", palette == Palette::ColourBlindSafe ? "colourblind" : "standard");
    sendLookAndFeelChange();
    repaint();
}

void ZygoteEqEditor::setScaleFactor (float newScale)
{
    hostScale = newScale > 0.0f ? newScale : 1.0f;
    AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
}

void ZygoteEqEditor::setUserZoom (float zoom)
{
    userZoom = juce::jlimit (0.75f, 2.0f, zoom);
    AudioProcessorEditor::setScaleFactor (hostScale * userZoom);
    saveUiSetting ("zoom", userZoom);
}

juce::var ZygoteEqEditor::loadUiSettings()
{
    return juce::JSON::parse (presets::PresetManager::getRootDirectory().getChildFile ("ui-settings.json").loadFileAsString());
}

void ZygoteEqEditor::saveUiSetting (const juce::Identifier& key, const juce::var& value)
{
    // Merge: the other preferences in the file stay.
    auto settings = loadUiSettings();
    if (settings.getProperty (key, {}) == value)
        return;
    auto* object = settings.getDynamicObject();
    juce::DynamicObject::Ptr fresh;
    if (object == nullptr)
    {
        fresh = new juce::DynamicObject();
        object = fresh.get();
        settings = juce::var (object);
    }
    object->setProperty (key, value);
    const auto dir = presets::PresetManager::getRootDirectory();
    dir.createDirectory();
    dir.getChildFile ("ui-settings.json").replaceWithText (juce::JSON::toString (settings));
}

} // namespace zygote::eq
