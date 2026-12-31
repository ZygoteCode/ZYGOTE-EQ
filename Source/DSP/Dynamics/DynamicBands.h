#pragma once

#include "DSP/Bands/BandDesign.h"
#include "DSP/Dynamics/AnalyticInput.h"
#include "DSP/Dynamics/ExpectedLevel.h"
#include "DSP/Dynamics/GainLaw.h"

#include <array>
#include <vector>

namespace zygote::eq::dsp
{
/** One second-order section on frames of four numbers (two channels of an analytic signal), for the detectors. */
struct DetectorSection
{
    double c1 = 0.5, c2 = 0.0, c3 = 0.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
    alignas (16) double s1[4] { 0.0, 0.0, 0.0, 0.0 };
    alignas (16) double s2[4] { 0.0, 0.0, 0.0, 0.0 };

    void set (const BiquadCoefficients& c) noexcept;
    void clear() noexcept;
    /** pairs: 1 (two numbers of a frame) or 2 (all four). */
    void run (double* frames, int pairs, int n) noexcept;
};

/** What the dynamic bands compare a level with: the sound in ten octave bands, 31 Hz to 16 kHz, for the left and the right
    signal, or for mid and side; they rise at once and fall within some periods, so that an onset does not find the rest of the
    sound behind it. Runs only while a band with automatic detection needs it. */
class OctaveLevels
{
public:
    static constexpr int kOctaves = 10;
    void prepare (double sampleRate) noexcept;
    void reset() noexcept;
    void process (const double* frames, int n) noexcept;
    /** Control tick: the levels in dB (0 dB: a full-scale sine). */
    void tick() noexcept;
    /** Mean level (dB) of the octaves at least one octave away from lowHz .. highHz; false when there is none. */
    [[nodiscard]] bool around (StereoMode part, double lowHz, double highHz, double& levelDb) const noexcept;
    /** The sound is on: its octaves within 35 dB of their recent loudest, the whole of it, followed in 5 ms, within 20 dB. (The
        octaves alone go on for a quarter of a second after the end.) */
    [[nodiscard]] bool active (StereoMode part) const noexcept { return awake[(std::size_t) laneOf (part)] && on[(std::size_t) laneOf (part)]; }
    /** Seconds since the last pause ended. */
    [[nodiscard]] double sinceOnset (StereoMode part) const noexcept { return onset[(std::size_t) laneOf (part)]; }
    [[nodiscard]] static double centre (int octave) noexcept { return 31.25 * (double) (1 << octave); }

private:
    [[nodiscard]] static int laneOf (StereoMode part) noexcept
    {
        return part == StereoMode::Stereo ? 2 : (part == StereoMode::Right || part == StereoMode::Side ? 1 : 0);
    }
    std::array<std::array<DetectorSection, 2>, kOctaves> filters {};
    std::array<double, kOctaves> smoothing {};
    std::array<std::array<double, 2>, kOctaves> power {};
    std::array<std::array<double, 3>, kOctaves> level {}; // first signal, second, both
    std::array<double, 2> whole {};                       // power of each signal
    std::array<double, 3> loudest {}, loudestWhole {}, onset {};
    std::array<bool, 3> awake {}, on {};
    double fall = 0.0, rise = 0.0, wholeSmoothing = 0.0, tickSeconds = 0.0;
    int count = kOctaves;
};

/** The moving part of the dynamic bands, second engine (0.8.0; docs/DYNAMIC_EQ.md, docs/MATHEMATICAL_MODEL.md section 9.1).
    Bands made with 0.7.0 keep the first one (BandDynamics), bit for bit.

    As there, a dynamic band is its static filter followed by a second filter of the same shape, frequency and Q whose
    gain moves between 0 dB and the band's range, so it behaves like one band whose gain moves, and neighbours add up in dB.
    What is new:

      detector    on the analytic signal (PhaseSplitter), so the level of a tone does not ripple: it can be six times
                  faster than before without adding distortion. Two sections, 12 dB/oct on each side: the detector hears its
                  band, not the loud lows next to it. The region it listens to may be another one (freeDetection).
      threshold   Auto: above the level the band should have now, given its last seconds and the rest of the sound
                  (ExpectedLevel) plus an offset. Relative: above its two neighbourhoods. Fixed: dBFS.
      law         soft knee, then `slope` dB of change per dB, rounded into the range (GainLaw.h).
      times       automatic: scaled with the frequency, with a fast release and a slow one that holds what lasts (the larger
                  change wins); or the two times set by hand.
      look-ahead  in the phase modes that delay the sound anyway, a band sees its event coming by about its attack time.

    Bands with BandSpectral on are left to SpectralBands. Control rate: every 32 samples, coefficients in between from a
    table of designs and ramped linearly; stable for the same reason as in BandDynamics. Real-time safe after prepare(). */
class DynamicBands
{
public:
    static constexpr int kInterval = 32;

