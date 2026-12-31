#pragma once

#include "DSP/Advice/LevelMap.h"
#include "DSP/Advice/Signature.h"
#include "DSP/EqParameters.h"

#include <atomic>
#include <functional>
#include <vector>

namespace zygote::eq::dsp
{
/** One thing worth changing, and the band that changes it. */
struct AdviceItem
{
    enum class Kind
    {
        LowCut,    // sound below everything that belongs to the recording
        Tone,      // a hum or a whistle that never stops
        Resonance, // a frequency that always rings
        Surge,     // a region that jumps out at moments: hard S, boomy notes, sharp moments
        Colour     // the balance of the whole, broad and constant
    };
    Kind kind = Kind::Colour;
    BandSettings band;                     // what it does to the sound; bandsFor() turns it into parameters
    double lowHz = 20.0, highHz = 20000.0; // the region it is about
    double share = 1.0;                    // the part of the time it is there
    double sizeDb = 0.0;                   // how far it stands out when it is there
    double solved = 0.0;                   // 0 .. 1: the part of it that is gone, measured on the recording with everything in place
    double roomDb = 0.0;                   // LowCut: how much lower the highest peak is
};

struct Advice
{
    bool enough = false; // there were five seconds of sound at least
    bool full = false;   // but every band is in use: nothing can be added
    double seconds = 0.0;
    std::vector<AdviceItem> items; // the most useful first
    int tried = 0;                 // settings played through the equalizer and measured
    double before = 0.0, after = 0.0; // audible distance (LevelMap.h) from the recording without its defects
    double trimDb = 0.0;              // gain that makes the advice as loud as what plays now
    Signature::Levels levels {};      // the average levels of what plays now
};

/** Bands that make a change of the sound on top of a setting. The change is given as it should be heard; as parameters, gains
    and ranges are divided by the strength of the curve (scale), bells are narrowed where small gains play wide (Proportional),
    and where the curve passes through every point (Exact) a point goes on the curve of now plus the change. */
[[nodiscard]] std::vector<BandSettings> bandsFor (const EqParameters& now, const std::vector<BandSettings>& change);

/** The phase question, answered by numbers: does the zero-latency curve delay some frequencies enough to be heard? */
struct PhaseAdvice
{
    bool heard = false;
    double delayMs = 0.0, hz = 0.0, limitMs = 0.0; // the largest delay against what is heard there, where, and that limit
};
[[nodiscard]] PhaseAdvice advisePhase (const EqParameters& p, double sampleRate);

/** Weight (power) of a frequency for loudness, BS.1770 K-weighting. */
[[nodiscard]] double loudnessWeight (double hz) noexcept;

/** Runs job (0) .. job (count - 1), possibly at the same time; returns when all are done. */
using ParallelFor = std::function<void (int count, const std::function<void (int)>& job)>;

/** The adviser (docs/ADVICE.md section 3): listens to a recording, finds what stands in its way, tries remedies on the
    recording itself through the real equalizer, and keeps only those that measurably help. No learning, no model: levels,
    medians, regressions and the equalizer.

      listen    level map of what plays now (LevelMap), the ear's weights (Audibility)
      find      low end: the lowest bands as long as they do not follow the programme or cannot be heard; tones: lines
                that are the same in the pauses; resonances (speech, where the notes average out): height over both sides;
                surges: a band louder than its own regression on the rest of the sound allows (as ExpectedLevel, over the
                whole recording) and louder than that octave gets in three good recordings of four; colour: distance of the
                average spectrum from the nearest usual shape (speech, singing, mix) beyond the natural spread, or the
                correction asked for by a signature
      try       for every surge some fifteen settings (dynamic with the threshold where the excess begins, spectral, static;
                several depths and widths), rendered and judged by the audible distance from the recording minus the defect;
                then the best one refined one value at a time
      keep      every band that does not lower the distance by itself is taken out again

    A good recording gets little or nothing: thresholds are on the careful side. Runs for a second or two on a few
    threads; never on the audio thread. */
class Advisor
{
public:
    static constexpr double kShortestSeconds = 5.0, kLongestSeconds = 20.0;

    struct Request
    {
        const float* left = nullptr;
        const float* right = nullptr; // null: mono
        int samples = 0;
        double sampleRate = 48000.0;
        EqParameters current;         // what plays now: the advice is added to it
        const Signature* signature = nullptr; // a sound to come closer to, instead of the usual shapes
        bool colourOnly = false;      // and nothing else
        bool lookOnly = false;        // finds, but tries nothing: a tenth of the work, for marks that follow the music
        ParallelFor parallel;         // empty: one after the other
        std::atomic<float>* progress = nullptr;
        const std::atomic<bool>* stop = nullptr;
    };
    [[nodiscard]] static Advice run (const Request& request);
};

} // namespace zygote::eq::dsp
