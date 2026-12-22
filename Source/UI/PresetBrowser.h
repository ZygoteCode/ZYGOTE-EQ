#pragma once

#include "Presets/PresetManager.h"
#include "UI/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace zygote::eq::ui
{
/** Preset browser (0.5.0): search, tags and preview.

    The search matches the name, category, description, use case and source type (every word must
    match); the tags filter by category, by "Favourites" and "User", and by what a preset uses
    ("Adaptive", "Dynamic", "Linear phase" is not stored in presets, so not offered). A single click
    previews the preset (it is applied while the browser is open), LOAD or a double-click keeps it,
    CANCEL (or Escape) puts back every parameter as it was when the browser opened. */
class PresetBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    PresetBrowser (presets::PresetManager& manager, juce::AudioProcessorValueTreeState& state);

    /** Opens on the current values (remembered for CANCEL). */
    void open();
    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    /** Tests: the presets shown after filtering (indices into the manager's list). */
    [[nodiscard]] const std::vector<int>& visiblePresets() const noexcept { return shown; }
    void setSearchText (const juce::String& text);
    void setTag (const juce::String& tag);
    void preview (int row);
    void commit();
    void cancel();

private:
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;

    void rebuildTags();
    void refilter();
    [[nodiscard]] juce::StringArray tagsOf (int presetIndex) const;

    presets::PresetManager& manager;
    juce::AudioProcessorValueTreeState& state;
    juce::TextEditor search;
    juce::OwnedArray<juce::TextButton> tagButtons;
    juce::ListBox list { "Presets", this };
    juce::TextButton loadButton { "LOAD" }, cancelButton { "CANCEL" };
    std::vector<int> shown;
    std::vector<juce::StringArray> presetTags;
    juce::String activeTag;
    struct Saved
    {
        juce::RangedAudioParameter* parameter = nullptr;
        float normalised = 0.0f, raw = 0.0f;
    };
    std::vector<Saved> before; // values at open (CANCEL puts them back exactly)
    juce::String nameBefore;
    int previewed = -1;
    juce::Rectangle<int> detailArea;
};

} // namespace zygote::eq::ui
