#include "PluginProcessor/PluginProcessor.h"

#include "Parameters/LegacyState.h"
#include "PluginEditor/PluginEditor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>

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
            const bool masked = owner.serviceMasking (scratch);
            owner.advice.drain();
            if (! designed && ! analysed && ! masked)
                wait (owner.serviceIdleMilliseconds()); // patient when nothing can come: 50 ms, 10 ms while work is possible
        }
    }

private:
    ZygoteEqProcessor& owner;
};

//==================================================================================================
/** Analyses a reference audio file for the match EQ (background thread, any sample rate). */
class ZygoteEqProcessor::MatchLoader final : public juce::Thread
{
public:
    MatchLoader (ZygoteEqProcessor& p, juce::File f) : juce::Thread ("ZYGOTE EQ match loader"), owner (p), file (std::move (f)) {}

    void run() override
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> audio (formats.createReaderFor (file));
        if (audio == nullptr || audio->lengthInSamples <= 0 || audio->sampleRate <= 0.0)
        {
            owner.matchProgress.store (-2.0f);
            return;
        }
        dsp::SpectrumMatcher::Accumulator acc;
        acc.prepare (audio->sampleRate);
        constexpr int block = 65536;
        const int channels = (int) juce::jlimit (1u, 8u, audio->numChannels);
        juce::AudioBuffer<float> buffer (channels, block);
        std::vector<float> mono ((std::size_t) block);
        const auto length = audio->lengthInSamples;
        for (juce::int64 pos = 0; pos < length && ! threadShouldExit(); pos += block)
        {
            const int n = (int) std::min<juce::int64> (block, length - pos);
            audio->read (&buffer, 0, n, pos, true, true);
            for (int i = 0; i < n; ++i)
            {
                float s = 0.0f;
                for (int c = 0; c < channels; ++c)
                    s += buffer.getSample (c, i);
                mono[(std::size_t) i] = s / (float) channels;
            }
            acc.push (mono.data(), n);
            owner.matchProgress.store ((float) ((double) (pos + n) / (double) length));
        }
        if (threadShouldExit())
            return;
        if (! acc.hasData())
        {
            owner.matchProgress.store (-2.0f);
            return;
        }
        {
            std::lock_guard<std::mutex> lock (owner.matchMutex);
            owner.matchRef.setPowers (acc.powers(), acc.seconds());
            owner.matchRefName = file.getFileName();
        }
        owner.matchProgress.store (-1.0f);
    }

private:
    ZygoteEqProcessor& owner;
    juce::File file;
};

//==================================================================================================
ZygoteEqProcessor::ZygoteEqProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, &undoManager, "ZYGOTE_EQ_STATE", params::createParameterLayout()),
      reader (state),
      model (state, undoManager)
{
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter (params::id::bypass));
    jassert (bypassParameter != nullptr);
    eq.setParameters (reader.read());
    analyzerPre.prepare (1 << 15);
    analyzerSc.prepare (1 << 15);
    maskRing.prepare (1 << 16);
    maskingId = MaskingRegistry::instance().join ({});
    analyzerPost.prepare (1 << 15);
    analysisRing.prepare (1 << 16);
    matchRefRing.prepare (1 << 17);
    matchSrcRing.prepare (1 << 17);
    matchRef.prepare (48000.0);
    matchSrc.prepare (48000.0);
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! params::isGlobalParameter (r->getParameterID()))
                state.addParameterListener (r->getParameterID(), this);
    detector.prepare (48000.0);
    finder.prepare (48000.0);
    loudnessIn.prepare (48000.0, 2);
    loudnessOut.prepare (48000.0, 2);
    service = std::make_unique<ServiceThread> (*this);
    // Not a low priority: this thread shares locks with the message thread, and on a processor that is full it would hold them
    // without ever getting its turn. The audio threads of the host stand far above both.
    service->startThread (juce::Thread::Priority::normal);
    startTimerHz (30); // latency reports and MIDI-learned controller moves
}

ZygoteEqProcessor::~ZygoteEqProcessor()
{
    stopTimer();
    // Never with a timeout: a timed-out stopThread() kills the thread (TerminateThread on Windows),
    // which can leave a lock (the heap's, a mutex) held for ever. On a loaded machine a thread may need more
    // than a few seconds to be scheduled; both loops check the exit flag.
    if (matchLoader != nullptr)
        matchLoader->stopThread (-1);
    service->stopThread (-1);
    MaskingRegistry::instance().leave (maskingId);
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! params::isGlobalParameter (r->getParameterID()))
                state.removeParameterListener (r->getParameterID(), this);
}

bool ZygoteEqProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (in.isDisabled() || in.size() < 1 || in.size() > kMaxBusChannels)
        return false; // mono, stereo and surround up to 9.1.6 (0.6.0)
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

int ZygoteEqProcessor::latencyForCurrentParameters() const noexcept
{
    const auto p = reader.read();
    return dsp::isFirPhase (p.phase) ? dsp::LinearPhaseEngine::latencyFor (currentSampleRate.load(), p.linearQuality, p.phase == dsp::PhaseMode::Natural) : 0;
}

void ZygoteEqProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate.store (sampleRate);
    const int busChannels = juce::jlimit (1, kMaxBusChannels, getMainBusNumInputChannels());
    auto busLayout = getBus (true, 0) != nullptr ? getBus (true, 0)->getCurrentLayout() : juce::AudioChannelSet();
    if (busLayout.size() != busChannels)
        busLayout = juce::AudioChannelSet::canonicalChannelSet (busChannels);
    {
        std::lock_guard<std::mutex> lock (serviceMutex); // the service thread must not design meanwhile
        groups = channelGroupsFor (busLayout);
        numGroups.store ((int) groups.size());
        mainChannels = { groups[0].channel[0], groups[0].channel[groups[0].count > 1 ? 1 : 0] };
        const auto p = reader.read();
        eq.setParameters (groupParameters (p, 0));
        eq.prepare (sampleRate, maximumExpectedSamplesPerBlock, groups[0].count);
        groupEq.resize (groups.size() - 1);
        for (size_t g = 1; g < groups.size(); ++g)
        {
            auto& e = groupEq[g - 1];
            if (e == nullptr)
                e = std::make_unique<dsp::EqProcessor>();
            e->setParameters (groupParameters (p, (int) g));
            e->prepare (sampleRate, maximumExpectedSamplesPerBlock, groups[g].count);
        }
    }
    {
        std::array<double, kMaxBusChannels> weights {};
        for (int c = 0; c < busChannels; ++c)
            weights[(size_t) c] = busChannels > 2 ? loudnessWeightFor (busLayout.getTypeOfChannel (c)) : 1.0;
        loudnessIn.setChannelWeights (weights.data(), busChannels);
        loudnessOut.setChannelWeights (weights.data(), busChannels);
    }
    {
        std::lock_guard<std::mutex> lock (analysisMutex);
        detector.prepare (sampleRate);
        finder.prepare (sampleRate);
    }
    loudnessIn.prepare (sampleRate, busChannels);
    loudnessOut.prepare (sampleRate, busChannels);
    {
        // The captured spectra survive a new prepare (hosts call it on every transport start).
        std::lock_guard<std::mutex> lock (matchMutex);
        for (auto* acc : { &matchRef, &matchSrc })
        {
            const auto powers = acc->powers();
            const double seconds = acc->seconds();
            const bool had = acc->hasData();
            acc->prepare (sampleRate);
            if (had)
                acc->setPowers (powers, seconds);
        }
    }
    scMono.assign ((std::size_t) juce::jmax (1, maximumExpectedSamplesPerBlock), 0.0f);
    inputCopy.setSize (juce::jmax (2, busChannels), juce::jmax (1, maximumExpectedSamplesPerBlock), false, true, false);
    advice.prepare (sampleRate);
    monoScratch.assign ((std::size_t) juce::jmax (1, maximumExpectedSamplesPerBlock), 0.0f);
    scSpectrumMono.assign ((std::size_t) juce::jmax (1, maximumExpectedSamplesPerBlock), 0.0f);
    setLatencySamples (eq.getLatencySamples());
}

void ZygoteEqProcessor::timerCallback()
{
    applyMidiChanges();
    // Latency changes (phase mode, linear quality) are reported from the message thread.
    const int latency = latencyForCurrentParameters();
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

void ZygoteEqProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    if (! midi.isEmpty())
    {
        handleMidi (midi);
        midi.clear(); // an effect: nothing goes out
    }
    const int numIn = getMainBusNumInputChannels();
    const int numSamples = buffer.getNumSamples();
    for (int c = numIn; c < getMainBusNumOutputChannels(); ++c)
        buffer.clear (c, 0, numSamples);

    // Optional sidechain (second input bus) for the dynamic bands and the match capture.
    const float* sidechain[2] = { nullptr, nullptr };
    int sidechainChannels = 0;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        const auto sc = getBusBuffer (buffer, true, 1);
        sidechainChannels = juce::jmin (2, sc.getNumChannels());
        for (int c = 0; c < sidechainChannels; ++c)
            sidechain[c] = sc.getReadPointer (c);
    }

    const int totalChannels = std::min ({ numIn, (int) kMaxBusChannels, inputCopy.getNumChannels() });
    const ChannelGroup mainGroup = groups.empty() ? ChannelGroup { juce::jmin (numIn, 2), { 0, numIn > 1 ? 1 : 0 } } : groups[0];
    const int channels = juce::jmin (mainGroup.count, numIn);
    // Keep a copy of the input for the pre-EQ analyser and meters (sizes beyond the announced
    // maximum are processed in place without the copy rather than allocating here).
    const bool haveCopy = numSamples <= inputCopy.getNumSamples();
    if (haveCopy)
        for (int c = 0; c < totalChannels; ++c)
            inputCopy.copyFrom (c, 0, buffer, c, 0, numSamples);

    auto p = reader.read();
    if (previewOn.load (std::memory_order_acquire))
    {
        // Never waits: while the message thread writes a new preview, the last one plays on.
        const juce::SpinLock::ScopedTryLockType guard (previewLock);
        if (guard.isLocked())
            previewPlaying = preview;
        applyPreview (p, previewPlaying);
    }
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
        eq.serviceLinearPhase (groupParameters (p, 0));
        for (size_t g = 1; g < groups.size() && g - 1 < groupEq.size(); ++g)
            groupEq[g - 1]->serviceLinearPhase (groupParameters (p, (int) g));
    }
    // Surround: every group switches its latency in the same block (when all of them are ready).
    bool gate = eq.phaseTargetReady();
    for (size_t g = 0; g < groupEq.size(); ++g)
        gate = gate && groupEq[g]->phaseTargetReady();
    eq.setSwitchGate (gate || groupEq.empty());
    eq.setParameters (groupParameters (p, 0));
    const auto listening = getListening();
    eq.setListening (listening);
    eq.setWatchedBand (watchedBand.load (std::memory_order_relaxed));
    {
        float* mainPointers[2] = { buffer.getWritePointer (mainGroup.channel[0]),
                                   buffer.getWritePointer (mainGroup.count > 1 ? mainGroup.channel[1] : mainGroup.channel[0]) };
        eq.process (mainPointers, channels, numSamples, sidechainChannels > 0 ? sidechain : nullptr, sidechainChannels);
    }
    const double gcDb = eq.gainCompensationDb();
    for (size_t g = 1; g < groups.size() && g - 1 < groupEq.size(); ++g)
    {
        const auto& grp = groups[g];
        auto& e = *groupEq[g - 1];
        if (grp.channel[0] >= numIn || grp.channel[1] >= numIn)
            continue;
        float* pointers[2] = { buffer.getWritePointer (grp.channel[0]), buffer.getWritePointer (grp.channel[1]) };
        e.setSwitchGate (gate);
        e.setParameters (groupParameters (p, (int) g));
        e.setListening (listening);
        e.setGainCompFollow (true, gcDb); // linked levels: the front pair's gain compensation for every channel
        e.process (pointers, grp.count, numSamples, sidechainChannels > 0 ? sidechain : nullptr, sidechainChannels);
    }
    publish (haveCopy ? inputCopy : buffer, buffer, totalChannels, channels, haveCopy ? numSamples : 0, sidechain, sidechainChannels);
}

