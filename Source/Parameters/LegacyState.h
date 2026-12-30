#pragma once

#include "DSP/Legacy/LegacyImport.h"

#include <juce_core/juce_core.h>

#include <functional>

namespace zygote::eq::params
{
/** The parameters of ZYGOTE EQ 0.1.0 to 0.6.0 (sessions with state version 1 to 5, presets with schema 1).

    read: the value of an old parameter in its natural unit (choices as index or name, switches as number or
    bool), void when the file does not have it. */
[[nodiscard]] dsp::legacy::Settings readLegacySettings (const std::function<juce::var (const juce::String& id)>& read);

/** Natural value of an old parameter from its normalised one (A/B/C slots stored normalised values). */
[[nodiscard]] double legacyFromNormalised (const juce::String& id, double normalised);

/** The values that kept their meaning (gains, character, scale excluded: it is part of the imported curve). */
struct LegacyGlobals
{
    double inputGainDb = 0.0, outputGainDb = 0.0, driveDb = 0.0;
    int character = 0;
};
[[nodiscard]] LegacyGlobals readLegacyGlobals (const std::function<juce::var (const juce::String& id)>& read);
} // namespace zygote::eq::params
