#include "PluginProcessor/PluginProcessor.h"

#include "PluginEditor/PluginEditor.h"

namespace zygote::eq
{
//==================================================================================================
/** Service thread: linear-phase designs and the analysis of the input (never on the audio thread). */
class ZygoteEqProcessor::ServiceThread final : public juce::Thread
{
public:
    explicit ServiceThread (ZygoteEqProcessor& p) : juce::Thread ("ZYGOTE EQ service"), owner (p) {}

    void run() override
    {
        std::vector<float> scratch (8192);
        while (! threadShouldExit())
        {
            const bool designed = owner.serviceDesigns();
            const bool analysed = owner.serviceAnalysis (scratch);
            if (! designed && ! analysed)
                wait (owner.serviceIdleMilliseconds()); // patient when nothing can come: 50 ms, 10 ms while work is possible
        }
    }

private:
    ZygoteEqProcessor& owner;
};

//==================================================================================================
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
    analysisRing.prepare (1 << 16);
    detector.prepare (48000.0);
    finder.prepare (48000.0);
    loudnessIn.prepare (48000.0, 2);
    loudnessOut.prepare (48000.0, 2);
    service = std::make_unique<ServiceThread> (*this);
    service->startThread (juce::Thread::Priority::low);
    startTimerHz (10);
}

ZygoteEqProcessor::~ZygoteEqProcessor()
{
    stopTimer();
    service->stopThread (2000);
}

bool ZygoteEqProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

int ZygoteEqProcessor::latencyForCurrentParameters() const noexcept
{
    const auto p = reader.read();
    return p.phase == dsp::PhaseMode::Linear ? dsp::LinearPhaseEngine::latencyFor (currentSampleRate.load(), p.linearQuality) : 0;
}

void ZygoteEqProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate.store (sampleRate);
    const int channels = juce::jmax (1, getTotalNumInputChannels());
    {
        std::lock_guard<std::mutex> lock (serviceMutex); // the service thread must not design meanwhile
        eq.setParameters (reader.read());
        eq.prepare (sampleRate, maximumExpectedSamplesPerBlock, channels);
    }
    {
        std::lock_guard<std::mutex> lock (analysisMutex);
        detector.prepare (sampleRate);
        finder.prepare (sampleRate);
    }
    loudnessIn.prepare (sampleRate, channels);
    loudnessOut.prepare (sampleRate, channels);
    inputCopy.setSize (2, juce::jmax (1, maximumExpectedSamplesPerBlock), false, true, false);
    monoScratch.assign ((std::size_t) juce::jmax (1, maximumExpectedSamplesPerBlock), 0.0f);
    setLatencySamples (eq.getLatencySamples());
}

void ZygoteEqProcessor::timerCallback()
{
    // Latency changes (phase mode, linear quality) are reported from the message thread.
    const int latency = latencyForCurrentParameters();
    if (latency != getLatencySamples())
        setLatencySamples (latency);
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

    auto p = reader.read();
    if (levelMatched.load (std::memory_order_relaxed))
    {
        // A/B/C level matching: every curve is heard at the loudness of the input.
        p.gainComp = dsp::GainCompMode::Program;
        p.gainCompLoudness = true;
    }
    if (isNonRealtime())
    {
        // Offline rendering: designs happen here, so the render does not depend on thread timing.
        std::lock_guard<std::mutex> lock (serviceMutex);
        eq.serviceLinearPhase (p, serviceSolver);
    }
    eq.setParameters (p);
    eq.setAudition (auditionOn.load (std::memory_order_relaxed), auditionFreq.load (std::memory_order_relaxed),
                    auditionQ.load (std::memory_order_relaxed));
    eq.process (buffer.getArrayOfWritePointers(), channels, numSamples);
    publish (haveCopy ? inputCopy : buffer, buffer, channels, haveCopy ? numSamples : 0);
}

