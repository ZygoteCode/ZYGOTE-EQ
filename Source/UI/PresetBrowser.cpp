#include "UI/PresetBrowser.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::eq::ui
{
PresetBrowser::PresetBrowser (presets::PresetManager& m, juce::AudioProcessorValueTreeState& s) : manager (m), state (s)
{
    setTitle ("Preset browser");
    setWantsKeyboardFocus (true);
    search.setTextToShowWhenEmpty ("Search presets (name, use, source...)", colours::textMuted);
    search.setTitle ("Search presets");
    search.onTextChange = [this] { refilter(); };
    search.onEscapeKey = [this] { cancel(); };
    search.onReturnKey = [this] { commit(); };
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, colours::panel);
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
    // What the preset uses, read from its parameters.
    presets::PresetInfo info;
    juce::var parameters;
    const auto text = p.factory ? p.json : p.file.loadFileAsString();
    if (presets::PresetManager::parse (text, info, parameters).wasOk())
    {
        bool adaptive = false, dynamic = false;
        if (auto* o = parameters.getDynamicObject())
            for (const auto& prop : o->getProperties())
            {
                const auto id = prop.name.toString();
                if (id.startsWith ("a") && id.endsWith ("_on") && (bool) prop.value)
                    adaptive = true;
                if (id == params::id::dynOn && (bool) prop.value)
                    dynamic = true;
            }
        if (adaptive)
            tags.add ("Adaptive");
        if (dynamic)
            tags.add ("Dynamic");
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
    for (const auto* special : { "Dynamic", "Adaptive", "User", "Favourites" })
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
    previewed = shown[(size_t) row];
    manager.load (previewed);
    repaint (detailArea);
}

void PresetBrowser::commit()
{
    if (previewed < 0 && list.getSelectedRow() >= 0)
        preview (list.getSelectedRow());
    previewed = -1;
    before.clear();
    if (onClose)
        onClose();
}

void PresetBrowser::cancel()
{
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
        g.fillRect (0, 0, width, height);
    }
    g.setColour (colours::textPrimary);
    g.setFont (font (14.0f, true));
    g.drawText (p.name, 10, 2, width - 20, 17, juce::Justification::centredLeft);
    g.setColour (colours::textSecondary);
    g.setFont (font (11.5f));
    const auto tags = shown[(size_t) row] < (int) presetTags.size() ? presetTags[(size_t) shown[(size_t) row]].joinIntoString ("  ") : p.category;
    g.drawText (tags + (p.useCase.isNotEmpty() ? "   |   " + p.useCase : juce::String()), 10, 18, width - 20, 14,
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
    g.fillAll (colours::background.withAlpha (0.96f));
    drawPanel (g, getLocalBounds().toFloat().reduced (4.0f), 8.0f);
    g.setColour (colours::textPrimary);
    g.setFont (displayFont (16.0f));
    g.drawText ("PRESETS", getLocalBounds().reduced (16, 10).removeFromTop (22), juce::Justification::centredLeft);
    g.setFont (font (12.0f));
    g.setColour (colours::textSecondary);
    g.drawText (juce::String ((int) shown.size()) + " of " + juce::String ((int) manager.getPresets().size()) + " presets   |   click: preview,  double-click / LOAD: keep,  Escape / CANCEL: undo the preview",
                getLocalBounds().reduced (16, 10).removeFromTop (22), juce::Justification::centredRight);
    // Details of the previewed (or selected) preset.
    const int row = list.getSelectedRow();
    const int index = previewed >= 0 ? previewed : (row >= 0 && row < (int) shown.size() ? shown[(size_t) row] : -1);
    if (index >= 0 && index < (int) manager.getPresets().size())
    {
        const auto& p = manager.getPresets()[(size_t) index];
        auto r = detailArea.reduced (10, 8);
        g.setColour (colours::textPrimary);
        g.setFont (font (15.0f, true));
        g.drawText (p.name, r.removeFromTop (22), juce::Justification::centredLeft);
        g.setFont (font (12.5f));
        auto block = [&] (const juce::String& title, const juce::String& text) {
            if (text.isEmpty())
                return;
            g.setColour (colours::textMuted);
            g.drawText (title.toUpperCase(), r.removeFromTop (16), juce::Justification::centredLeft);
            g.setColour (colours::textSecondary);
            const float width = (float) juce::jmax (1, r.getWidth());
            const int lines = 1 + (int) std::ceil (juce::GlyphArrangement::getStringWidth (font (12.5f), text) / width);
            const int h = juce::jmin (r.getHeight(), 18 * lines);
            g.drawFittedText (text, r.removeFromTop (h), juce::Justification::topLeft, 6);
            r.removeFromTop (4);
        };
        block ("Description", p.description);
        block ("Use", p.useCase);
        block ("Source", p.sourceType);
        block ("Expected result", p.expectedResult);
        block ("Warnings", p.warnings);
    }
}

void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    r.removeFromTop (26);
    auto top = r.removeFromTop (28);
    search.setBounds (top.removeFromLeft (juce::jmin (420, top.getWidth() / 2)));
    r.removeFromTop (6);
    // Tag chips, wrapped over as many rows as needed.
    auto chips = r.removeFromTop (26);
    int x = chips.getX(), y = chips.getY();
    for (auto* b : tagButtons)
    {
        const int w = juce::jmax (60, (int) juce::GlyphArrangement::getStringWidth (font (12.0f), b->getButtonText()) + 24);
        if (x + w > r.getRight())
        {
            x = chips.getX();
            y += 30;
            r.removeFromTop (30);
        }
        b->setBounds (x, y, w, 24);
        x += w + 6;
    }
    r.removeFromTop (8);
    auto buttons = r.removeFromBottom (32);
    cancelButton.setBounds (buttons.removeFromRight (110).reduced (2, 2));
    buttons.removeFromRight (8);
    loadButton.setBounds (buttons.removeFromRight (110).reduced (2, 2));
    r.removeFromBottom (8);
    detailArea = r.removeFromRight (juce::jmax (260, r.getWidth() / 3));
    r.removeFromRight (8);
    list.setBounds (r);
}

} // namespace zygote::eq::ui
