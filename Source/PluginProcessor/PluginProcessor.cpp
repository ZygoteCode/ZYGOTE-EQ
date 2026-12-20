#include "PluginProcessor/PluginProcessor.h"

#include "PluginEditor/PluginEditor.h"

namespace zygote::eq
{
ZygoteEqProcessor::ZygoteEqProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, &undoManager, "ZYGOTE_EQ_STATE", params::createParameterLayout()),
      reader (state)
{
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter (params::id::bypass));
    jassert (bypassParameter != nullptr);
    eq.setParameters (reader.read());
    analyzerPre.prepare (1 << 15);
    analyzerPost.prepare (1 << 15);
}

bool ZygoteEqProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void ZygoteEqProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate.store (sampleRate);
    eq.setParameters (reader.read());
    eq.prepare (sampleRate, maximumExpectedSamplesPerBlock, juce::jmax (1, getTotalNumInputChannels()));
    inputCopy.setSize (2, juce::jmax (1, maximumExpectedSamplesPerBlock), false, true, false);
    monoScratch.assign ((std::size_t) juce::jmax (1, maximumExpectedSamplesPerBlock), 0.0f);
    setLatencySamples (eq.getLatencySamples());
}

void ZygoteEqProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels();
    const int numSamples = buffer.getNumSamples();
    for (int c = numIn; c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, numSamples);

    const int channels = juce::jmin (numIn, dsp::EqProcessor::kMaxChannels);
    // Keep a copy of the input for the pre-EQ analyser and meters (sizes beyond the announced
    // maximum are processed in place without the copy rather than allocating here).
    const bool haveCopy = numSamples <= inputCopy.getNumSamples();
    if (haveCopy)
        for (int c = 0; c < channels; ++c)
            inputCopy.copyFrom (c, 0, buffer, c, 0, numSamples);

    eq.setParameters (reader.read());
    eq.process (buffer.getArrayOfWritePointers(), channels, numSamples);
    publish (haveCopy ? inputCopy : buffer, buffer, channels, haveCopy ? numSamples : 0);
}

void ZygoteEqProcessor::processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    // Not used while getBypassParameter() is provided; with zero latency the untouched buffer is
    // already the correct bypassed output.
}

void ZygoteEqProcessor::publish (const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output,
                                 int numChannels, int numSamples) noexcept
{
    const auto& t = eq.getBlockTelemetry();
    for (int c = 0; c < 2; ++c)
    {
        MeterState::raise (meters.inputPeak[c], t.inputPeak[c]);
        MeterState::raise (meters.outputPeak[c], t.outputPeak[c]);
    }
    meters.inputRmsDb.store (t.inputRmsDb, std::memory_order_relaxed);
    meters.outputRmsDb.store (t.outputRmsDb, std::memory_order_relaxed);
    meters.numChannels.store (juce::jmax (1, numChannels), std::memory_order_relaxed);

    if (numSamples <= 0 || numChannels <= 0 || (int) monoScratch.size() < numSamples)
        return;
    auto mono = [&] (const juce::AudioBuffer<float>& b, SpscRing& ring) {
        const float scale = 1.0f / (float) numChannels;
        for (int i = 0; i < numSamples; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < numChannels; ++c)
                s += b.getSample (c, i);
            monoScratch[(std::size_t) i] = s * scale;
        }
        ring.push (monoScratch.data(), numSamples);
    };
    mono (input, analyzerPre);
    mono (output, analyzerPost);
}

presets::PresetManager& ZygoteEqProcessor::getPresetManager()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (presetManager == nullptr)
        presetManager = std::make_unique<presets::PresetManager> (state);
    return *presetManager;
}

void ZygoteEqProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    tree.setProperty ("stateVersion", params::kStateVersion, nullptr);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZygoteEqProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml)); // version 1: no migration needed yet
}

juce::AudioProcessorEditor* ZygoteEqProcessor::createEditor()
{
    return new ZygoteEqEditor (*this);
}

} // namespace zygote::eq

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::eq::ZygoteEqProcessor();
}
