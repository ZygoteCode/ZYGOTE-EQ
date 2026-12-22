#include "UI/BandSliders.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::eq::ui
{
BandFader::BandFader()
{
    setSliderStyle (juce::Slider::LinearVertical);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    getProperties().set ("zeqFader", true);
    setDoubleClickReturnValue (true, 0.0);
    setVelocityModeParameters (0.6, 1, 0.02, true, juce::ModifierKeys::shiftModifier);
    setWantsKeyboardFocus (true);
    setMouseDragSensitivity (320);
}

void BandFader::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onContextMenu)
            onContextMenu();
        return;
    }
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        if (onToggleSelection)
            onToggleSelection();
        return;
    }
    if (e.mods.isAltDown() && onListen)
    {
        listening = true; // the value does not move while listening
        onListen (true);
        return;
    }
    juce::Slider::mouseDown (e);
}

void BandFader::mouseDrag (const juce::MouseEvent& e)
{
    if (! listening)
        juce::Slider::mouseDrag (e);
}

void BandFader::mouseUp (const juce::MouseEvent& e)
{
    if (listening)
    {
        listening = false;
        if (onListen)
            onListen (false);
        return;
    }
    juce::Slider::mouseUp (e);
}

//==================================================================================================
BandSliders::BandSliders (juce::AudioProcessorValueTreeState& s, bool dynamicRanges) : state (s), ranges (dynamicRanges)
{
    setTitle (ranges ? "Dynamic ranges" : "Graphic bands");
    setDescription (ranges ? "One dynamic range per band: how far the band may move with its level (0 dB: static). "
                             "Ctrl-click selects several bands; double-click resets."
                           : "One fader per band. Ctrl-click selects several bands; selected bands move together. "
                             "Double-click resets a band; right-click for more actions.");
    setLayout (dsp::LayoutId::Third31);
}

BandSliders::~BandSliders()
{
    for (auto* f : faders)
        f->removeListener (this);
}

juce::String BandSliders::idFor (int band) const
{
    return ranges ? params::dynamicRangeId (layout, band) : params::bandId (layout, band);
}

juce::RangedAudioParameter* BandSliders::parameterFor (int band) const
{
    return state.getParameter (idFor (band));
}

void BandSliders::setLiveGains (const std::array<float, dsp::kMaxBands>& gainDb)
{
    if (gainDb != live)
    {
        live = gainDb;
        repaint();
    }
}

void BandSliders::setLayout (dsp::LayoutId l)
{
    for (auto* f : faders)
        f->removeListener (this);
    attachments.clear();
    faders.clear();
    layout = l;
    const auto& bl = dsp::bandLayout (layout);
    selected.assign ((size_t) bl.numBands, false);
    dragStart.assign ((size_t) bl.numBands, 0.0f);
    for (int b = 0; b < bl.numBands; ++b)
    {
        auto* f = faders.add (new BandFader());
        const auto name = params::bandName (layout, b) + (ranges ? " dynamic range" : "");
        f->setTitle (name);
        f->setTooltip (name + (ranges ? ". Negative: cut while the band is above the threshold, positive: boost. " : ". ")
                       + "Drag (Shift: fine), double-click: 0 dB, Ctrl-click: select, right-click: menu.");
        if (ranges)
            f->getProperties().set ("zeqDynamic", true);
        f->onToggleSelection = [this, b] {
            selected[(size_t) b] = ! selected[(size_t) b];
            updateFaderSelectionLook();
        };
        f->onContextMenu = [this, b] { showMenu (b); };
        f->onListen = [this, b] (bool on) {
            if (onListenBand)
                onListenBand (b, on);
        };
        f->addListener (this);
        addAndMakeVisible (f);
        attachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (state, idFor (b), *f));
    }
    updateFaderSelectionLook();
    resized();
    repaint();
}

void BandSliders::setSelection (const std::vector<bool>& s)
{
    if (s.size() == selected.size())
    {
        selected = s;
        updateFaderSelectionLook();
    }
}

void BandSliders::selectAll (bool on)
{
    std::fill (selected.begin(), selected.end(), on);
    updateFaderSelectionLook();
}

void BandSliders::updateFaderSelectionLook()
{
    for (int b = 0; b < faders.size(); ++b)
    {
        faders[b]->getProperties().set ("zeqSelected", (bool) selected[(size_t) b]);
        faders[b]->repaint();
    }
    repaint();
    if (onSelectionChanged)
        onSelectionChanged();
}

