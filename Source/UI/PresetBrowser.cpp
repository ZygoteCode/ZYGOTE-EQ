#include "UI/PresetBrowser.h"

#include "Parameters/ParameterLayout.h"

#include <algorithm>

namespace zygote::eq::ui
{
PresetBrowser::PresetBrowser (presets::PresetManager& m, juce::AudioProcessorValueTreeState& s) : manager (m), state (s)
{
    setTitle ("Preset browser");
    setWantsKeyboardFocus (true);
    search.setTextToShowWhenEmpty ("Search: name, use, source", colours::textMuted);
    search.setFont (font (14.0f));
    search.setIndents (8, 5);
    search.setTitle ("Search presets");
    search.onTextChange = [this] { refilter(); };
    search.onEscapeKey = [this] { cancel(); };
    search.onReturnKey = [this] { commit(); };
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setTitle ("Presets");
    loadButton.setTooltip ("Keep the previewed preset (double-click a preset does the same).");
    cancelButton.setTooltip ("Put back every parameter as it was when the browser opened (Escape).");
    loadButton.onClick = [this] { commit(); };
    cancelButton.onClick = [this] { cancel(); };
    for (auto* c : std::initializer_list<juce::Component*> { &search, &list, &loadButton, &cancelButton })
        addAndMakeVisible (c);
}

void PresetBrowser::open()
{
    manager.refresh();
    before.clear();
    for (auto* p : state.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && ! params::isGlobalParameter (r->getParameterID()))
            before.push_back ({ r, r->getValue(), state.getRawParameterValue (r->getParameterID())->load() });
    nameBefore = manager.getCurrentName();
    previewed = -1;
    manager.closeStep ({});
    rebuildTags();
    refilter();
    search.grabKeyboardFocus();
}

juce::StringArray PresetBrowser::tagsOf (int index) const
{
    const auto& p = manager.getPresets()[(size_t) index];
    juce::StringArray tags;
    if (p.category.isNotEmpty())
        tags.add (p.category);
    if (! p.factory)
        tags.add ("User");
    if (manager.isFavourite (index))
        tags.add ("Favourites");
    // What the preset uses.
    presets::PresetInfo info;
    presets::PresetContent content;
    const auto text = p.factory ? p.json : p.file.loadFileAsString();
    if (presets::PresetManager::parse (text, info, content).wasOk())
    {
        const auto any = [&content] (auto&& test) { return std::any_of (content.bands.begin(), content.bands.end(), test); };
        if (any ([] (const dsp::BandSettings& b) { return b.dynamic(); }))
            tags.add ("Dynamic");
        if (any ([] (const dsp::BandSettings& b) { return b.placement == dsp::StereoMode::Mid || b.placement == dsp::StereoMode::Side; }))
            tags.add ("Mid/Side");
    }
    return tags;
}

void PresetBrowser::rebuildTags()
{
    presetTags.clear();
    juce::StringArray all;
    for (int i = 0; i < (int) manager.getPresets().size(); ++i)
    {
        presetTags.push_back (tagsOf (i));
        for (const auto& t : presetTags.back())
            all.addIfNotAlreadyThere (t);
    }
    all.sortNatural();
    // Fixed order for the special tags, at the front.
    for (const auto* special : { "Mid/Side", "Dynamic", "User", "Favourites" })
        if (all.contains (special))
        {
            all.removeString (special);
            all.insert (0, special);
        }
    all.insert (0, "All");
    tagButtons.clear();
    for (const auto& t : all)
    {
        auto* b = tagButtons.add (new juce::TextButton (t));
        b->setClickingTogglesState (false);
        b->setToggleState (t == (activeTag.isEmpty() ? juce::String ("All") : activeTag), juce::dontSendNotification);
        b->onClick = [this, t] { setTag (t == "All" ? juce::String() : t); };
        addAndMakeVisible (b);
    }
    resized();
}

void PresetBrowser::setTag (const juce::String& tag)
{
    activeTag = tag;
    for (auto* b : tagButtons)
        b->setToggleState (b->getButtonText() == (tag.isEmpty() ? juce::String ("All") : tag), juce::dontSendNotification);
    refilter();
}

void PresetBrowser::setSearchText (const juce::String& text)
{
    search.setText (text, juce::dontSendNotification);
    refilter();
}

void PresetBrowser::refilter()
{
    shown.clear();
    const auto words = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "\"");
    const auto& presets = manager.getPresets();
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        const auto& p = presets[(size_t) i];
        if (activeTag.isNotEmpty() && (i >= (int) presetTags.size() || ! presetTags[(size_t) i].contains (activeTag)))
            continue;
        const auto haystack = (p.name + " " + p.category + " " + p.description + " " + p.useCase + " " + p.sourceType + " "
                               + (i < (int) presetTags.size() ? presetTags[(size_t) i].joinIntoString (" ") : juce::String()))
                                  .toLowerCase();
        bool all = true;
        for (const auto& w : words)
            if (w.isNotEmpty() && ! haystack.contains (w))
                all = false;
        if (all)
            shown.push_back (i);
    }
    list.updateContent();
    list.deselectAllRows();
    repaint();
}

void PresetBrowser::preview (int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    if (list.getSelectedRow() != row)
    {
        list.selectRow (row); // comes back here through selectedRowsChanged
        return;
    }
    previewed = shown[(size_t) row];
    manager.load (previewed, false);
    repaint (detailArea);
}

void PresetBrowser::commit()
{
    if (previewed < 0 && list.getSelectedRow() >= 0)
        preview (list.getSelectedRow());
    if (previewed >= 0)
        manager.closeStep ("Preset: " + manager.getCurrentName());
    previewed = -1;
    before.clear();
    if (onClose)
        onClose();
}

