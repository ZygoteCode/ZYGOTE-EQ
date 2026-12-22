#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Analysis/ProblemFinder.h"
#include "DSP/Analysis/SpectrumAnalyzer.h"
#include "DSP/Analysis/SpectrumMatcher.h"
#include "DSP/Analysis/ResonanceDetector.h"
#include "DSP/EqProcessor.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "DSP/Metering/TruePeakMeter.h"
#include "Parameters/ParameterLayout.h"
#include "PluginProcessor/MaskingRegistry.h"
#include "Presets/PresetManager.h"
#include "Utilities/SpscRing.h"

#include <array>
#include <cstdint>
#include <limits>
#include <mutex>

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

    // BS.1770 loudness of the input and of the output (LUFS).
    std::atomic<float> inMomentary { -120.0f }, inShortTerm { -120.0f }, inIntegrated { -120.0f };
    std::atomic<float> outMomentary { -120.0f }, outShortTerm { -120.0f }, outIntegrated { -120.0f };

    // Processor state for the display.
    std::array<std::atomic<float>, dsp::kNumAdaptiveBands> adaptiveGainDb {}, adaptiveLevelDb {};
    std::atomic<float> gainCompDb { 0.0f };
    std::atomic<int> playingLatency { 0 };
    std::atomic<bool> linearPlaying { false }, naturalPlaying { false }, phaseSwitching { false };
    std::atomic<float> sidechainPeak { 0.0f }; // raise / take
    std::atomic<bool> sidechainPresent { false };
    std::array<std::atomic<float>, dsp::kMaxBands> dynamicGainDb {}; // dynamic faders, active layout
    std::atomic<bool> dynamicsActive { false };
    std::atomic<float> inputTruePeak { 0.0f }, outputTruePeak { 0.0f }; // raise / take (linear, 4x oversampled)

    static void raise (std::atomic<float>& a, float v) noexcept
    {
        float current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) noexcept { return a.exchange (0.0f, std::memory_order_relaxed); }
};

/** ZYGOTE EQ audio processor (JUCE side). All signal processing lives in the JUCE-independent
    zygote_eq_dsp library; this class adapts host callbacks, parameters, state and meters, and runs
    one service thread for the work that must not happen on the audio thread: linear-phase FIR
    designs, the resonance detector and the problem finder. */