void ZygoteEqProcessor::processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    // Not used while getBypassParameter() is provided: the processor's own bypass keeps the dry
    // signal aligned with the latency.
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
    constexpr auto relaxed = std::memory_order_relaxed;
    meters.inputRmsDb.store (t.inputRmsDb, relaxed);
    meters.outputRmsDb.store (t.outputRmsDb, relaxed);
    meters.numChannels.store (juce::jmax (1, numChannels), relaxed);
    for (int k = 0; k < dsp::kNumAdaptiveBands; ++k)
    {
        meters.adaptiveGainDb[(std::size_t) k].store (t.adaptiveGainDb[(std::size_t) k], relaxed);
        meters.adaptiveLevelDb[(std::size_t) k].store (t.adaptiveLevelDb[(std::size_t) k], relaxed);
    }
    meters.gainCompDb.store (t.gainCompDb, relaxed);
    meters.playingLatency.store (t.latencySamples, relaxed);
    meters.linearPlaying.store (t.linearPlaying, relaxed);
    meters.phaseSwitching.store (t.phaseSwitching, relaxed);

    if (numSamples <= 0 || numChannels <= 0 || (int) monoScratch.size() < numSamples)
        return;

    if (loudnessReset.exchange (false, relaxed))
    {
        loudnessIn.reset();
        loudnessOut.reset();
    }
    loudnessIn.process (input.getArrayOfReadPointers(), numChannels, numSamples);
    loudnessOut.process (output.getArrayOfReadPointers(), numChannels, numSamples);
    meters.inMomentary.store ((float) loudnessIn.momentaryLufs(), relaxed);
    meters.inShortTerm.store ((float) loudnessIn.shortTermLufs(), relaxed);
    meters.inIntegrated.store ((float) loudnessIn.integratedLufs(), relaxed);
    meters.outMomentary.store ((float) loudnessOut.momentaryLufs(), relaxed);
    meters.outShortTerm.store ((float) loudnessOut.shortTermLufs(), relaxed);
    meters.outIntegrated.store ((float) loudnessOut.integratedLufs(), relaxed);

    auto mono = [&] (const juce::AudioBuffer<float>& b) {
        const float scale = 1.0f / (float) numChannels;
        for (int i = 0; i < numSamples; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < numChannels; ++c)
                s += b.getSample (c, i);
            monoScratch[(std::size_t) i] = s * scale;
        }
    };
    mono (input);
    analyzerPre.push (monoScratch.data(), numSamples);
    if (resonanceOn.load (relaxed) || problemsOn.load (relaxed))
        analysisRing.push (monoScratch.data(), numSamples);
    mono (output);
    analyzerPost.push (monoScratch.data(), numSamples);
}

//==================================================================================================
bool ZygoteEqProcessor::serviceDesigns()
{
    std::lock_guard<std::mutex> lock (serviceMutex);
    auto p = reader.read();
    if (levelMatched.load())
    {
        p.gainComp = dsp::GainCompMode::Program;
        p.gainCompLoudness = true;
    }
    return eq.serviceLinearPhase (p, serviceSolver);
}

bool ZygoteEqProcessor::serviceAnalysis (std::vector<float>& scratch)
{
    bool worked = false;
    int got;
    while ((got = analysisRing.pop (scratch.data(), (int) scratch.size())) > 0)
    {
        std::lock_guard<std::mutex> lock (analysisMutex);
        if (analysisReset.exchange (false))
        {
            detector.reset();
            finder.reset();
        }
        if (resonanceOn.load())
            detector.push (scratch.data(), got);
        if (problemsOn.load())
            finder.push (scratch.data(), got);
        worked = true;
    }
    if (analysisReset.load())
    {
        std::lock_guard<std::mutex> lock (analysisMutex);
        if (analysisReset.exchange (false))
        {
            detector.reset();
            finder.reset();
        }
    }
    return worked;
}

int ZygoteEqProcessor::serviceIdleMilliseconds() const noexcept
{
    // Linear-phase designs are possible only with linear phase selected, analysis only when switched on;
    // otherwise the thread wakes 20 times a second instead of 250.
    const bool possible = reader.read().phase == dsp::PhaseMode::Linear || resonanceOn.load() || problemsOn.load();
    return possible ? 10 : 50;
}

void ZygoteEqProcessor::runServiceOnce()
{
    std::vector<float> scratch (8192);
    serviceDesigns();
    serviceAnalysis (scratch);
}

void ZygoteEqProcessor::setAnalysisEnabled (bool resonances, bool problems) noexcept
{
    resonanceOn.store (resonances);
    problemsOn.store (problems);
}

std::vector<dsp::ResonanceDetector::Candidate> ZygoteEqProcessor::getResonanceCandidates (int maxCount)
{
    std::lock_guard<std::mutex> lock (analysisMutex);
    return detector.candidates (maxCount);
}

