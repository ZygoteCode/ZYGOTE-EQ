// Loads the BUILT "ZYGOTE EQ.vst3" through JUCE's VST3 hosting code (Steinberg interfaces), as a
// host would: identity, latency, parameters, bypass, processing at several rates, state.
#include <juce_audio_processors/juce_audio_processors.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#ifndef ZYGOTE_EQ_VST3_PATH
 #error "ZYGOTE_EQ_VST3_PATH must point to the built .vst3 bundle"
#endif

namespace
{
std::unique_ptr<juce::AudioPluginInstance> loadPlugin (double fs, int block)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_EQ_VST3_PATH);
    REQUIRE (types.size() == 1);
    juce::String error;
    auto instance = format.createInstanceFromDescription (*types[0], fs, block, error);
    INFO ("error: " << error);
    REQUIRE (instance != nullptr);
    return instance;
}

juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* prm : p.getParameters())
        if (prm->getName (64) == name)
            return prm;
    return nullptr;
}
} // namespace

TEST_CASE ("The built VST3 is discovered with the right identity", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_EQ_VST3_PATH);
    REQUIRE (types.size() == 1);
    CHECK (types[0]->name == "ZYGOTE EQ");
    CHECK (types[0]->manufacturerName == "ZygoteCode");
    CHECK (types[0]->category.containsIgnoreCase ("EQ"));
    CHECK_FALSE (types[0]->isInstrument);
}

TEST_CASE ("The built VST3 processes audio in a VST3 host", "[vst3]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    juce::ScopedJuceInitialiser_GUI juce;
    auto plugin = loadPlugin (fs, 512);
    plugin->enableAllBuses();
    plugin->setPlayConfigDetails (2, 2, fs, 512);
    plugin->prepareToPlay (fs, 512);
    CHECK (plugin->getLatencySamples() == 0);
    CHECK (plugin->getBypassParameter() != nullptr);

    CHECK (plugin->getParameters().size() >= 459);
    for (const auto& [name, value] : { std::pair { "Band 1 Used", 1.0f }, { "Band 1 Gain", 0.75f } }) // a bell of +15 dB at 1 kHz
    {
        auto* p = findParameter (*plugin, name);
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (value);
    }

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    juce::Random rng (3);
    bool changed = false;
    for (int b = 0; b < (int) (fs / 512.0); ++b)
    {
        juce::AudioBuffer<float> input (2, 512);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                input.setSample (c, i, 0.25f * (rng.nextFloat() * 2.0f - 1.0f));
        buffer.makeCopyOf (input);
        plugin->processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
            {
                REQUIRE (std::isfinite (buffer.getSample (c, i)));
                changed = changed || buffer.getSample (c, i) != input.getSample (c, i);
            }
    }
    CHECK (changed);
    plugin->releaseResources();
}

TEST_CASE ("Plugin state survives a host save / load cycle", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto a = loadPlugin (48000.0, 256);
    auto b = loadPlugin (48000.0, 256);
    auto* prm = findParameter (*a, "Band 7 Gain");
    REQUIRE (prm != nullptr);
    prm->setValueNotifyingHost (0.25f);
    juce::MemoryBlock state;
    a->getStateInformation (state);
    b->setStateInformation (state.getData(), (int) state.getSize());
    auto* restored = findParameter (*b, "Band 7 Gain");
    REQUIRE (restored != nullptr);
    CHECK (std::abs (restored->getValue() - 0.25f) < 1.0e-3f);
}

TEST_CASE ("Linear phase reports its latency through the VST3 interface", "[vst3][linear]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto plugin = loadPlugin (48000.0, 512);
    plugin->enableAllBuses();
    plugin->setPlayConfigDetails (2, 2, 48000.0, 512);
    auto* phase = findParameter (*plugin, "Phase Mode");
    REQUIRE (phase != nullptr);
    phase->setValueNotifyingHost (1.0f); // Linear Phase (default quality High: 8192 taps)
    plugin->prepareToPlay (48000.0, 512);
    CHECK (plugin->getLatencySamples() == 8192 / 2);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 40; ++b)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, (b == 0 && i == 0) ? 1.0f : 0.0f);
        plugin->processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                REQUIRE (std::isfinite (buffer.getSample (c, i)));
    }
    plugin->releaseResources();
}