void BandSliders::sliderDragStarted (juce::Slider* s)
{
    draggingBand = faders.indexOf (dynamic_cast<BandFader*> (s));
    groupDrag = false;
    if (draggingBand < 0 || ! selected[(size_t) draggingBand])
        return;
    int count = 0;
    for (bool v : selected)
        count += v ? 1 : 0;
    if (count < 2)
        return;
    groupDrag = true;
    for (int b = 0; b < faders.size(); ++b)
    {
        dragStart[(size_t) b] = (float) faders[b]->getValue();
        if (b != draggingBand && selected[(size_t) b])
            if (auto* p = parameterFor (b))
                p->beginChangeGesture();
    }
}

void BandSliders::sliderValueChanged (juce::Slider* s)
{
    repaint(); // values above the faders
    const int band = faders.indexOf (dynamic_cast<BandFader*> (s));
    if (! groupDrag || band != draggingBand)
        return;
    const float delta = (float) s->getValue() - dragStart[(size_t) band];
    for (int b = 0; b < faders.size(); ++b)
        if (b != band && selected[(size_t) b])
            if (auto* p = parameterFor (b))
                p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit ((float) -dsp::kMaxSliderDb, (float) dsp::kMaxSliderDb,
                                                                          dragStart[(size_t) b] + delta)));
}

void BandSliders::sliderDragEnded (juce::Slider*)
{
    if (groupDrag)
        for (int b = 0; b < faders.size(); ++b)
            if (b != draggingBand && selected[(size_t) b])
                if (auto* p = parameterFor (b))
                    p->endChangeGesture();
    groupDrag = false;
    draggingBand = -1;
}

void BandSliders::applyToSelection (const std::function<float (int, float)>& f)
{
    for (int b = 0; b < faders.size(); ++b)
        if (auto* p = parameterFor (b))
        {
            const float v = p->convertFrom0to1 (p->getValue());
            const float nv = juce::jlimit ((float) -dsp::kMaxSliderDb, (float) dsp::kMaxSliderDb, f (b, v));
            if (nv == v)
                continue;
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (nv));
            p->endChangeGesture();
        }
}

void BandSliders::showMenu (int band)
{
    int count = 0;
    double sum = 0.0;
    for (int b = 0; b < faders.size(); ++b)
        if (selected[(size_t) b])
        {
            ++count;
            sum += faders[b]->getValue();
        }
    juce::PopupMenu m;
    m.addSectionHeader (params::bandName (layout, band));
    m.addItem (1, "Reset this band");
    m.addItem (2, "Reset all bands");
    m.addSeparator();
    m.addItem (3, "Select all bands");
    m.addItem (4, "Clear selection", count > 0);
    m.addItem (5, "Toggle selection of this band");
    m.addSeparator();
    m.addItem (6, "Invert curve (selection, or all bands)");
    m.addItem (7, "Flatten selection to its average", count > 1);
    m.addItem (8, "Halve curve (selection, or all bands)");
    m.addItem (9, "MIDI learn and other parameter actions...");
    if (! ranges)
    {
        // Stereo placement of this band (or of the selection): where its boost or cut acts.
        juce::PopupMenu placement;
        const int current = juce::roundToInt (state.getRawParameterValue (params::routeId (layout, band))->load());
        const char* tips[] = { "Global (follows the stereo mode)", "Stereo (both channels)", "Mid", "Side", "Left", "Right" };
        for (int r = 0; r < 6; ++r)
            placement.addItem (100 + r, tips[r], true, r == current);
        m.addSeparator();
        m.addSubMenu (count > 0 ? "Stereo placement (selection)" : "Stereo placement", placement);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (faders[band]), [this, band, count, sum] (int r) {
        auto inScope = [this, count] (int b) { return count == 0 || selected[(size_t) b]; };
        switch (r)
        {
            case 1: applyToSelection ([band] (int b, float v) { return b == band ? 0.0f : v; }); break;
            case 2: applyToSelection ([] (int, float) { return 0.0f; }); break;
            case 3: selectAll (true); break;
            case 4: selectAll (false); break;
            case 5: selected[(size_t) band] = ! selected[(size_t) band]; updateFaderSelectionLook(); break;
            case 6: applyToSelection ([inScope] (int b, float v) { return inScope (b) ? -v : v; }); break;
            case 7:
            {
                const float avg = (float) (sum / juce::jmax (1, count));
                applyToSelection ([this, avg] (int b, float v) { return selected[(size_t) b] ? std::round (avg * 10.0f) / 10.0f : v; });
                break;
            }
            case 8: applyToSelection ([inScope] (int b, float v) { return inScope (b) ? std::round (v * 5.0f) / 10.0f : v; }); break;
            case 9:
                if (auto* host = findParentComponentOfClass<ParameterMenuHost>())
                    host->showParameterMenu (idFor (band), *faders[band]);
                break;
            default:
                if (r >= 100 && r < 106)
                    for (int b = 0; b < faders.size(); ++b)
                        if ((count == 0 && b == band) || (count > 0 && selected[(size_t) b]))
                            if (auto* p = state.getParameter (params::routeId (layout, b)))
                            {
                                p->beginChangeGesture();
                                p->setValueNotifyingHost (p->convertTo0to1 ((float) (r - 100)));
                                p->endChangeGesture();
                            }
                repaint();
                break;
        }
    });
}