std::vector<dsp::ProblemFinder::Finding> ZygoteEqProcessor::getProblems (double& analysedSeconds)
{
    std::lock_guard<std::mutex> lock (analysisMutex);
    analysedSeconds = finder.analysedSeconds();
    return finder.findings();
}

void ZygoteEqProcessor::setAudition (bool on, double frequencyHz, double q) noexcept
{
    auditionFreq.store (frequencyHz);
    auditionQ.store (q);
    auditionOn.store (on);
}

//==================================================================================================
juce::ValueTree ZygoteEqProcessor::snapshot() const
{
    juce::ValueTree t ("SLOT");
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! params::isGlobalParameter (r->getParameterID()))
                t.setProperty (juce::Identifier (r->getParameterID()), r->getValue(), nullptr);
    return t;
}

void ZygoteEqProcessor::applySnapshot (const juce::ValueTree& t)
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const juce::Identifier pid (r->getParameterID());
            if (params::isGlobalParameter (r->getParameterID()) || ! t.hasProperty (pid))
                continue;
            r->beginChangeGesture();
            r->setValueNotifyingHost ((float) (double) t.getProperty (pid));
            r->endChangeGesture();
        }
}

void ZygoteEqProcessor::selectSlot (int slot)
{
    slot = juce::jlimit (0, kNumSlots - 1, slot);
    if (slot == activeSlot)
        return;
    slots[(std::size_t) activeSlot] = snapshot();
    if (slots[(std::size_t) slot].isValid())
        applySnapshot (slots[(std::size_t) slot]);
    else
        slots[(std::size_t) slot] = snapshot(); // an empty slot starts as a copy of the current curve
    activeSlot = slot;
}

void ZygoteEqProcessor::copySlot (int from, int to)
{
    from = juce::jlimit (0, kNumSlots - 1, from);
    to = juce::jlimit (0, kNumSlots - 1, to);
    if (from == to)
        return;
    if (from == activeSlot || ! slots[(std::size_t) from].isValid())
        slots[(std::size_t) from] = snapshot();
    slots[(std::size_t) to] = slots[(std::size_t) from].createCopy();
    if (to == activeSlot)
        applySnapshot (slots[(std::size_t) to]);
}

//==================================================================================================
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
    juce::ValueTree abc ("ABC");
    abc.setProperty ("active", activeSlot, nullptr);
    abc.setProperty ("levelMatch", levelMatched.load(), nullptr);
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto slot = s == activeSlot ? snapshot() : slots[(std::size_t) s];
        if (slot.isValid())
        {
            auto copy = slot.createCopy();
            copy.setProperty ("index", s, nullptr);
            abc.appendChild (copy, nullptr);
        }
    }
    tree.appendChild (abc, nullptr);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZygoteEqProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    const int version = (int) tree.getProperty ("stateVersion", 1);
    auto abc = tree.getChildWithName ("ABC");
    if (abc.isValid())
        tree.removeChild (abc, nullptr);
    state.replaceState (tree);

    if (version < 2)
    {
        // Version 1 had no phase engine, gain compensation or adaptive bands: their defaults apply.
        for (auto* p : getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto pid = r->getParameterID();
                const bool adaptiveParam = pid.length() > 3 && pid[0] == 'a' && juce::CharacterFunctions::isDigit (pid[1]) && pid[2] == '_';
                if (pid == params::id::phase || pid == params::id::linQuality || pid == params::id::gainComp
                    || pid == params::id::gainCompWeight || adaptiveParam)
                    r->setValueNotifyingHost (r->getDefaultValue());
            }
    }

    for (auto& s : slots)
        s = {};
    activeSlot = 0;
    levelMatched.store (false);
    if (abc.isValid())
    {
        activeSlot = juce::jlimit (0, kNumSlots - 1, (int) abc.getProperty ("active", 0));
        levelMatched.store ((bool) abc.getProperty ("levelMatch", false));
        for (const auto& child : abc)
        {
            const int index = (int) child.getProperty ("index", -1);
            if (index >= 0 && index < kNumSlots)
            {
                auto copy = child.createCopy();
                copy.removeProperty ("index", nullptr);
                slots[(std::size_t) index] = copy;
            }
        }
    }
    setLatencySamples (latencyForCurrentParameters());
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