class ZygoteEqProcessor final : public juce::AudioProcessor, private juce::Timer, private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int kNumSlots = 3; // A / B / C

    ZygoteEqProcessor();
    ~ZygoteEqProcessor() override;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ZYGOTE EQ"; }
    bool acceptsMidi() const override { return true; } // MIDI learn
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
    /** Sidechain (mono) for its spectrum, fed while setSidechainSpectrum (true). */
    SpscRing& getAnalyzerSidechain() noexcept { return analyzerSc; }
    void setSidechainSpectrum (bool on) noexcept { sidechainSpectrum.store (on); }
    /** The editor is open: display-only work (analyser rings, true peaks) runs only then. */
    void setEditorOpen (bool open) noexcept { editorOpen.store (open); }
    /** This instance in the process-wide masking registry. */
    [[nodiscard]] std::uint64_t getMaskingId() const noexcept { return maskingId; }
    void updateTrackProperties (const TrackProperties& properties) override;

    // MIDI learn: a controller (CC on a channel) drives one parameter; the mappings belong to the session.
    void startMidiLearn (const juce::String& parameterId);
    void cancelMidiLearn() noexcept { midiLearnParam.store (-1); }
    [[nodiscard]] juce::String midiLearnTarget() const;
    /** Channel * 128 + CC mapped to a parameter, or -1. */
    [[nodiscard]] int midiKeyFor (const juce::String& parameterId) const;
    void forgetMidi (const juce::String& parameterId);
    /** Applies the controller moves received by the audio thread (message thread; the timer calls it). */
    void applyMidiChanges();
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }

    /** Created on first use, on the message thread (reads preset files). */
    presets::PresetManager& getPresetManager();

    /** Latency the current parameters imply (phase mode, linear quality, sample rate). */
    [[nodiscard]] int latencyForCurrentParameters() const noexcept;

    // ---- spectral audition (GUI) ------------------------------------------------------------
    void setAudition (bool on, double frequencyHz, double q) noexcept;
    [[nodiscard]] bool isAuditioning() const noexcept { return auditionOn.load(); }
    [[nodiscard]] double getAuditionFrequency() const noexcept { return auditionFreq.load(); }

    // ---- adaptive band listening (GUI) --------------------------------------------------------
    /** band -1: off; delta: what the band changes, otherwise what its detector hears. */
    void setAdaptiveListen (int band, bool delta) noexcept;
    [[nodiscard]] int getAdaptiveListenBand() const noexcept { return adaptiveListenBand.load(); }
    [[nodiscard]] bool isAdaptiveListenDelta() const noexcept { return adaptiveListenDelta.load(); }
    /** Linear phase: what the designed FIR really does (message thread). */
    void getLinearRealised (dsp::LinearPhaseEngine::Realised& out) const { eq.getLinearRealised (out); }

    // Threshold learning for one adaptive band (it must be on): its detector level is collected over a few
    // seconds of non-silent input, then the editor sets the threshold to a percentile of what it heard.
    static constexpr int kLearnBins = 720; // -120 .. +60 dB in 0.25 dB steps
    void startLearning (int band, double seconds);
    void cancelLearning() noexcept { learnBand.store (-1); }
    struct LearnStatus
    {
        int band = -1;
        float progress = 0.0f; // 0 .. 1
    };
    [[nodiscard]] LearnStatus getLearnStatus() const noexcept;
    /** Level (dB) below which `fraction` of the collected readings lie; NaN when nothing was collected. */
    [[nodiscard]] double learnedPercentileDb (double fraction) const noexcept;

    // ---- match EQ (message thread) -----------------------------------------------------------
    /** Captures: the reference from the input or the sidechain, the source (programme) from the input. */
    void setMatchCapture (bool reference, bool referenceFromSidechain, bool source) noexcept;
    [[nodiscard]] bool isCapturingReference() const noexcept { return captureRef.load(); }
    [[nodiscard]] bool isReferenceFromSidechain() const noexcept { return captureRefSidechain.load(); }
    [[nodiscard]] bool isCapturingSource() const noexcept { return captureSrc.load(); }
    void clearMatch (bool reference, bool source);
    /** Analyses an audio file as the reference on a background thread; false if a load is running. */
    bool loadMatchReference (const juce::File& file);
    /** -1 idle, 0 .. 1 loading, -2 the last file could not be read or held only silence. */
    [[nodiscard]] float getMatchLoadProgress() const noexcept { return matchProgress.load(); }
    struct MatchSpectra
    {
        dsp::SpectrumMatcher::Spectrum reference {}, source {};
        double referenceSeconds = 0.0, sourceSeconds = 0.0;
        juce::String referenceName;
    };
    [[nodiscard]] MatchSpectra getMatchSpectra();
    /** Sets the sliders of the active layout to the match curve (Precision mode unless Perceptual is
        selected) as one undoable step. False without both spectra. */
    bool applyMatch (const dsp::SpectrumMatcher::Settings& s);
    /** Match settings of the editor (kept with the session). */
    [[nodiscard]] dsp::SpectrumMatcher::Settings getMatchSettings();
    void setMatchSettings (const dsp::SpectrumMatcher::Settings& s);

    // ---- stability (message thread) ----------------------------------------------------------
    /** Long-term programme levels of the problem finder (31 third-octave bands, dB); false before
        one second has been analysed. */
    bool getProgrammeBandLevels (std::array<double, dsp::ProblemFinder::kBands>& levelsDb);

    // ---- loudness ----------------------------------------------------------------------------
    void resetIntegratedLoudness() noexcept { loudnessReset.store (true); }

    // ---- surround (0.6.0) -------------------------------------------------------------------------
    /** Up to 16 channels (9.1.6). The bus is split into channel groups: real stereo pairs (front, surround,
        side, rear, wide, height...) play as stereo equalizers, any other channel alone; every group has the
        same settings, the front pair drives the gain compensation and the displays. */
    static constexpr int kMaxBusChannels = 16;
    struct ChannelGroup
    {
        int count = 1;
        std::array<int, 2> channel { 0, 0 };
    };
    [[nodiscard]] static std::vector<ChannelGroup> channelGroupsFor (const juce::AudioChannelSet& set);
    /** BS.1770 loudness weight of a channel: 0 for LFE, 1.41 for the side surrounds (60 to 120 degrees), else 1. */
    [[nodiscard]] static double loudnessWeightFor (juce::AudioChannelSet::ChannelType type) noexcept;
    [[nodiscard]] int getNumChannelGroups() const noexcept { return numGroups.load(); }

    // ---- analysis (message thread) -------------------------------------------------------------
    void setAnalysisEnabled (bool resonances, bool problems) noexcept;
    [[nodiscard]] bool isResonanceAnalysisOn() const noexcept { return resonanceOn.load(); }
    [[nodiscard]] bool isProblemAnalysisOn() const noexcept { return problemsOn.load(); }
    void resetAnalysis() noexcept { analysisReset.store (true); }
    [[nodiscard]] std::vector<dsp::ResonanceDetector::Candidate> getResonanceCandidates (int maxCount = 8);
    [[nodiscard]] std::vector<dsp::ProblemFinder::Finding> getProblems (double& analysedSeconds);

    // ---- A / B / C (message thread) ------------------------------------------------------------
    [[nodiscard]] int getActiveSlot() const noexcept { return activeSlot; }
    void selectSlot (int slot);
    void copySlot (int from, int to);
    [[nodiscard]] bool isLevelMatched() const noexcept { return levelMatched.load(); }
    void setLevelMatched (bool on) noexcept { levelMatched.store (on); }
    /** Stores the current curve in a slot (the live state becomes that slot when it was a morph blend). */
    void storeToSlot (int slot);
    /** Morph between the stored slots: 0 = A, 1 = B, 2 = C. The slots are not changed; a position
        between slots leaves a blend that no slot holds until it is stored (or edited, which makes it
        the active slot's curve again). One undoable step per begin / end. */
    void beginMorph();
    void morphTo (double position);
    void endMorph();
    [[nodiscard]] bool isMorphing() const noexcept { return morphing; }
    [[nodiscard]] double getMorphPosition() const noexcept { return morphPosition; }
    [[nodiscard]] bool isLiveBlend() const noexcept { return liveIsBlend.load(); }

    /** Runs one pass of the service work on the calling thread (tests, offline tools). */
    void runServiceOnce();

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    class ServiceThread;
    friend class ServiceThread;
    class MatchLoader;
    friend class MatchLoader;

    juce::AudioProcessorEditor* createEditor() override;
    void timerCallback() override;
    void parameterChanged (const juce::String& parameterId, float newValue) override;
    void publish (const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output, int totalChannels, int numChannels, int numSamples,
                  const float* const* sidechain, int sidechainChannels) noexcept;
    bool serviceDesigns();
    int serviceIdleMilliseconds() const noexcept;
    bool serviceAnalysis (std::vector<float>& scratch);
    [[nodiscard]] juce::ValueTree snapshot() const;
    void applySnapshot (const juce::ValueTree& snapshot);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    dsp::EqProcessor eq;
    std::vector<ChannelGroup> groups;                         // groups[0] runs in eq (set in prepareToPlay)
    std::vector<std::unique_ptr<dsp::EqProcessor>> groupEq;   // groups[1..]
    std::atomic<int> numGroups { 1 };
    std::array<int, 2> mainChannels { 0, 1 };                 // the front pair: analyser and learning
    [[nodiscard]] dsp::EqParameters groupParameters (const dsp::EqParameters& p, int group) const noexcept;
    MeterState meters;
    SpscRing analyzerPre, analyzerPost, analysisRing, analyzerSc, maskRing;
    std::atomic<bool> editorOpen { false }, sidechainSpectrum { false };
    std::vector<float> scSpectrumMono;
    // Masking: the output spectrum, analysed on the service thread and published about 4 times a second.
    std::uint64_t maskingId = 0;
    dsp::SpectrumAnalyzer maskAnalyzer;
    double maskRate = 0.0, lastMaskPublish = 0.0;
    std::mutex maskMutex;
    bool serviceMasking (std::vector<float>& scratch);
    juce::AudioBuffer<float> inputCopy;
    std::vector<float> monoScratch;
    std::atomic<double> currentSampleRate { 48000.0 };
    juce::AudioParameterBool* bypassParameter = nullptr;
    std::unique_ptr<presets::PresetManager> presetManager;

    // Service thread state. serviceMutex: FIR designs (service thread / offline host thread /
    // prepare); analysisMutex: detector and problem finder (service thread / GUI).
    std::unique_ptr<ServiceThread> service;
    std::mutex serviceMutex, analysisMutex;
    dsp::GraphicSolver serviceSolver;
    dsp::ResonanceDetector detector;
    dsp::ProblemFinder finder;
    std::atomic<bool> resonanceOn { false }, problemsOn { false }, analysisReset { false };

    std::atomic<bool> auditionOn { false };
    std::atomic<double> auditionFreq { 1000.0 }, auditionQ { 4.0 };

    dsp::LoudnessMeter loudnessIn, loudnessOut;
    dsp::TruePeakMeter truePeakIn, truePeakOut;
    std::atomic<bool> loudnessReset { false };

    std::array<juce::ValueTree, kNumSlots> slots;
    int activeSlot = 0;
    std::atomic<bool> levelMatched { false };
    bool morphing = false;
    double morphPosition = 0.0;
    std::atomic<bool> liveIsBlend { false }, suppressBlendTracking { false };

    std::atomic<int> adaptiveListenBand { -1 };
    static constexpr int kMidiKeys = 16 * 128;
    std::array<std::atomic<int>, kMidiKeys> midiMap {}; // parameter index + 1 (0: none)
    std::atomic<int> midiLearnParam { -1 };
    juce::AbstractFifo midiFifo { 512 };
    std::array<std::pair<int, float>, 512> midiFifoData {};
    void handleMidi (const juce::MidiBuffer& midi) noexcept;
    int parameterIndex (const juce::String& parameterId) const;
    std::array<std::atomic<std::uint32_t>, kLearnBins> learnHistogram {};
    std::atomic<int> learnBand { -1 }, learnCollected { 0 }, learnNeeded { 1 };
    std::array<std::atomic<float>*, dsp::kNumAdaptiveBands> adaptiveOnRaw {};
    void collectLearning (int numSamples) noexcept;
    std::atomic<bool> adaptiveListenDelta { false };

    // Match EQ: captures arrive through two rings (audio thread -> service thread).
    SpscRing matchRefRing, matchSrcRing;
    std::vector<float> scMono;
    std::atomic<bool> captureRef { false }, captureRefSidechain { false }, captureSrc { false };
    std::mutex matchMutex;
    dsp::SpectrumMatcher::Accumulator matchRef, matchSrc;
    juce::String matchRefName;
    dsp::SpectrumMatcher::Settings matchSettings;
    std::unique_ptr<MatchLoader> matchLoader;
    std::atomic<float> matchProgress { -1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteEqProcessor)
};

} // namespace zygote::eq