void ZygoteEqProcessor::setEditorOpen (bool isOpen)
{
    advice.setOpen (isOpen);
    editorOpen.store (isOpen);
}

void ZygoteEqProcessor::applyPreview (dsp::EqParameters& p, const Preview& what) const noexcept
{
    p.bands = what.bands;
    if (p.gainComp == dsp::GainCompMode::Off && ! levelMatched.load (std::memory_order_relaxed))
        p.outputGainDb += what.trimDb;
}

void ZygoteEqProcessor::setPreview (const std::array<dsp::BandSettings, (std::size_t) dsp::kNumBands>& bands, double trimDb)
{
    {
        const juce::SpinLock::ScopedLockType guard (previewLock);
        preview.bands = bands;
        preview.trimDb = juce::jlimit (-24.0, 24.0, trimDb);
    }
    previewOn.store (true, std::memory_order_release);
}

void ZygoteEqProcessor::clearPreview()
{
    previewOn.store (false, std::memory_order_release);
}

dsp::EqParameters ZygoteEqProcessor::heardParameters() const
{
    auto p = reader.read();
    if (previewOn.load (std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedLockType guard (previewLock);
        applyPreview (p, preview);
    }
    return p;
}

void ZygoteEqProcessor::setListening (const dsp::Listening& l) noexcept
{
    listenHz.store (l.frequency);
    listenQ.store (l.q);
    listenBand.store (l.band);
    listenMode.store (static_cast<int> (l.mode));
}

dsp::Listening ZygoteEqProcessor::getListening() const noexcept
{
    constexpr auto relaxed = std::memory_order_relaxed;
    dsp::Listening l;
    l.mode = static_cast<dsp::Listening::Mode> (juce::jlimit (0, 5, listenMode.load (relaxed)));
    l.band = listenBand.load (relaxed);
    l.frequency = listenHz.load (relaxed);
    l.q = listenQ.load (relaxed);
    return l;
}

int ZygoteEqProcessor::parameterIndex (const juce::String& parameterId) const
{
    const auto& ps = getParameters();
    for (int i = 0; i < ps.size(); ++i)
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (ps[i]); r != nullptr && r->getParameterID() == parameterId)
            return i;
    return -1;
}

void ZygoteEqProcessor::startMidiLearn (const juce::String& parameterId)
{
    midiLearnParam.store (parameterIndex (parameterId));
}

juce::String ZygoteEqProcessor::midiLearnTarget() const
{
    const int i = midiLearnParam.load();
    if (i < 0 || i >= getParameters().size())
        return {};
    auto* r = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[i]);
    return r != nullptr ? r->getParameterID() : juce::String();
}

int ZygoteEqProcessor::midiKeyFor (const juce::String& parameterId) const
{
    const int index = parameterIndex (parameterId);
    if (index < 0)
        return -1;
    for (int k = 0; k < kMidiKeys; ++k)
        if (midiMap[(std::size_t) k].load() == index + 1)
            return k;
    return -1;
}

void ZygoteEqProcessor::forgetMidi (const juce::String& parameterId)
{
    const int index = parameterIndex (parameterId);
    for (auto& m : midiMap)
        if (index >= 0 && m.load() == index + 1)
            m.store (0);
}

void ZygoteEqProcessor::handleMidi (const juce::MidiBuffer& midi) noexcept
{
    constexpr auto relaxed = std::memory_order_relaxed;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (! msg.isController())
            continue;
        const int key = (msg.getChannel() - 1) * 128 + msg.getControllerNumber();
        if (key < 0 || key >= kMidiKeys)
            continue;
        const int learning = midiLearnParam.load (relaxed);
        if (learning >= 0)
        {
            // Learn: this controller now drives the parameter (and nothing else drives it).
            for (auto& m : midiMap)
                if (m.load (relaxed) == learning + 1)
                    m.store (0, relaxed);
            midiMap[(std::size_t) key].store (learning + 1, relaxed);
            midiLearnParam.store (-1, relaxed);
            continue;
        }
        const int mapped = midiMap[(std::size_t) key].load (relaxed);
        if (mapped <= 0)
            continue;
        int start1, size1, start2, size2;
        midiFifo.prepareToWrite (1, start1, size1, start2, size2);
        if (size1 + size2 < 1)
            continue; // full: the message thread is behind, drop the move
        midiFifoData[(std::size_t) (size1 > 0 ? start1 : start2)] = { mapped - 1, (float) msg.getControllerValue() / 127.0f };
        midiFifo.finishedWrite (1);
    }
}

void ZygoteEqProcessor::applyMidiChanges()
{
    // Only the last value of each parameter in this batch, applied as a gesture (hosts record it).
    std::vector<std::pair<int, float>> latest;
    int start1, size1, start2, size2;
    midiFifo.prepareToRead (midiFifo.getNumReady(), start1, size1, start2, size2);
    auto take = [&] (int start, int size) {
        for (int i = 0; i < size; ++i)
        {
            const auto& [index, value] = midiFifoData[(std::size_t) (start + i)];
            auto it = std::find_if (latest.begin(), latest.end(), [index = index] (const auto& e) { return e.first == index; });
            if (it != latest.end())
                it->second = value;
            else
                latest.emplace_back (index, value);
        }
    };
    take (start1, size1);
    take (start2, size2);
    midiFifo.finishedRead (size1 + size2);
    for (const auto& [index, value] : latest)
        if (index >= 0 && index < getParameters().size())
        {
            auto* p = getParameters()[index];
            p->beginChangeGesture();
            p->setValueNotifyingHost (value);
            p->endChangeGesture();
        }
}

void ZygoteEqProcessor::processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    // Not used while getBypassParameter() is provided: the processor's own bypass keeps the dry
    // signal aligned with the latency.
}

