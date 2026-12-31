#pragma once

#include "Parameters/ParameterLayout.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

namespace zygote::eq::presets
{
/** Versioned, human-readable preset files (docs/PRESET_DESIGN.md).

    {
      "schema": "zygote-eq-preset", "schemaVersion": 2,
      "name": "...", "category": "...", "description": "...", "useCase": "...", "sourceType": "...",
      "expectedResult": "...", "warnings": "...", "author": "...", "version": "1.0.0",
      "bands": [ { "shape": "Bell", "frequency": 250.0, "gain": -3.5, "q": 1.4 },
                 { "shape": "Low Cut", "frequency": 80.0, "slope": 18, "q": 0.71 },
                 { "shape": "Bell", "frequency": 6500.0, "q": 2.0, "range": -6.0, "detection": "Fixed", "threshold": -27.0 } ],
      "parameters": { "scale": 1.0, "outputGain": 0.0, "character": "Clean" }
    }

    Fields missing from a band or from the parameters take their default value, so presets stay valid when new
    ones are added. Unknown keys are ignored. Values are clamped by the parameter range. Schema 1 (up to 0.6.0,
    the graphic equalizer) is still read: its curve is imported as free bands (LegacyState.h). */
struct PresetInfo
{
    juce::String key;          // "factory:<name>" or "user:<file name>"
    juce::String name, category, description, useCase, sourceType, expectedResult, warnings;
    bool factory = false;
    juce::File file;           // user presets
    juce::String json;         // factory presets (embedded text)
};

inline constexpr const char* kSchemaName = "zygote-eq-preset";
inline constexpr int kSchemaVersion = 2;

/** What a preset sets. */
struct PresetContent
{
    std::vector<dsp::BandSettings> bands;
    juce::NamedValueSet parameters; // natural units, by parameter id; only those that belong to no band
};

class PresetManager
{
public:
    PresetManager (juce::AudioProcessorValueTreeState& state, params::BandModel& model);

    /** Rescans the user folder (factory presets are read once from the binary). */
    void refresh();

    [[nodiscard]] const std::vector<PresetInfo>& getPresets() const noexcept { return presets; }
    [[nodiscard]] int getCurrentIndex() const;
    [[nodiscard]] juce::String getCurrentName() const;

    /** Message thread only. Applies the preset as host-visible parameter changes. asStep: a step of the undo history of its own; the
        browser, where one only listens, makes one step of all of them (closeStep). */
    bool load (int index, bool asStep = true);
    void closeStep (const juce::String& name) { model.closeUndoStep (name); }
    void dropStep() { model.dropUndoStep(); }
    bool loadNext (int direction);
    juce::Result applyJson (const juce::String& jsonText, const juce::String& displayName, bool asStep = true);

    juce::Result saveUser (const juce::String& name, const juce::String& category, const juce::String& description);
    juce::Result renameUser (int index, const juce::String& newName);
    juce::Result duplicate (int index);
    juce::Result deleteUser (int index);

    void toggleFavourite (int index);
    [[nodiscard]] bool isFavourite (int index) const;

    /** Serialises the current parameter values as preset JSON. */
    [[nodiscard]] juce::String captureCurrent (const juce::String& name, const juce::String& category,
                                               const juce::String& description) const;

    /** Parses and validates preset text of any schema; on success fills info (without key/file) and content. */
    static juce::Result parse (const juce::String& jsonText, PresetInfo& info, PresetContent& content);
    static juce::var bandToJson (const dsp::BandSettings& b);
    static dsp::BandSettings bandFromJson (const juce::var& v);

    static juce::File getRootDirectory();
    static juce::File getUserPresetDirectory();

    /** Tests only: redirects user presets and favourites to another folder (empty = default). */
    static void setRootDirectoryOverride (const juce::File& folder);

private:
    void loadFactoryPresets();
    void loadFavourites();
    void saveFavourites() const;
    void setCurrentName (const juce::String& name);

    juce::AudioProcessorValueTreeState& state;
    params::BandModel& model;
    std::vector<PresetInfo> factory, presets;
    juce::StringArray favourites;
};

} // namespace zygote::eq::presets
