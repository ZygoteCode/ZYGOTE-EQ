#pragma once

#include "DSP/Core/Fft.h"

#include <array>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Deterministic resonance detector (docs/MATHEMATICAL_MODEL.md, resonance section). Runs off the
    audio thread on the analyser feed; its result is a list of candidates with a confidence built
    from sub-scores that are all shown to the user. A spectral peak is NOT assumed to be a problem:
    note partials move with the melody and are explained by a harmonic series, a resonance stays put.

    Front end: Blackman-Harris (4-term, -92 dB) window, frame N (about 5.9 Hz bins), 2x zero padding,
    hop N/4. Each frame, the peaks of the instantaneous spectrum (at least 6 dB above its local floor)
    feed a greedy polyphonic harmonic sieve: up to 3 F0 in 40-1000 Hz, each voted by at least 4 peaks
    standing 12 dB above the floor (median over +-1/2 octave) within min(30 cents, F0/8) of its
    harmonics (m <= 64), then refined by least squares over its partials. The main
    lobes of the peaks explained as partials are masked, and a long-term spectrum (power average,
    1.5 s) is updated only outside the mask: it keeps what the harmonic model does not explain - the
    colouring of noise and fixed resonances excited by broadband content - while the partials of the
    melody stay out of it. Only steady frames count (same F0 set, within 70 cents, as both neighbours,
    or no F0 in all three; the analysis runs one frame behind): across a note change truncated partials
    splatter and the harmonic model lags, so those frames are left out.

    Candidates: local maxima of that masked average at least 6 dB above its local floor (1/24-octave
    band levels; the mean of the medians of the two flanks at 1/4-1/2 octave on either side, at most
    3 dB below the higher one: the skirts of the resonance stay out of its own floor, a slope is
    interpolated across, and a spectral cliff is not taken for a peak) and at most 60 dB below the maximum of the unmasked
    long-term spectrum (significance gate); quadratic interpolation of the peak; width B at half the
    peak's height above the floor (the midpoint-gain bandwidth that defines Q for the bell filters) from
    interpolated crossings, with the window's width at the same depth removed in quadrature; Q = f / B.
    A candidate is evidence in a frame only when it is lit: the instantaneous spectrum around it is
    within 10 dB of its long-term level (a long-term peak left behind by a note that has gone is not).
    Tracking: nearest track within 25 cents; confirmed after 3 consecutive hits, dropped after 5
    misses once its recent activity has faded.

    Sub-scores (0..1): prominence S_prom = logistic((P - 4.5 dB) / 1.5 dB) (0.73 at the 6 dB detection
    threshold); persistence S_pers = share of the last 10 s of active frames in which the track was lit;
    frequency stability S_stab = exp(-(sd_Hz / (B / 4))^2), relative to the resonance's own bandwidth; non-harmonicity S_harm = 1 - share of the
    detections on which an explained partial sat; S_xnote = min(1, distinct F0 pitch classes / 3) while
    tonal frames make up at least 20 % of the track's detections, 1 when the material carries no
    confident F0 (adaptation: otherwise noise-borne resonances could never be confirmed). Confidence
    C = product. Suggested cut = -min(P - 3 dB, 12 dB) at Q clamped to 2..30. One candidate per resonance:
    a weaker candidate within half the bandwidth (at least 1/24 octave) of a stronger one is dropped.

    Second path, on the envelope of the partials (for resonances that show only through the partials of
    clean tonal material, which the residual spectrum cannot see): in every steady tonal frame, each
    harmonic's strongest explained peak is compared with a least-squares line through the other partials of its frame within
    one octave (those within 1/6 octave excluded); the residual (dB) is accumulated in a 1/48-octave map
    with a leaky integrator of 20 s of tonal frames, together with the pitch class of the note that put it
    there. A fixed resonance appears as a consistent excess of partials from different notes at the same
    frequency. Map peaks (smoothed over +-1/24 octave) with a mean residual E >= 3 dB become candidates
    (fromPartials): S_prom = logistic((E - 3 dB) / 1 dB), S_pers = min(1, samples / 8), S_xnote = min(1,
    pitch classes within +-1/8 octave / 3), S_stab = S_harm = 1 (fixed bins; harmonicity is the premise);
    Q from the width at half height, suggested cut -min(E, 12 dB). Both paths share the one-candidate-per-
    resonance rule. The thresholds are design proposals from the research notes, to be calibrated on
    labelled material. */
