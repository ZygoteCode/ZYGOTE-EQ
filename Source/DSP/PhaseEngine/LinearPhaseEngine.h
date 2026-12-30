#pragma once

#include "DSP/Bands/EqDesign.h"
#include "DSP/PhaseEngine/FirDesigner.h"
#include "DSP/PhaseEngine/PartitionedConvolver.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace zygote::eq::dsp
{
/** Linear-phase realisation of the equalizer curve (docs/PHASE_BEHAVIOUR.md section 3).

    FIR: window method on the analog magnitude of the current EqDesign (every static band): zero-phase
    response from a magnitude grid 2N fine, central N samples under a Tukey window (25 % tapers), delayed
    by N/2 (FirDesigner::designLinearWindowed), corrected where the window would smooth a band away. Frequency sampling on
    an N grid was measured and rejected: narrow low bands fold back in time (errors of several dB). Convolution: uniformly partitioned, B = 256, with a direct head (the first 256 taps in the time
    domain), so the latency is exactly N/2. N per quality, Standard / High / Max / Ultra: 4096 /
    8192 / 16384 / 32768 taps at 44.1-48 kHz, scaled with the sample rate (the same time span at
    88.2-96 and 176.4-192 kHz). The FIR designers of each quality are allocated on first use by the
    service thread.

    Threads. The FIR is never designed on the audio thread in real time. The audio thread states
    what it wants (setTarget: wanted quality, plus a request counter for a fresh design); a service
    thread calls service(), which writes a new response into the convolver slot the audio thread has
    offered and publishes it; the audio thread enables that slot, waits for its first valid block and
    cross-fades to it (30 ms) from the playing slot, then offers the old one. The hand-over uses three
    atomics (offered slot, ready slot, wanted quality) with release/acquire ordering, and the slot
    being written is never computed. For offline rendering the host thread may call service() itself
    before processing, which makes renders independent of thread timing.

    A response of a different quality (or the first one) changes the latency: the engine does not
    cross-fade it but reports a pending switch, which the processor commits at the silent point of
    its own fade-out / fade-in (EqProcessor). Bands placed on the mid, side, left or right signal make the
    response a 2 x 2 system (two more convolvers), composed per frequency in kStageOrder. */
class LinearPhaseEngine
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kBlock = 256;
    static constexpr int kMaxChunk = 64;
    static constexpr double kSlotFadeSeconds = 0.030;
    /** Window method (FirDesigner::designLinearWindowed): magnitude grid 2x finer than N, Tukey
        window with cosine tapers over the outer 25 % (measured, docs/PHASE_BEHAVIOUR.md section 3.1). */
    static constexpr int kFirOversample = 2;
    static constexpr double kFirTaper = 0.25;

    [[nodiscard]] static int firLength (double fs, LinearQuality q) noexcept;
    /** The longest FIR of any quality (buffers are sized for it). */
    [[nodiscard]] static int maxFirLength (double fs) noexcept;
    /** Latency of a linear-phase FIR (N/2), or of a natural-phase one (a fixed short delay). */
    [[nodiscard]] static int latencyFor (double fs, LinearQuality q, bool natural = false) noexcept;
    /** Natural phase (0.6.0): the analog prototype's magnitude and phase, delayed by 64 samples at 44.1-48 kHz
        (the same time at higher rates): measured within 0.003 dB and 0.01 degree of the analog response on
        ordinary curves (docs/PHASE_BEHAVIOUR.md section 3). */
    [[nodiscard]] static int naturalDelay (double fs) noexcept;
    /** A design is a quality plus the natural flag: code = quality + kNaturalBit when natural. */
    static constexpr int kNaturalBit = 8;
    [[nodiscard]] static int codeOf (LinearQuality q, bool natural) noexcept { return static_cast<int> (q) + (natural ? kNaturalBit : 0); }
    [[nodiscard]] static LinearQuality qualityOf (int code) noexcept { return static_cast<LinearQuality> (code % kNaturalBit); }
    [[nodiscard]] static bool naturalOf (int code) noexcept { return code >= kNaturalBit; }

    void prepare (double sampleRate, int numChannels);
    /** Clears the signal histories (keeps the loaded responses and the slot states). */
    void reset() noexcept;

    // ---- audio thread -------------------------------------------------------------------------
    /** Desired state, called at every control tick. */
    void setTarget (bool wanted, LinearQuality q, bool natural = false) noexcept;
    /** Picks up a newly loaded response and advances the slot state machine (control tick). */
    void tick() noexcept;
    /** A response that changes the latency (or the first one) is ready to take over. */
    [[nodiscard]] bool switchPending() const noexcept { return pendingSwitch; }
    /** Makes the pending response the playing one; call at a silent point. */
    void commitSwitch() noexcept;
    /** Stops playing (linear phase deselected); call at a silent point. */
    void stopPlaying() noexcept;
    [[nodiscard]] bool isPlaying() const noexcept { return playing; }
    /** The playing response is a 2 x 2 system (bands placed on mid, side, left or right). */
    [[nodiscard]] bool playingIsMatrix() const noexcept { return playing && activeSlot >= 0 && slotMatrix[(std::size_t) activeSlot]; }
    /** Feed the two cross convolvers (left to right, right to left) while a 2 x 2 response may be needed. */
    void setCrossFeeding (bool on) noexcept;
    [[nodiscard]] LinearQuality playingQuality() const noexcept { return qualityOf (activeQuality); }
    [[nodiscard]] bool playingNatural() const noexcept { return playing && naturalOf (activeQuality); }
    /** Latency of the playing response (0 when none plays). */
    [[nodiscard]] int latencySamples() const noexcept;

    /** Feeds the input (while linear phase is wanted or playing) and writes per channel the FIR output of
        the playing response (with slot cross-fades) into wet, and the input delayed by the playing
        latency into dry. n <= kMaxChunk. */
    void process (const double* const* in, double* const* wet, double* const* dry, int numChannels, int n) noexcept;

    // ---- service thread (or the host thread when rendering offline) ---------------------------
    /** Designs and loads a response when one is wanted, a slot is offered and the curve, the quality
        or the request changed. p must be sanitised as by EqProcessor. Returns true if it loaded. */
    bool service (const EqParameters& p) noexcept;
    /** What the last designed response really does, for the display (the graph draws this, not the design it came
        from): the response on a fine log grid and exactly at every band, measured on the taps that play, for the
        whole signal and for each placement (what the placement hears: the Stereo bands and its own). */
    struct Realised
    {
        static constexpr int kPoints = 1024;
        std::array<float, kPoints> hz {};
        std::array<std::array<float, kPoints>, kNumStereoModes> db {}; // by placement; Stereo when no band is placed
        std::array<std::array<float, kNumBands>, kNumStereoModes> bandDb {};
        std::array<bool, kNumStereoModes> has {};
        EqParameters curve; // the setting it was designed for
        float worstPointDb = 0.0f;
        int quality = -1;
        std::uint32_t version = 0;
        bool valid = false;
    };
    /** Any thread but the audio thread. */
    void getRealised (Realised& out) const;
    [[nodiscard]] std::uint32_t realisedVersion() const noexcept { return realisedCounter.load (std::memory_order_acquire); }

    /** Synchronous design into slot 0 and immediate playback (prepare time: no audio, no service). */
    void designNow (const EqParameters& p, LinearQuality q, bool natural = false) noexcept;

private:
    void load (int slot, const EqParameters& p, int code) noexcept;
    void finishFade() noexcept;
    void loadMatrix (int slot, const EqDesign& design, FirDesigner& designer, int code) noexcept;
    [[nodiscard]] int checkPoints (const EqDesign& design, int n, std::array<FirDesigner::CheckPoint, FirDesigner::kMaxCheckPoints>& out) const noexcept;
    [[nodiscard]] static int latencyOfCode (double fs, int code) noexcept;
    void offer (int slot) noexcept;
    void discardIncoming() noexcept;

    double fs = 48000.0;
    int channels = 2;
    std::array<PartitionedConvolver, kMaxChannels> conv;
    // Placed bands: cross[0] filters the right input into the left output (H_LR), cross[1] the
    // left input into the right output (H_RL); conv[] then hold H_LL and H_RR.
    std::array<PartitionedConvolver, kMaxChannels> cross;
    std::array<std::array<double, kMaxChunk>, kMaxChannels> cross0 {}, cross1 {};
    std::array<bool, 2> slotMatrix { false, false };
    bool crossFeeding = false;
    int crossFed = 0;
    std::vector<double> magnitudeGrid;                                       // service thread scratch
    std::vector<std::complex<double>> gridLL, gridLR, gridRL, gridRR;        // allocated on first use
    float lastWorstPointDb = 0.0f;
    void publishRealised (const EqParameters& p, int n, int code) noexcept;
    std::vector<double> realisedIr;             // the four elements of the last design, one after the other
    std::vector<std::complex<double>> realisedBins;
    std::unique_ptr<RealFft> realisedFft;
    std::unique_ptr<Realised> realisedNext;
    mutable std::mutex realisedLock;
    Realised realised;
    std::atomic<std::uint32_t> realisedCounter { 0 };
    std::array<FirDesigner, kNumLinearQualities> designers;
    std::vector<double> ir;
    std::array<std::array<double, kMaxChunk>, kMaxChannels> out0 {}, out1 {};
    std::array<std::vector<double>, kMaxChannels> delay;
    int delayMask = 0, delayWrite = 0;

    // Audio-thread state. The histories are fed only while linear phase is wanted or playing; a
    // response may take over once they hold a full FIR length (fed >= N + B).
    bool playing = false, pendingSwitch = false, fading = false, feeding = false;
    int fed = 0;
    int activeQuality = 1, incomingQuality = 1; // design codes (quality, + kNaturalBit when natural)
    int activeSlot = -1, incomingSlot = -1, offeredSlot = -1, requestedQuality = -1;
    double fade = 0.0, fadeStep = 0.0;

    // Hand-over.
    std::atomic<int> freeSlot { -1 }, readySlot { -1 }, wantedQuality { -1 }, readyQuality { 0 };
    std::atomic<std::uint32_t> requestCounter { 0 };

    // Service-thread state.
    EqParameters lastDesigned;
    int lastDesignedQuality = -1;
    std::uint32_t lastRequestServed = 0;
    bool haveDesigned = false;
};

} // namespace zygote::eq::dsp
