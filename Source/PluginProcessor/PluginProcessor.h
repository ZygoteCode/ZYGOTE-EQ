#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/Analysis/ProblemFinder.h"
#include "DSP/Analysis/ResonanceDetector.h"
#include "DSP/EqProcessor.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "Parameters/ParameterLayout.h"
#include "Presets/PresetManager.h"
#include "Utilities/SpscRing.h"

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
    std::atomic<bool> linearPlaying { false }, phaseSwitching { false };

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
class ZygoteEqProcessor final : public juce::AudioProcessor, private juce::Timer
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

    /** Latency the current parameters imply (phase mode, linear quality, sample rate). */
    [[nodiscard]] int latencyForCurrentParameters() const noexcept;

    // ---- spectral audition (GUI) ------------------------------------------------------------
    void setAudition (bool on, double frequencyHz, double q) noexcept;
    [[nodiscard]] bool isAuditioning() const noexcept { return auditionOn.load(); }
    [[nodiscard]] double getAuditionFrequency() const noexcept { return auditionFreq.load(); }

    // ---- loudness ----------------------------------------------------------------------------
    void resetIntegratedLoudness() noexcept { loudnessReset.store (true); }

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

    /** Runs one pass of the service work on the calling thread (tests, offline tools). */
    void runServiceOnce();

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    class ServiceThread;
    friend class ServiceThread;

    juce::AudioProcessorEditor* createEditor() override;
    void timerCallback() override;
    void publish (const juce::AudioBuffer<float>& input, const juce::AudioBuffer<float>& output, int numChannels, int numSamples) noexcept;
    bool serviceDesigns();
    int serviceIdleMilliseconds() const noexcept;
    bool serviceAnalysis (std::vector<float>& scratch);
    [[nodiscard]] juce::ValueTree snapshot() const;
    void applySnapshot (const juce::ValueTree& snapshot);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    dsp::EqProcessor eq;
    MeterState meters;
    SpscRing analyzerPre, analyzerPost, analysisRing;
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
    std::atomic<bool> loudnessReset { false };

    std::array<juce::ValueTree, kNumSlots> slots;
    int activeSlot = 0;
    std::atomic<bool> levelMatched { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteEqProcessor)
};

} // namespace zygote::eq