class ResonanceDetector
{
public:
    struct Candidate
    {
        double frequency = 0.0, q = 0.0, prominenceDb = 0.0, confidence = 0.0, suggestedCutDb = 0.0;
        double sProminence = 0.0, sPersistence = 0.0, sStability = 0.0, sHarmonic = 0.0, sCrossNote = 0.0;
        bool qIsLowerBound = false;
        bool fromPartials = false; // found by the partial-envelope path
    };

    static constexpr int kMaxTracks = 64;
    static constexpr int kMaxPeaks = 32;
    static constexpr int kMaxFramePeaks = 1024;
    static constexpr int kMaxF0 = 3;

    void prepare (double sampleRate);
    void reset();

    /** Feeds mono samples; returns the number of analysis frames produced. */
    int push (const float* samples, int count);

    /** Confirmed candidates sorted by confidence (at most `maxCount`). */
    [[nodiscard]] std::vector<Candidate> candidates (int maxCount = 8) const;
    [[nodiscard]] int framesAnalysed() const noexcept { return frames; }

private:
    friend struct ResonanceDetectorProbe; // test-only access to the analysis state

    struct Peak
    {
        double frequency, level, prominence, width;
        int bin;
        bool explained;
    };

    struct Track
    {
        bool alive = false, confirmed = false;
        double frequency = 0.0, sumCents = 0.0, sumCents2 = 0.0, sumProminence = 0.0, sumQ = 0.0, sumBandwidth = 0.0;
        int hits = 0, misses = 0, detections = 0, explained = 0, tonalFrames = 0, qLowerBound = 0;
        double recent = 0.0;           // leaky count of detections over ~10 s of active frames
        double recentFrames = 0.0;     // leaky count of active frames
        std::array<bool, 12> f0Classes {};
        double referenceHz = 0.0;
    };

    void analyseFrame();
    void localFloor (const std::vector<double>& pw, std::vector<double>& out, bool flanks);
    void findPeaks (const std::vector<double>& db, const std::vector<double>& floor, std::vector<Peak>& out, int maxCount) const;
    void findF0s();
    [[nodiscard]] bool explainedByF0 (double frequency) const;
    void maskLobe (int bin);
    void accumulatePrevious();
    static bool sameF0Set (const std::array<double, kMaxF0>& a, int na, const std::array<double, kMaxF0>& b, int nb);
    void updateTracks (bool activeFrame, double f0);
    void accumulateEnvelope();
    void envelopeCandidates (std::vector<Candidate>& out) const;

    double fs = 48000.0;
    int n = 8192, hop = 2048;
    std::unique_ptr<RealFft> fft;
    std::vector<double> window, ring, frame, power, average, fullAverage, levelDb, averageDb, instFloorDb, avgFloorDb;
    std::vector<double> bandLevel, bandFloor;
    std::vector<double> prevPower, prevLevelDb, prevInstFloorDb;
    std::vector<unsigned char> mask, prevMask, used;
    std::vector<std::complex<double>> bins;
    int writePos = 0, sinceFrame = 0, frames = 0, f0Count = 0, prevF0Count = 0, prev2F0Count = 0;
    double windowWidthHz = 0.0, leak = 0.0, averaging = 0.0, fullMaxDb = -300.0;
    bool primed = false, fullPrimed = false, prevActive = false, prev2Active = false;
    std::array<double, kMaxF0> f0s {}, prevF0s {}, prev2F0s {};
    std::vector<Peak> peaks, framePeaks, prevPeaks;
    std::array<Track, kMaxTracks> tracks {};

    // Partial-envelope map (1/48 octave from 20 Hz).
    std::vector<double> envSum, envCount;
    std::vector<std::array<float, 12>> envClass;
    double envLeak = 0.0;
    std::array<double, 512> partialLevel {}, partialHz {};
    std::array<int, 512> partialHarmonic {}, partialF0 {}, partialClass {};
};

} // namespace zygote::eq::dsp