void BandSliders::resized()
{
    auto r = getLocalBounds().reduced (4, 0);
    r.removeFromTop (16);    // values
    r.removeFromBottom (16); // labels
    const int n = faders.size();
    if (n == 0)
        return;
    const float w = (float) r.getWidth() / (float) n;
    for (int b = 0; b < n; ++b)
        faders[b]->setBounds (juce::Rectangle<float> ((float) r.getX() + w * (float) b, (float) r.getY(), w, (float) r.getHeight())
                                  .toNearestInt()
                                  .reduced (1, 0));
}

void BandSliders::paintOverChildren (juce::Graphics& g)
{
    if (! ranges)
    {
        // Stereo placement tags on faders that do not follow the stereo mode.
        static const char* tags[] = { "", "LR", "M", "S", "L", "R" };
        g.setFont (font (9.5f));
        for (int b = 0; b < faders.size(); ++b)
        {
            auto* raw = state.getRawParameterValue (params::routeId (layout, b));
            const int r = raw != nullptr ? juce::jlimit (0, 5, juce::roundToInt (raw->load())) : 0;
            if (r == 0)
                continue;
            const auto fb = faders[b]->getBounds();
            const auto tag = juce::Rectangle<float> (16.0f, 11.0f).withCentre ({ (float) fb.getCentreX(), (float) fb.getY() + 7.0f });
            g.setColour (colours::panelRaised);
            g.fillRoundedRectangle (tag, 2.5f);
            g.setColour (colours::selection.withAlpha (0.9f));
            g.drawText (tags[r], tag, juce::Justification::centred);
        }
        return;
    }
    // What each band does now: a bright bar beside the groove, from 0 dB to the current change.
    for (int b = 0; b < faders.size() && b < dsp::kMaxBands; ++b)
    {
        const float gdb = live[(size_t) b];
        if (std::abs (gdb) < 0.05f)
            continue;
        const auto* f = faders[b];
        const auto fb = f->getBounds();
        const float zero = (float) fb.getY() + (float) f->getPositionOfValue (0.0);
        const float at = (float) fb.getY() + (float) f->getPositionOfValue (juce::jlimit (-dsp::kMaxSliderDb, dsp::kMaxSliderDb, (double) gdb));
        const float x = (float) fb.getCentreX() + 5.0f;
        g.setColour (colours::dynamic.brighter (0.4f));
        g.fillRect (juce::Rectangle<float> (x, juce::jmin (zero, at), 3.0f, juce::jmax (1.0f, std::abs (at - zero))));
    }
}

void BandSliders::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), 8.0f);
    const auto& bl = dsp::bandLayout (layout);
    const int n = faders.size();
    if (n == 0)
        return;
    const float fontSize = n > 20 ? 10.0f : 11.5f;
    g.setFont (font (fontSize));
    for (int b = 0; b < n; ++b)
    {
        const auto fb = faders[b]->getBounds();
        const float v = (float) faders[b]->getValue();
        const bool sel = selected[(size_t) b];
        g.setColour (sel ? colours::selection : (std::abs (v) < 0.05f ? colours::textMuted : colours::textPrimary));
        g.drawText ((v > 0.05f ? "+" : "") + juce::String (v, 1), juce::Rectangle<int> (fb.getX() - 4, 1, fb.getWidth() + 8, 15),
                    juce::Justification::centred);
        g.setColour (sel ? colours::selection : colours::textSecondary);
        g.drawText (bl.label[(size_t) b], juce::Rectangle<int> (fb.getX() - 4, getHeight() - 16, fb.getWidth() + 8, 15),
                    juce::Justification::centred);
    }
}

} // namespace zygote::eq::ui
