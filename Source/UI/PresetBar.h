#pragma once

#include "Presets/PresetManager.h"
#include "UI/BarButton.h"

namespace zygote::eq::ui
{
/** Preset browser strip: previous / next, categorised menu with favourites, favourite toggle,
    save, and a menu with rename, duplicate, delete and "show folder". All file operations run
    on the message thread; dialogs are asynchronous (no modal loops). */
class PresetBar final : public juce::Component
{
public:
    PresetBar (presets::PresetManager& manager, juce::AudioProcessorValueTreeState& state);
    ~PresetBar() override;

    void resized() override;

    /** Opens the browser (search, tags, preview): the editor shows it. */
    std::function<void()> onBrowse;

    /** Called periodically by the editor: refreshes the name and the "modified" marker. */
    void update();

private:
    void showPresetMenu();
    void showActionsMenu();
    void loadIndex (int index);
    void askForName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> onOk);
    void snapshotValues();
    bool valuesChanged() const;
    void showError (const juce::Result& r);

    presets::PresetManager& manager;
    juce::AudioProcessorValueTreeState& state;

    BarButton prevButton { "Previous preset", BarButton::Icon::Previous }, nextButton { "Next preset", BarButton::Icon::Next }, nameButton { "Preset" },
        favButton { "Favourite", BarButton::Icon::Star }, saveButton { "Save preset", BarButton::Icon::Save }, moreButton { "Preset actions", BarButton::Icon::More };
    std::vector<float> loadedValues;
    juce::String shownName;
    bool modified = false;
    double wheelSteps = 0.0;
    // Windows that ask or tell something: they go with the bar.
    juce::Component::SafePointer<juce::AlertWindow> nameWindow;
    juce::ScopedMessageBox message;
};

} // namespace zygote::eq::ui