void PresetBrowser::cancel()
{
    if (previewed >= 0)
        manager.dropStep(); // what was only listened to is no step of the history
    if (previewed >= 0)
        for (auto& saved : before)
        {
            if (saved.parameter->getValue() != saved.normalised)
            {
                saved.parameter->beginChangeGesture();
                saved.parameter->setValueNotifyingHost (saved.normalised);
                saved.parameter->endChangeGesture();
            }
            // Exactly the value it had (a skewed range can move a normalised round trip by one ulp).
            state.getRawParameterValue (saved.parameter->getParameterID())->store (saved.raw);
        }
    manager.closeStep ("Presets heard"); // (a step only if something was changed by hand meanwhile)
    previewed = -1;
    before.clear();
    if (onClose)
        onClose();
}

bool PresetBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        cancel();
        return true;
    }
    return false;
}

void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    const auto& p = manager.getPresets()[(size_t) shown[(size_t) row]];
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.22f));
        g.fillRoundedRectangle (juce::Rectangle<int> (0, 0, width - 4, height).toFloat().reduced (0.0f, 1.0f), 6.0f);
    }
    g.setColour (juce::Colours::white.withAlpha (selected ? 1.0f : 0.90f));
    g.setFont (font (13.5f, true));
    g.drawText (p.name, 8, 2, width - 20, 17, juce::Justification::centredLeft);
    g.setColour (colours::textSecondary);
    g.setFont (font (11.5f));
    const auto tags = shown[(size_t) row] < (int) presetTags.size() ? presetTags[(size_t) shown[(size_t) row]].joinIntoString ("  ") : p.category;
    g.drawText (tags + (p.useCase.isNotEmpty() ? "   " + juce::String::charToString (0xb7) + "   " + p.useCase : juce::String()), 8, 18, width - 20, 14,
                juce::Justification::centredLeft);
}

void PresetBrowser::selectedRowsChanged (int lastRowSelected)
{
    preview (lastRowSelected);
}

void PresetBrowser::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    preview (row);
    commit();
}

void PresetBrowser::returnKeyPressed (int row)
{
    preview (row);
    commit();
}

void PresetBrowser::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xf4191d26), 0.0f, 0.0f, juce::Colour (0xf40f1218), 0.0f, (float) r.getHeight(), false));
    g.fillRect (r);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.fillRect (r.getRight() - 1, 0, 1, r.getHeight());
    auto head = r.reduced (14, 8).removeFromTop (22);
    g.setColour (colours::textPrimary);
    g.setFont (font (15.0f, true));
    g.drawText ("Presets", head, juce::Justification::centredLeft);
    g.setFont (font (12.0f));
    g.setColour (colours::textMuted);
    g.drawText (juce::String ((int) shown.size()) + " of " + juce::String ((int) manager.getPresets().size()), head, juce::Justification::centredRight);
    // Details of the previewed (or selected) preset.
    const int row = list.getSelectedRow();
    const int index = previewed >= 0 ? previewed : (row >= 0 && row < (int) shown.size() ? shown[(size_t) row] : -1);
    auto d = detailArea;
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.fillRect (d.removeFromTop (1));
    d.removeFromTop (6);
    if (index < 0 || index >= (int) manager.getPresets().size())
    {
        g.setColour (colours::textMuted);
        g.setFont (font (12.5f));
        g.drawFittedText ("Click a preset to hear it and to see its curve. Double-click or Load keeps it, Esc puts everything back.", d, juce::Justification::topLeft, 4);
        return;
    }
    const auto& p = manager.getPresets()[(size_t) index];
    g.setFont (font (12.5f));
    auto block = [&] (const juce::String& text, juce::Colour c) {
        if (text.isEmpty() || d.getHeight() < 14)
            return;
        g.setColour (c);
        const float width = (float) juce::jmax (1, d.getWidth());
        const int lines = juce::jmax (1, (int) std::ceil (1.08f * juce::GlyphArrangement::getStringWidth (font (12.5f), text) / width));
        const int h = juce::jmin (d.getHeight(), 16 * lines);
        g.drawFittedText (text, d.removeFromTop (h), juce::Justification::topLeft, juce::jmax (1, h / 16));
        d.removeFromTop (5);
    };
    block (p.description, colours::textPrimary);
    block (p.expectedResult, colours::textSecondary);
    block (p.warnings, colours::target);
}

void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced (14, 8);
    r.removeFromTop (27);
    search.setBounds (r.removeFromTop (28));
    r.removeFromTop (7);
    // Tag chips, wrapped over as many rows as needed.
    auto chips = r.removeFromTop (24);
    int x = chips.getX(), y = chips.getY();
    for (auto* b : tagButtons)
    {
        const int w = juce::jmax (38, (int) juce::GlyphArrangement::getStringWidth (font (12.0f), b->getButtonText()) + 18);
        if (x + w > r.getRight() && x > chips.getX())
        {
            x = chips.getX();
            y += 27;
            r.removeFromTop (27);
        }
        b->setBounds (x, y, w, 23);
        x += w + 5;
    }
    r.removeFromTop (8);
    auto buttons = r.removeFromBottom (30);
    cancelButton.setBounds (buttons.removeFromRight (92).reduced (1));
    buttons.removeFromRight (6);
    loadButton.setBounds (buttons.removeFromRight (92).reduced (1));
    r.removeFromBottom (6);
    detailArea = r.removeFromBottom (juce::jlimit (60, 118, r.getHeight() / 4));
    r.removeFromBottom (6);
    list.setBounds (r);
}

} // namespace zygote::eq::ui
