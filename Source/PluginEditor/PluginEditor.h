#pragma once

#include "PluginProcessor/PluginProcessor.h"
#include "UI/BarButton.h"
#include "UI/GraphView.h"
#include "UI/MorphStrip.h"
#include "UI/PresetBar.h"
#include "UI/PresetBrowser.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote::eq
{
/** ZYGOTE EQ editor: one graph that fills the window (ui::GraphView), a bar above it (presets, undo, A / B / C)
    and one below (phase, analyser, character, match, output). There are no knobs, faders or pages: the bands
    are edited on the graph (docs/GRAPH_EQ.md). */
class ZygoteEqEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget
{
public:
    explicit ZygoteEqEditor (ZygoteEqProcessor&);
    ~ZygoteEqEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override { return view.keyPressed (key); }
    /** Finished tracks dropped on the graph: the plug-in learns their sound (docs/ADVICE.md section 5). */
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void setScaleFactor (float newScale) override;

    [[nodiscard]] ui::GraphView& graph() noexcept { return view; }
    /** UI size: the whole interface scaled by 75 to 200 %, on top of the host's own display scale. */
    void setUserZoom (float zoom);
    [[nodiscard]] float getUserZoom() const noexcept { return userZoom; }
    void setPalette (ui::Palette palette);
    void openPresetBrowser();
    [[nodiscard]] bool isBrowserOpen() const noexcept { return browser != nullptr && browser->isVisible(); }
    /** Values of the bars from the parameters (the timer calls it). */
    void refreshBars();
    /** Tests, tools: a picture of the whole editor without a window. */
    [[nodiscard]] juce::Image drawPicture (int frames = 90, float scale = 1.0f);

private:
    using Button = ui::BarButton;

    void showPhaseMenu();
    void showAnalyserMenu();
    void showCharacterMenu();
    void showModelMenu();
    void showMatchMenu();
    void showAdviceMenu();
    void learnFrom (const juce::StringArray& files);
    void showGainMenu();
    void showSlotMenu (int slot);
    void showMainMenu();
    void showHistory (bool undo);
    void showParameterMenu (const juce::String& parameterId, juce::Rectangle<float> where);
    void show (juce::PopupMenu& menu, juce::Component& target);
    void loadReferenceFile();
    void updateMatch();
    void updateMasking();
    void setMaskingTarget (std::uint64_t id);
    void setOption (const std::function<void (ui::GraphOptions&)>& change);
    void stepGlobal (const char* id, double by, double low, double high, double grid);
    [[nodiscard]] double global (const char* id) const;
    void startGraphics();

    static juce::var loadUiSettings();
    static void saveUiSetting (const juce::Identifier& key, const juce::var& value);

    ZygoteEqProcessor& processor;
    ui::ZygoteLookAndFeel look;
    ui::GraphView view;

    // Above the graph.
    ui::PresetBar presetBar;
    Button undoButton { "Undo", Button::Icon::Undo }, redoButton { "Redo", Button::Icon::Redo };
    std::array<Button, 3> slotButtons { Button { "A" }, Button { "B" }, Button { "C" } };
    ui::MorphStrip morphStrip;
    Button helpButton { "?" }, sizeButton { "Size", Button::Icon::Grow }, menuButton { "Menu", Button::Icon::Menu };

    // Below it.
    Button phaseButton { "Zero Latency" }, analyserButton { "Analyzer" }, characterButton { "Clean" }, modelButton { "Sum" }, sketchButton { "Sketch" },
        assistButton { "Assist" }, adviceButton { "Advise" }, matchButton { "Match" }, deltaButton { "Delta" }, pianoButton { "Piano" }, scaleButton { "Scale" }, gainButton { "Auto Gain" },
        outputButton { "Out" }, bypassButton { "Bypass", Button::Icon::Power };

    std::unique_ptr<ui::PresetBrowser> browser;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::AlertWindow> nameWindow;
    juce::TooltipWindow tooltips { this, 900 };

    float hostScale = 1.0f, userZoom = 1.0f;
    int ticks = 0;
    std::uint64_t maskingTarget = 0;
    bool showMatch = false, wantCpu = false;
    const char* steppedId = nullptr;
    double stepRest = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteEqEditor)
};

} // namespace zygote::eq
