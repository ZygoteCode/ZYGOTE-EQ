#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/EqProcessor.h"
#include "Parameters/ParameterLayout.h"
#include "Presets/PresetManager.h"
#include "Utilities/SpscRing.h"

namespace zygote::eq
{
/** Lock-free meter values published by the audio thread once per block and read by the GUI.
    Peak fields hold the maximum since the GUI last read them (raise / take), so no short peak is
    lost whatever the relation between block size and GUI refresh rate. */
struct MeterState
{
    std::atomic<float> inputPeak[2] {}, outputPeak[2] {};
    std::atomic<float> inputRmsDb { -120.0f }, outputRmsDb { -120.0f };
    std::atomic<int> numChannels { 2 };

    static void raise (std::atomic<float>& a, float v) noexcept
    {
        float current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) noexcept { return a.exchange (0.0f, std::memory_order_relaxed); }
};

/** ZYGOTE EQ audio processor (JUCE side). All signal processing lives in the JUCE-independent
    zygote_eq_dsp library; this class adapts host callbacks, parameters, state and meters. */
class ZygoteEqProcessor final : public juce::AudioProcessor
{
public:
    ZygoteEqProcessor();
    ~ZygoteEqProcessor() override = default;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ZYGOTE EQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParameter; }

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return state; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const MeterState& getMeters() const noexcept { return meters; }
    MeterState& getMeters() noexcept { return meters; }

    /** Pre- and post-EQ mono signals for the spectrum analyser (GUI thread pops). */
    SpscRing& getAnalyzerInput() noexcept { return analyzerPre; }
    SpscRing& getAnalyzerOutput() noexcept { return analyzerPost; }
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }

    /** Created on first use, on the message thread (reads preset files). */
    presets::PresetManager& getPresetManager();

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;
    void publish (const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output, int numChannels, int numSamples) noexcept;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    dsp::EqProcessor eq;
    MeterState meters;
    SpscRing analyzerPre, analyzerPost;
    juce::AudioBuffer<float> inputCopy;
    std::vector<float> monoScratch;
    std::atomic<double> currentSampleRate { 48000.0 };
    juce::AudioParameterBool* bypassParameter = nullptr;
    std::unique_ptr<presets::PresetManager> presetManager;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteEqProcessor)
};

} // namespace zygote::eq