    void prepare (double sampleRate);
    void reset() noexcept;
    /** Control tick, before tick(). lookAhead: samples by which the detectors' input comes before the audio. */
    void configure (const std::array<BandSettings, kNumBands>& bands, double scale, int lookAhead) noexcept;
    /** After configure(), when what the detectors read jumps in time (another latency plays now), or starts with this many samples
        of nothing: until their filters have forgotten that, the bands stay as they are. */
    void distrust (int emptySamples) noexcept;
    [[nodiscard]] bool idle() const noexcept { return numAwake == 0; }
    [[nodiscard]] bool uses (bool sidechain) const noexcept { return usesInput[sidechain ? 1 : 0]; }
    void tick() noexcept;
    /** inputs: the analytic input and sidechain, already fed with these n samples; audio: the equalizer output, in place. */
    void process (const AnalyticInput& input, const AnalyticInput& sidechain, double* const* audio, int channels, int n) noexcept;

    /** What band b does now: dB added to its static gain, the level its detector reads, where it starts to act and where the
        whole range is in use (dBFS, a full-scale sine reads 0). */
    [[nodiscard]] double gainDb (int b) const noexcept { return bands[(std::size_t) b].gain; }
    [[nodiscard]] double levelDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].level : -120.0; }
    [[nodiscard]] double thresholdDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].thresholdNow : -120.0; }
    [[nodiscard]] bool awake (int b) const noexcept { return bands[(std::size_t) b].awake; }

    /** Runs the filter band b has at this moment on another signal, with states of its own (listening to one band). */
    struct SoloState
    {
        std::array<std::array<double, 4>, kMaxBandSections> s {};
    };
    void processSolo (int b, SoloState& solo, double* const* audio, int lanes, int n) const noexcept;

private:
    static constexpr int kTableSteps = 32;

    struct alignas (16) LaneState
    {
        double s1[2] { 0.0, 0.0 }, s2[2] { 0.0, 0.0 };
    };
    struct Coefficients
    {
        double c[6] { 0.25, 0.25, 0.25, 1.0, 0.0, 0.0 };
    };
    struct Band
    {
        bool awake = false, wanted = false;
        BandSettings now, next;
        double range = 0.0, nextRange = 0.0;
        double logF = 0.0, logQ = 0.0, logLow = 0.0, logHigh = 0.0;

        // Detector.
        std::array<DetectorSection, 4> main {};
        std::array<DetectorSection, 2> low {}, high {};
        int numMain = 0, delay = 0;
        // Control ticks until a detector that started in the middle of a sound can be believed (the band stays as it is until then), and
        // how many its filters need.
        int settling = 0, settled = 0;
        bool flanked = false;
        double detectorGain = 1.0, neighbourCorrection = 0.0, lowShare = 0.5, highShare = 0.5;
        double envelope = 0.0, envelopeLow = 0.0, envelopeHigh = 0.0, smoothing = 0.0;
        double regionLow = 20.0, regionHigh = 20000.0; // what the detector covers, for the rest of the sound
        ExpectedLevel expectation;

        // Movement.
        double attack = 0.0, release = 0.0, slowAttack = 0.0, slowRelease = 0.0;
        double quick = 0.0, lasting = 0.0; // two followers of the size of the change
        double gain = 0.0, level = -120.0, thresholdNow = -120.0;

        // The moving filter: designs from 0 to `span`, the range rounded up, so that a range that moves keeps them.
        double span = 0.0;
        int sections = 0;
        bool live = false, ramping = false, arrived = true; // arrived: at the design of its gain, not still on the way to it
        double aimedAt = 0.0;                               // place in the table of the last aim
        int rampAt = 0;
        std::array<Coefficients, kMaxBandSections> cur {}, target {}, step {};
        std::array<LaneState, kMaxBandSections> state {};
        std::array<std::array<Coefficients, kMaxBandSections>, kTableSteps + 1> table {};
        std::array<bool, kTableSteps + 1> filled {};
    };

    void wake (Band& b) noexcept;
    void restartDetector (Band& b) noexcept;
    void designDetector (Band& b) noexcept;
    void setTiming (Band& b) noexcept;
    const std::array<Coefficients, kMaxBandSections>& tableEntry (Band& b, int index) noexcept;
    void designAt (const Band& b, double gainDb, std::array<Coefficients, kMaxBandSections>& out) const noexcept;
    void aim (Band& b) noexcept;
    void detect (Band& b, const AnalyticInput& input, bool stereo, int n) noexcept;
    static void runLane (Band& b, int lane, double* x, int n) noexcept;

    double fs = 48000.0, aSmooth = 0.0;
    int numAwake = 0, ahead = 0;
    bool usesInput[2] { false, false };
    std::vector<Band> bands;
    // The rest of the sound: input and sidechain, as left / right and as mid / side.
    std::array<OctaveLevels, 4> octaves;
    std::array<bool, 4> octavesUsed {};
};

} // namespace zygote::eq::dsp