void ZygoteEqProcessor::publish (const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output, int totalChannels,
                                 int numChannels, int numSamples, const float* const* sidechain, int sidechainChannels) noexcept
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
    for (int k = 0; k < dsp::kNumBands; ++k)
    {
        meters.bandGainDb[(std::size_t) k].store (t.bandGainDb[(std::size_t) k], relaxed);
        meters.bandLevelDb[(std::size_t) k].store (t.bandLevelDb[(std::size_t) k], relaxed);
        meters.bandThresholdDb[(std::size_t) k].store (t.bandThresholdDb[(std::size_t) k], relaxed);
        meters.bandActionDb[(std::size_t) k].store (t.bandActionDb[(std::size_t) k], relaxed);
    }
    for (std::size_t m = 0; m < t.spectralActing.size(); ++m)
    {
        if (t.spectralActing[m])
            for (std::size_t c = 0; c < t.spectralGainDb[m].size(); ++c)
                meters.spectralGainDb[m][c].store (t.spectralGainDb[m][c], relaxed);
        meters.spectralActing[m].store (t.spectralActing[m], relaxed);
    }
    for (int c = t.watchedLow; c < t.watchedHigh; ++c)
    {
        meters.watchedLevelDb[(std::size_t) c].store (t.watchedLevelDb[(std::size_t) c], relaxed);
        meters.watchedThresholdDb[(std::size_t) c].store (t.watchedThresholdDb[(std::size_t) c], relaxed);
    }
    meters.watchedLow.store (t.watchedLow, relaxed);
    meters.watchedHigh.store (t.watchedHigh, relaxed);
    meters.dynamicsActive.store (t.dynamicsActive, relaxed);
    meters.gainCompDb.store (t.gainCompDb, relaxed);
    meters.playingLatency.store (t.latencySamples, relaxed);
    meters.linearPlaying.store (t.linearPlaying, relaxed);
    meters.naturalPlaying.store (t.naturalPlaying, relaxed);
    meters.phaseSwitching.store (t.phaseSwitching, relaxed);
    meters.sidechainPresent.store (t.sidechainPresent, relaxed);
    MeterState::raise (meters.sidechainPeak, t.sidechainPeak);

    if (numSamples <= 0 || numChannels <= 0 || (int) monoScratch.size() < numSamples)
        return;

    if (loudnessReset.exchange (false, relaxed))
    {
        loudnessIn.reset();
        loudnessOut.reset();
    }
    // Loudness and true peak over every channel of the bus (BS.1770 weights); the spectra show the front pair.
    loudnessIn.process (input.getArrayOfReadPointers(), totalChannels, numSamples);
    loudnessOut.process (output.getArrayOfReadPointers(), totalChannels, numSamples);
    const bool display = editorOpen.load (relaxed);
    if (display)
    {
        advice.push (input.getReadPointer (mainChannels[0]), numChannels > 1 ? input.getReadPointer (mainChannels[1]) : nullptr, numSamples);
        // True peaks are shown by the editor only: no cost while it is closed.
        truePeakIn.process (input.getArrayOfReadPointers(), totalChannels, numSamples);
        truePeakOut.process (output.getArrayOfReadPointers(), totalChannels, numSamples);
        MeterState::raise (meters.inputTruePeak, truePeakIn.take());
        MeterState::raise (meters.outputTruePeak, truePeakOut.take());
    }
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
                s += b.getSample (mainChannels[(std::size_t) c], i);
            monoScratch[(std::size_t) i] = s * scale;
        }
    };
    // The mono mixdowns only when something reads them (display, analysis, capture, masking).
    const bool analysis = resonanceOn.load (relaxed) || problemsOn.load (relaxed);
    const bool captureOutput = captureSrc.load (relaxed);
    const bool masking = MaskingRegistry::instance().watched();
    const bool captureInput = captureRef.load (relaxed) && ! captureRefSidechain.load (relaxed);
    if (display || captureInput)
        mono (input);
    if (display)
        analyzerPre.push (monoScratch.data(), numSamples);
    if (captureRef.load (relaxed))
    {
        if (! captureRefSidechain.load (relaxed))
            matchRefRing.push (monoScratch.data(), numSamples);
        else if (sidechainChannels > 0 && (int) scMono.size() >= numSamples)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                float s = 0.0f;
                for (int c = 0; c < sidechainChannels; ++c)
                    s += sidechain[c][i];
                scMono[(std::size_t) i] = s / (float) sidechainChannels;
            }
            matchRefRing.push (scMono.data(), numSamples);
        }
    }
    if (display || masking || analysis || captureOutput)
        mono (output);
    if (display)
        analyzerPost.push (monoScratch.data(), numSamples);
    // The detectors and the match hear what comes out: a corrected problem disappears from the list.
    if (analysis)
        analysisRing.push (monoScratch.data(), numSamples);
    if (captureOutput)
        matchSrcRing.push (monoScratch.data(), numSamples);
    if (masking)
        maskRing.push (monoScratch.data(), numSamples); // what the other instances see of this one
    if (display && sidechainSpectrum.load (relaxed) && sidechainChannels > 0 && (int) scSpectrumMono.size() >= numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < sidechainChannels; ++c)
                s += sidechain[c][i];
            scSpectrumMono[(std::size_t) i] = s / (float) sidechainChannels;
        }
        analyzerSc.push (scSpectrumMono.data(), numSamples);
    }
}

void ZygoteEqProcessor::updateTrackProperties (const TrackProperties& properties)
{
    if (properties.name.has_value() && properties.name->isNotEmpty())
        MaskingRegistry::instance().rename (maskingId, *properties.name);
}

bool ZygoteEqProcessor::serviceMasking (std::vector<float>& scratch)
{
    bool worked = false;
    const double fs = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    std::lock_guard<std::mutex> lock (maskMutex);
    if (std::abs (fs - maskRate) > 0.5)
    {
        maskAnalyzer.configure (fs, fs > 100000.0 ? 15 : (fs > 50000.0 ? 14 : 13), 4, 1.0, 20.0);
        maskRate = fs;
    }
    int got;
    while ((got = maskRing.pop (scratch.data(), (int) scratch.size())) > 0)
    {
        maskAnalyzer.push (scratch.data(), got);
        worked = true;
    }
    const double now = juce::Time::getMillisecondCounterHiRes() * 1.0e-3;
    if (worked && now - lastMaskPublish >= 0.25)
    {
        lastMaskPublish = now;
        std::array<float, MaskingRegistry::kBands> db {};
        for (int k = 0; k < MaskingRegistry::kBands; ++k)
            db[(std::size_t) k] = (float) maskAnalyzer.bandDb (MaskingRegistry::bandHz (k), 1.0 / 6.0);
        MaskingRegistry::instance().publish (maskingId, db);
    }
    return false; // never keeps the thread awake by itself
}

