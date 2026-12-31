#pragma once

#include "DSP/Advice/Advisor.h"
#include "DSP/Advice/Duel.h"
#include "DSP/Advice/Signature.h"
#include "Utilities/SpscRing.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace zygote::eq
{
class ZygoteEqProcessor;

/** The plug-in side of the advice (docs/ADVICE.md): remembers the last twenty seconds of sound while the editor is open,
    runs the adviser and reads finished tracks on threads of their own, and keeps signatures and the taste of the duels in
    the user's folder. Nothing runs and nothing is stored in memory before the editor opens for the first time. */
class AdviceService
{
public:
    explicit AdviceService (ZygoteEqProcessor& owner);
    ~AdviceService();

    // ---- the last seconds ---------------------------------------------------------------------
    /** Message thread: the editor opened or closed. */
    void setOpen (bool open);
    /** From prepareToPlay, while no audio runs. */
    void prepare (double sampleRate);
    /** Audio thread: the input as it comes, right may be null. */
    void push (const float* left, const float* right, int samples) noexcept;
    /** Service thread. */
    void drain();
    /** Seconds of sound remembered (pauses longer than half a second are left out), at most twenty. */
    [[nodiscard]] double secondsHeard() const;
    void forgetHeard();
    /** Grows with every piece of sound that is remembered. */
    [[nodiscard]] std::uint64_t piecesHeard() const noexcept { return pieces.load(); }

    // ---- jobs, one at a time (message thread) --------------------------------------------------
    enum class Job : int
    {
        None = 0,
        Advise, // what does it need?
        Match,  // closer to a signature
        Listen, // the average levels of what plays, for a duel
        Learn,  // finished tracks into a signature
        Look    // what stands in the way, without trying remedies: the marks of Assist; gives way to every other job
    };
    struct Result
    {
        Job job = Job::None;
        dsp::Advice advice;    // Advise, Match, Listen
        juce::String name;     // Match, Learn: the signature
        int tracks = 0;        // Learn: how many were read
        int failed = 0;        // and how many could not be
        bool unreadable = false; // Learn: what it knew cannot be read, so nothing was changed
    };
    [[nodiscard]] Job running() const noexcept { return static_cast<Job> (current.load()); }
    [[nodiscard]] float progress() const noexcept { return done.load(); }
    bool advise();
    bool match (const juce::String& signature);
    bool listen();
    bool look();
    bool learn (const juce::String& signature, const juce::StringArray& files);
    /** Stops the running job; its result is thrown away. */
    void cancel();
    /** The result of a finished job, once. */
    [[nodiscard]] std::optional<Result> take();
    /** Tests: waits for the running job. */
    void wait();

    // ---- what is kept in the user's folder ------------------------------------------------------
    [[nodiscard]] static juce::File folder();
    [[nodiscard]] static juce::StringArray signatures();
    [[nodiscard]] static dsp::Signature load (const juce::String& name);
    /** There is a file for this name (one that cannot be read now, perhaps). */
    [[nodiscard]] static bool exists (const juce::String& name);
    static bool save (const juce::String& name, const dsp::Signature& signature);
    /** Into the recycle bin, or for good. */
    static bool remove (const juce::String& name, bool forGood = false);
    [[nodiscard]] static std::optional<dsp::Duel::Taste> loadTaste();
    static void saveTaste (const dsp::Duel::Taste& taste);
    static void forgetTaste();

private:
    class Worker;
    void allocate();
    [[nodiscard]] bool start (Job job, std::function<Result()> work);
    [[nodiscard]] Result ask (Job job, const dsp::Signature* signature);
    /** Average levels of an audio file: nine pieces of ten seconds spread over it. */
    [[nodiscard]] bool readTrack (const juce::File& file, dsp::Signature::Track& track);
    void each (int count, const std::function<void (int)>& job);

    ZygoteEqProcessor& owner;
    double fs = 48000.0; // of what is remembered: heardLock
    double closedAt = 0.0;
    std::atomic<bool> open { false }, ready { false };
    SpscRing ringLeft, ringRight;
    mutable std::mutex heardLock;
    std::vector<float> left, right, scratchLeft, scratchRight; // twenty seconds, circular; pieces on their way
    std::size_t writeAt = 0, stored = 0;
    int quiet = 0;
    std::atomic<std::uint64_t> pieces { 0 };

    std::unique_ptr<Worker> worker;
    std::unique_ptr<juce::ThreadPool> pool;
    std::atomic<int> current { 0 };
    std::atomic<float> done { 0.0f };
    std::atomic<bool> stop { false };
    std::mutex resultLock;
    std::optional<Result> result;
};

} // namespace zygote::eq
