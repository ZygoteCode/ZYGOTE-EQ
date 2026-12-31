#pragma once

#include "DSP/Bands/BandDesign.h"
#include "DSP/Filters/Svf.h"

#include <array>
#include <vector>

namespace zygote::eq::dsp
{
/** The moving part of the dynamic bands as 0.7.0 played it, for the bands made with it (BandSettings::classic): their
    sessions sound bit for bit as before. New bands use DynamicBands and SpectralBands.

    A dynamic band is its static filter followed by a second filter of the same shape, frequency and Q
    whose gain d moves between 0 dB and the band's dynamic range. Two bells of gains g and d with the same
    Q multiply to g + d at the centre and to half of it at the edges, exactly like one bell of gain g + d,
    so the pair behaves as one band whose gain moves; and because every band is a filter in series, two
    neighbouring dynamic bands add up in dB like static ones (a sum of band-passes in parallel does not).

      detector   what the band acts on: band-pass (bell), low-pass (low shelf), high-pass (high shelf) or
                 the whole signal (tilts), on the equalizer input or the sidechain, on the placement's own
                 signal; stereo bands take the mean power of left and right. One-pole power envelope over
                 8 Q / f (5 .. 500 ms, Auto at least 10 ms). Level L: 0 dB = a full-scale sine inside the band.
      Auto       L minus the band's own level over 3 s: acts when the band surges.
      Relative   bells: L minus the mean of two flanks at least an octave away (detector at twice the
                 band's Q, pink noise reads 0 dB): acts on what stands out, whatever the level. Other
                 shapes behave as Auto.
      Fixed      L in dBFS.
      gain       d = range * clamp ((L - T) / 6 dB, 0, 1); attack while it grows, release while it returns,
                 in dB; the attack is never shorter than the band filter's time constant Q / (pi f).
                 Digital silence never triggers.

    Control rate: every 32 samples. The filter for a gain comes from a table of 17 designs between 0 dB and
    the range, filled when first needed; its coefficients are interpolated in the table and ramped linearly
    over the 32 samples. Both interpolations keep the filter stable: the state update of the trapezoidal
    SVF is affine in (c1, c2, c3) and non-expansive at every design, so it is non-expansive in between.
    Real-time safe after prepare(). */
class BandDynamics
{
public:
    static constexpr int kInterval = 32;
    static constexpr double kKneeDb = 6.0, kAutoThresholdDb = 2.5, kSilenceDb = -110.0;

    void prepare (double sampleRate) noexcept;
    void reset() noexcept;

    /** Control tick, before tick(): the bands and the curve scale (it scales the ranges too). */
    void configure (const std::array<BandSettings, kNumBands>& bands, double scale) noexcept;
    /** No band acts or returns to rest: process() may be skipped. */
    [[nodiscard]] bool idle() const noexcept { return numAwake == 0; }
    void tick() noexcept;

    /** detector / sidechain: equalizer input and sidechain, aligned with the audio (two pointers each, the
        second one ignored for mono); audio: the equalizer output, in place. n <= kInterval, never across a tick. */
    void process (const double* const* detector, const double* const* sidechain, double* const* audio, int channels, int n) noexcept;

    /** What band b does now (dB added to its static gain) and the level its detector reads. */
    [[nodiscard]] double gainDb (int b) const noexcept { return bands[(std::size_t) b].gain; }
    /** Its filter runs: also while it plays its last way back to 0 dB. */
    [[nodiscard]] bool isRunning (int b) const noexcept { return bands[(std::size_t) b].live; }
    [[nodiscard]] double levelDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].level : -120.0; }
    /** Auto: the level above which the band starts to act now (its recent level + kAutoThresholdDb), dBFS. */
    [[nodiscard]] double thresholdDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].thresholdNow : -120.0; }

    /** The filter band b has at this moment on another signal (listening to one band); before process(). */
    struct SoloState
    {
        std::array<std::array<double, 4>, kMaxBandSections> s {};
    };
    void processSolo (int b, SoloState& solo, double* const* audio, int lanes, int n) const noexcept;

private:
    static constexpr int kTableSteps = 16;

    struct alignas (16) LaneState
    {
        double s1[2] { 0.0, 0.0 }, s2[2] { 0.0, 0.0 };
    };
    struct Coefficients // the six numbers of an SVF section
    {
        double c[6] { 0.25, 0.25, 0.25, 1.0, 0.0, 0.0 };
    };

    struct Band
    {
        bool awake = false, wanted = false;
        BandSettings now, next; // playing structure and the one asked for
        double range = 0.0, nextRange = 0.0;
        double logF = 0.0, logQ = 0.0;

        std::array<Svf, 2> main {}, low {}, high {};
        bool filtered = true, flanked = false;
        double envelope = 0.0, envelopeLow = 0.0, envelopeHigh = 0.0, slow = 0.0;
        double aEnvelope = 0.0, aAttack = 0.0, aRelease = 0.0, focusCorrection = 0.0;
        bool primed = false;

        double gain = 0.0, level = -120.0, thresholdNow = -120.0;
        int sections = 0;
        bool live = false, ramping = false;
        int rampAt = 0; // samples of the current ramp already played
        std::array<Coefficients, kMaxBandSections> cur {}, target {}, step {};
        std::array<LaneState, kMaxBandSections> state {};
        std::array<std::array<Coefficients, kMaxBandSections>, kTableSteps + 1> table {};
        std::array<bool, kTableSteps + 1> filled {};
    };

    void wake (Band& b) noexcept;
    void designDetector (Band& b) noexcept;
    void setTiming (Band& b) noexcept;
    const std::array<Coefficients, kMaxBandSections>& tableEntry (Band& b, int index) noexcept;
    void aim (Band& b) noexcept; // ramp towards the filter of the current gain
    static void detectLane (Band& b, int lane, const double* x, int n, double* power, double* powerLow, double* powerHigh) noexcept;
    static void runSections (Band& b, double* left, double* right, int n) noexcept; // two lanes; right may be null
    static void runLane (Band& b, int lane, double* x, int n) noexcept;

    double fs = 48000.0, aSmooth = 0.0, aSlow = 0.0;
    int numAwake = 0;
    std::vector<Band> bands { (std::size_t) kNumBands }; // on the heap: the tables are large
};

} // namespace zygote::eq::dsp