//==================================================================================================
bool ZygoteEqProcessor::serviceDesigns()
{
    std::lock_guard<std::mutex> lock (serviceMutex);
    auto p = heardParameters();
    if (levelMatched.load())
    {
        p.gainComp = dsp::GainCompMode::Program;
        p.gainCompLoudness = true;
    }
    bool worked = eq.serviceLinearPhase (groupParameters (p, 0));
    for (size_t g = 1; g < groups.size() && g - 1 < groupEq.size(); ++g)
        worked = groupEq[g - 1]->serviceLinearPhase (groupParameters (p, (int) g)) || worked;
    return worked;
}

dsp::EqParameters ZygoteEqProcessor::groupParameters (const dsp::EqParameters& p, int group) const noexcept
{
    // A lone channel of a multichannel bus belongs to the mid signal only (dsp::loneChannelParameters).
    if (groups.size() > 1 && group >= 0 && group < (int) groups.size() && groups[(size_t) group].count == 1)
        return dsp::loneChannelParameters (p);
    return p;
}

std::vector<ZygoteEqProcessor::ChannelGroup> ZygoteEqProcessor::channelGroupsFor (const juce::AudioChannelSet& set)
{
    using T = juce::AudioChannelSet::ChannelType;
    const int n = juce::jlimit (0, (int) kMaxBusChannels, set.size());
    std::vector<ChannelGroup> out;
    if (n <= 2)
    {
        out.push_back ({ juce::jmax (1, n), { 0, n > 1 ? 1 : 0 } });
        return out;
    }
    static const std::pair<T, T> pairs[] = {
        { T::left, T::right },                         { T::leftSurround, T::rightSurround },
        { T::leftSurroundSide, T::rightSurroundSide }, { T::leftSurroundRear, T::rightSurroundRear },
        { T::wideLeft, T::wideRight },                 { T::leftCentre, T::rightCentre },
        { T::topFrontLeft, T::topFrontRight },         { T::topSideLeft, T::topSideRight },
        { T::topRearLeft, T::topRearRight },           { T::bottomFrontLeft, T::bottomFrontRight },
        { T::bottomSideLeft, T::bottomSideRight },     { T::bottomRearLeft, T::bottomRearRight },
        { T::proximityLeft, T::proximityRight },
    };
    std::array<bool, kMaxBusChannels> used {};
    for (const auto& [a, b] : pairs)
    {
        const int ia = set.getChannelIndexForType (a), ib = set.getChannelIndexForType (b);
        if (ia >= 0 && ib >= 0 && ia < n && ib < n && ! used[(size_t) ia] && ! used[(size_t) ib])
        {
            out.push_back ({ 2, { ia, ib } });
            used[(size_t) ia] = used[(size_t) ib] = true;
        }
    }
    for (int c = 0; c < n; ++c)
        if (! used[(size_t) c])
            out.push_back ({ 1, { c, c } });
    return out;
}

double ZygoteEqProcessor::loudnessWeightFor (juce::AudioChannelSet::ChannelType type) noexcept
{
    using T = juce::AudioChannelSet::ChannelType;
    switch (type)
    {
        case T::LFE:
        case T::LFE2:
            return 0.0;
        case T::leftSurround:
        case T::rightSurround:
        case T::leftSurroundSide:
        case T::rightSurroundSide:
        case T::wideLeft:
        case T::wideRight:
            return 1.41; // BS.1770-4: elevation under 30 degrees, azimuth 60 to 120 degrees
        default:
            return 1.0;
    }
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
    // Match EQ captures.
    for (auto* ring : { &matchRefRing, &matchSrcRing })
        while ((got = ring->pop (scratch.data(), (int) scratch.size())) > 0)
        {
            std::lock_guard<std::mutex> lock (matchMutex);
            (ring == &matchRefRing ? matchRef : matchSrc).push (scratch.data(), got);
            worked = true;
        }
    return worked;
}

int ZygoteEqProcessor::serviceIdleMilliseconds() const noexcept
{
    // Linear-phase designs are possible only with linear phase selected, analysis only when switched on;
    // otherwise the thread wakes 20 times a second instead of 250.
    const bool possible = dsp::isFirPhase (reader.read().phase) || resonanceOn.load() || problemsOn.load() || captureRef.load()
                          || captureSrc.load();
    return possible ? 10 : 50;
}

void ZygoteEqProcessor::runServiceOnce()
{
    std::vector<float> scratch (8192);
    serviceDesigns();
    serviceAnalysis (scratch);
    advice.drain();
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

//==================================================================================================
void ZygoteEqProcessor::setMatchCapture (bool reference, bool referenceFromSidechain, bool source) noexcept
{
    captureRefSidechain.store (referenceFromSidechain);
    captureRef.store (reference);
    captureSrc.store (source);
}

void ZygoteEqProcessor::clearMatch (bool reference, bool source)
{
    std::lock_guard<std::mutex> lock (matchMutex);
    if (reference)
    {
        matchRef.reset();
        matchRefName.clear();
    }
    if (source)
        matchSrc.reset();
}

bool ZygoteEqProcessor::loadMatchReference (const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (matchLoader != nullptr && matchLoader->isThreadRunning())
        return false;
    if (! file.existsAsFile())
        return false;
    matchLoader = std::make_unique<MatchLoader> (*this, file);
    matchProgress.store (0.0f);
    matchLoader->startThread (juce::Thread::Priority::normal);
    return true;
}

ZygoteEqProcessor::MatchSpectra ZygoteEqProcessor::getMatchSpectra()
{
    std::lock_guard<std::mutex> lock (matchMutex);
    MatchSpectra m;
    m.reference = matchRef.powers();
    m.source = matchSrc.powers();
    m.referenceSeconds = matchRef.seconds();
    m.sourceSeconds = matchSrc.seconds();
    m.referenceName = matchRefName;
    return m;
}

dsp::SpectrumMatcher::Settings ZygoteEqProcessor::getMatchSettings()
{
    std::lock_guard<std::mutex> lock (matchMutex);
    return matchSettings;
}

void ZygoteEqProcessor::setMatchSettings (const dsp::SpectrumMatcher::Settings& s)
{
    std::lock_guard<std::mutex> lock (matchMutex);
    matchSettings = s;
}

dsp::CurveFit ZygoteEqProcessor::fitMatch (const dsp::SpectrumMatcher::Settings& s, int maxBands)
{
    const auto m = getMatchSpectra();
    if (! (m.referenceSeconds > 0.0) || ! (m.sourceSeconds > 0.0) || maxBands <= 0)
        return {};
    const auto curve = dsp::SpectrumMatcher::matchCurve (m.reference, m.source, s);
    std::vector<double> hz, db, weight;
    for (double f = 20.0; f <= 20000.0; f *= std::exp2 (1.0 / 20.0))
    {
        hz.push_back (f);
        db.push_back (dsp::SpectrumMatcher::curveAt (curve, f));
        weight.push_back (1.0);
    }
    dsp::CurveFitSettings fit;
    fit.maxBands = juce::jmin (maxBands, dsp::kNumBands - model.numUsed());
    fit.toleranceDb = 0.3;
    fit.allowCuts = false;
    fit.maxQ = 6.0;
    return dsp::fitCurve (hz, db, weight, fit);
}

int ZygoteEqProcessor::applyMatch (const dsp::SpectrumMatcher::Settings& s, int maxBands)
{
    JUCE_ASSERT_MESSAGE_THREAD
    int added = 0;
    model.closeUndoStep ({});
    for (const auto& b : fitMatch (s, maxBands).bands)
        added += model.add (b) >= 0 ? 1 : 0;
    model.closeUndoStep ("Match");
    return added;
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
    if (slot == activeSlot && ! liveIsBlend.load())
        return;
    // A morph blend belongs to no slot: it is not written over the active slot.
    if (! liveIsBlend.load())
        slots[(std::size_t) activeSlot] = snapshot();
    if (slots[(std::size_t) slot].isValid())
        applySnapshot (slots[(std::size_t) slot]);
    else
        slots[(std::size_t) slot] = snapshot(); // an empty slot starts as a copy of the current curve
    activeSlot = slot;
    liveIsBlend.store (false);
}

void ZygoteEqProcessor::copySlot (int from, int to)
{
    from = juce::jlimit (0, kNumSlots - 1, from);
    to = juce::jlimit (0, kNumSlots - 1, to);
    if (from == to)
        return;
    if ((from == activeSlot && ! liveIsBlend.load()) || ! slots[(std::size_t) from].isValid())
        slots[(std::size_t) from] = snapshot();
    slots[(std::size_t) to] = slots[(std::size_t) from].createCopy();
    if (to == activeSlot)
        applySnapshot (slots[(std::size_t) to]);
}

void ZygoteEqProcessor::storeToSlot (int slot)
{
    slot = juce::jlimit (0, kNumSlots - 1, slot);
    slots[(std::size_t) slot] = snapshot();
    if (liveIsBlend.load())
    {
        activeSlot = slot; // the stored blend is now that slot's curve
        liveIsBlend.store (false);
    }
}

void ZygoteEqProcessor::beginMorph()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (morphing)
        return;
    if (! liveIsBlend.load())
        slots[(std::size_t) activeSlot] = snapshot(); // keep the edits of the active slot
    for (auto& s : slots)
        if (! s.isValid())
            s = slots[(std::size_t) activeSlot].createCopy();
    undoManager.beginNewTransaction ("Morph A/B/C");
    morphing = true;
    morphPosition = (double) activeSlot;
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! params::isGlobalParameter (r->getParameterID()))
                r->beginChangeGesture();
}

void ZygoteEqProcessor::morphTo (double position)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! morphing)
        beginMorph();
    morphPosition = juce::jlimit (0.0, (double) (kNumSlots - 1), position);
    const int i = juce::jmin (kNumSlots - 2, (int) std::floor (morphPosition));
    const double u = morphPosition - i;
    const auto& a = slots[(std::size_t) i];
    const auto& b = slots[(std::size_t) i + 1];
    suppressBlendTracking.store (true);
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const juce::Identifier pid (r->getParameterID());
            if (params::isGlobalParameter (r->getParameterID()) || ! a.hasProperty (pid) || ! b.hasProperty (pid))
                continue;
            const float va = (float) (double) a.getProperty (pid), vb = (float) (double) b.getProperty (pid);
            // Continuous parameters move linearly in their normalised range (dB for gains, log for
            // frequency and Q); choices and switches change at the midpoint.
            const float v = r->isDiscrete() || r->isBoolean() ? (u < 0.5 ? va : vb) : va + (float) u * (vb - va);
            if (r->getValue() != v)
                r->setValueNotifyingHost (v);
        }
    suppressBlendTracking.store (false);
    liveIsBlend.store (true);
}

void ZygoteEqProcessor::endMorph()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! morphing)
        return;
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! params::isGlobalParameter (r->getParameterID()))
                r->endChangeGesture();
    morphing = false;
    const double nearest = std::round (morphPosition);
    if (std::abs (morphPosition - nearest) < 1.0e-3)
    {
        activeSlot = (int) nearest; // landed on a slot: the live curve is that slot
        liveIsBlend.store (false);
    }
}

void ZygoteEqProcessor::parameterChanged (const juce::String& parameterId, float)
{
    // Any change that is not the morph itself (an edit, automation, a preset) makes the live curve
    // the active slot's curve again.
    if (! suppressBlendTracking.load())
        liveIsBlend.store (false);

    // Undo history: the transaction is named after the first parameter it changed (edits on the message
    // thread only; host automation is not undoable).
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        auto* p = state.getParameter (parameterId);
        const juce::String name = p != nullptr ? p->getName (64) : parameterId;
        const auto current = undoManager.getCurrentTransactionName();
        if (current.isEmpty())
            undoManager.setCurrentTransactionName (name);
        else if (current != name && ! current.endsWith (" and more"))
            undoManager.setCurrentTransactionName (current + " and more");
    }
}

//==================================================================================================
presets::PresetManager& ZygoteEqProcessor::getPresetManager()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (presetManager == nullptr)
        presetManager = std::make_unique<presets::PresetManager> (state, model);
    return *presetManager;
}

void ZygoteEqProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    tree.setProperty ("stateVersion", params::kStateVersion, nullptr);
    juce::ValueTree abc ("ABC");
    abc.setProperty ("active", activeSlot, nullptr);
    abc.setProperty ("levelMatch", levelMatched.load(), nullptr);
    abc.setProperty ("blend", liveIsBlend.load(), nullptr);
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto slot = (s == activeSlot && ! liveIsBlend.load()) ? snapshot() : slots[(std::size_t) s];
        if (slot.isValid())
        {
            auto copy = slot.createCopy();
            copy.setProperty ("index", s, nullptr);
            abc.appendChild (copy, nullptr);
        }
    }
    tree.appendChild (abc, nullptr);
    {
        // Match EQ spectra (1/24-octave band powers), so a session keeps its reference.
        const auto m = getMatchSpectra();
        juce::ValueTree match ("MATCH");
        auto encode = [] (const dsp::SpectrumMatcher::Spectrum& s) {
            juce::MemoryBlock block;
            for (double v : s)
            {
                const float f = (float) v;
                block.append (&f, sizeof (f));
            }
            return block.toBase64Encoding();
        };
        match.setProperty ("refSeconds", m.referenceSeconds, nullptr);
        match.setProperty ("srcSeconds", m.sourceSeconds, nullptr);
        match.setProperty ("refName", m.referenceName, nullptr);
        const auto ms = getMatchSettings();
        match.setProperty ("amount", ms.amount, nullptr);
        match.setProperty ("smoothing", ms.smoothingOctaves, nullptr);
        match.setProperty ("range", ms.rangeDb, nullptr);
        match.setProperty ("low", ms.lowHz, nullptr);
        match.setProperty ("high", ms.highHz, nullptr);
        if (m.referenceSeconds > 0.0)
            match.setProperty ("ref", encode (m.reference), nullptr);
        if (m.sourceSeconds > 0.0)
            match.setProperty ("src", encode (m.source), nullptr);
        tree.appendChild (match, nullptr);
    }
    {
        // MIDI learn: controller -> parameter, by parameter ID.
        juce::ValueTree midiTree ("MIDI");
        for (int k = 0; k < kMidiKeys; ++k)
        {
            const int mapped = midiMap[(std::size_t) k].load();
            if (mapped > 0 && mapped - 1 < getParameters().size())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (getParameters()[mapped - 1]))
                {
                    juce::ValueTree m ("map");
                    m.setProperty ("id", r->getParameterID(), nullptr);
                    m.setProperty ("channel", k / 128 + 1, nullptr);
                    m.setProperty ("cc", k % 128, nullptr);
                    midiTree.appendChild (m, nullptr);
                }
        }
        tree.appendChild (midiTree, nullptr);
    }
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
    auto match = tree.getChildWithName ("MATCH");
    if (match.isValid())
        tree.removeChild (match, nullptr);
    if (version < 6)
    {
        importLegacyState (tree, abc);
        return;
    }
    if (version < 7)
        keepDynamicsOf070 (tree, abc);
    auto midiTree = tree.getChildWithName ("MIDI");
    if (midiTree.isValid())
        tree.removeChild (midiTree, nullptr);
    for (auto& m : midiMap)
        m.store (0);
    for (const auto& m : midiTree)
    {
        const int index = parameterIndex (m.getProperty ("id").toString());
        const int key = ((int) m.getProperty ("channel", 1) - 1) * 128 + (int) m.getProperty ("cc", 0);
        if (index >= 0 && key >= 0 && key < kMidiKeys)
            midiMap[(std::size_t) key].store (index + 1);
    }
    // A damaged or hostile file: a value that is not a finite number takes the parameter's default, every
    // other value is held inside its range, before anything reads them (valid files are unchanged).
    for (auto child : tree)
        if (child.hasProperty ("id") && child.hasProperty ("value"))
            if (auto* param = state.getParameter (child.getProperty ("id").toString()))
            {
                const auto range = param->getNormalisableRange();
                const double value = (double) child.getProperty ("value");
                if (! std::isfinite (value))
                    child.setProperty ("value", (double) range.convertFrom0to1 (param->getDefaultValue()), nullptr);
                else if (value < range.start || value > range.end)
                    child.setProperty ("value", juce::jlimit ((double) range.start, (double) range.end, value), nullptr);
            }
    suppressBlendTracking.store (true);
    const auto saved = tree.createCopy(); // replaceState() writes the re-normalised values back into it
    state.replaceState (tree);
    // Exact values: restoring through the normalised value of a parameter with a skewed range (frequency,
    // Q, times) can move it by one ulp, and a reloaded session would render differently in the last bits.
    // The raw values the DSP reads are set exactly to the saved ones (before the migrations below).
    for (const auto& child : saved)
        if (child.hasProperty ("id") && child.hasProperty ("value"))
        {
            const auto id = child.getProperty ("id").toString();
            auto* raw = state.getRawParameterValue (id);
            auto* param = state.getParameter (id);
            const double value = (double) child.getProperty ("value");
            if (raw != nullptr && param != nullptr && std::isfinite (value)) // a damaged file never reaches the DSP
            {
                const auto range = param->getNormalisableRange();
                raw->store ((float) juce::jlimit ((double) range.start, (double) range.end, value));
            }
        }

    suppressBlendTracking.store (false);

    for (auto& s : slots)
        s = {};
    activeSlot = 0;
    levelMatched.store (false);
    liveIsBlend.store (false);
    if (abc.isValid())
    {
        activeSlot = juce::jlimit (0, kNumSlots - 1, (int) abc.getProperty ("active", 0));
        levelMatched.store ((bool) abc.getProperty ("levelMatch", false));
        liveIsBlend.store ((bool) abc.getProperty ("blend", false));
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
    {
        std::lock_guard<std::mutex> lock (matchMutex);
        matchRef.reset();
        matchSrc.reset();
        matchRefName.clear();
        if (match.isValid())
        {
            auto decode = [] (const juce::var& v, dsp::SpectrumMatcher::Spectrum& out) {
                juce::MemoryBlock block;
                if (! block.fromBase64Encoding (v.toString()) || block.getSize() != sizeof (float) * out.size())
                    return false;
                const auto* f = static_cast<const float*> (block.getData());
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = std::isfinite (f[i]) ? std::max (0.0, (double) f[i]) : 0.0;
                return true;
            };
            dsp::SpectrumMatcher::Spectrum s {};
            const double refSeconds = match.getProperty ("refSeconds", 0.0), srcSeconds = match.getProperty ("srcSeconds", 0.0);
            if (refSeconds > 0.0 && decode (match.getProperty ("ref"), s))
                matchRef.setPowers (s, refSeconds);
            if (srcSeconds > 0.0 && decode (match.getProperty ("src"), s))
                matchSrc.setPowers (s, srcSeconds);
            matchRefName = match.getProperty ("refName", juce::String()).toString();
            dsp::SpectrumMatcher::Settings ms;
            ms.amount = juce::jlimit (0.0, 1.0, (double) match.getProperty ("amount", ms.amount));
            ms.smoothingOctaves = juce::jlimit (1.0 / 24.0, 3.0, (double) match.getProperty ("smoothing", ms.smoothingOctaves));
            ms.rangeDb = juce::jlimit (1.0, 24.0, (double) match.getProperty ("range", ms.rangeDb));
            ms.lowHz = juce::jlimit (16.0, 1000.0, (double) match.getProperty ("low", ms.lowHz));
            ms.highHz = juce::jlimit (1000.0, 22000.0, (double) match.getProperty ("high", ms.highHz));
            matchSettings = ms;
        }
    }
    setLatencySamples (latencyForCurrentParameters());
}

void ZygoteEqProcessor::keepDynamicsOf070 (juce::ValueTree& tree, juce::ValueTree& abc) const
{
    using params::Field;
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        auto old = [b] (const std::function<bool (Field, double&)>& read) {
            dsp::BandSettings s;
            for (int f = 0; f < params::kNumFields070; ++f)
                if (double v = 0.0; read (static_cast<Field> (f), v) && std::isfinite (v))
                    params::setFieldValue (s, static_cast<Field> (f), v);
            return params::usesDynamicsOf070 (s);
        };
        // The live setting: natural values, one child per parameter.
        const auto classic = params::bandId (b, Field::Classic);
        if (old ([&] (Field f, double& v) {
                const auto child = tree.getChildWithProperty ("id", params::bandId (b, f));
                v = (double) child.getProperty ("value");
                return child.isValid();
            })
            && ! tree.getChildWithProperty ("id", classic).isValid())
        {
            juce::ValueTree child ("PARAM");
            child.setProperty ("id", classic, nullptr);
            child.setProperty ("value", 1.0, nullptr);
            tree.appendChild (child, nullptr);
        }
        // The A/B/C slots: normalised values, one property per parameter. The fields that did not exist take their usual values.
        for (auto slot : abc)
        {
            const bool keeps = old ([&] (Field f, double& v) {
                const juce::Identifier pid (params::bandId (b, f));
                if (! slot.hasProperty (pid))
                    return false;
                v = model.parameter (b, f)->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, (float) (double) slot.getProperty (pid)));
                return true;
            });
            for (int f = params::kNumFields070; f < params::kNumFields; ++f)
                slot.setProperty (juce::Identifier (params::bandId (b, static_cast<Field> (f))), model.parameter (b, static_cast<Field> (f))->getDefaultValue(), nullptr);
            if (keeps)
                slot.setProperty (juce::Identifier (classic), 1.0, nullptr);
        }
    }
}

void ZygoteEqProcessor::importLegacyState (const juce::ValueTree& tree, const juce::ValueTree& abc)
{
    // A session of the graphic equalizer (0.1.0 to 0.6.0): the same curve as free bands, for the live setting and
    // for each of the A/B/C slots. The controller map pointed at faders that no longer exist: it starts empty.
    auto apply = [this] (const std::function<juce::var (const juce::String&)>& read) {
        const auto g = params::readLegacyGlobals (read);
        model.changeGlobal (params::id::inputGain, g.inputGainDb);
        model.changeGlobal (params::id::outputGain, g.outputGainDb);
        model.changeGlobal (params::id::character, g.character);
        model.changeGlobal (params::id::drive, g.driveDb);
        model.changeGlobal (params::id::scale, 1.0);
        model.changeGlobal (params::id::model, 0.0);
        model.replaceAll (dsp::legacy::importBands (params::readLegacySettings (read)));
    };
    suppressBlendTracking.store (true);
    for (auto& m : midiMap)
        m.store (0);
    for (auto& s : slots)
        s = {};
    activeSlot = abc.isValid() ? juce::jlimit (0, kNumSlots - 1, (int) abc.getProperty ("active", 0)) : 0;
    for (const auto& child : abc)
    {
        const int slot = (int) child.getProperty ("index", -1);
        if (slot < 0 || slot >= kNumSlots || slot == activeSlot)
            continue;
        apply ([&child] (const juce::String& pid) {
            const auto v = child.getProperty (juce::Identifier (pid));
            return v.isVoid() ? v : juce::var (params::legacyFromNormalised (pid, (double) v));
        });
        slots[(std::size_t) slot] = snapshot();
    }
    auto live = [&tree] (const juce::String& pid) {
        const auto child = tree.getChildWithProperty ("id", pid);
        return child.isValid() ? child.getProperty ("value") : juce::var();
    };
    apply (live);
    // The session settings kept their identifiers and choices.
    for (const char* pid : { params::id::bypass, params::id::phase, params::id::linQuality, params::id::gainComp, params::id::gainCompWeight })
    {
        const auto v = live (pid);
        auto* p = state.getParameter (pid);
        model.changeGlobal (pid, v.isVoid() || ! std::isfinite ((double) v) ? (double) p->convertFrom0to1 (p->getDefaultValue()) : (double) v);
    }
    slots[(std::size_t) activeSlot] = snapshot();
    levelMatched.store (abc.isValid() && (bool) abc.getProperty ("levelMatch", false));
    liveIsBlend.store (false);
    state.state.setProperty ("presetName", tree.getProperty ("presetName"), nullptr);
    (void) state.copyState();
    undoManager.clearUndoHistory();
    suppressBlendTracking.store (false);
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
