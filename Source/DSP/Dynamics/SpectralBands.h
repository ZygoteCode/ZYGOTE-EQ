#pragma once

#include "DSP/Bands/BandDesign.h"
#include "DSP/Dynamics/AnalyticInput.h"
#include "DSP/Dynamics/GainLaw.h"
#include "DSP/Filters/Svf.h"

#include <array>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** The grid of the spectral bands: twelve channels per octave from 19.4 Hz to 19.9 kHz (or 0.46 of the rate), on the notes of the
    tempered scale: 440 Hz is one of them. */
struct SpectralGrid
{
    static constexpr int kPerOctave = 12, kMaxChannels = 121, kReach = 14;
    static constexpr double kLowHz = 19.445436482630058; // 440 * 2^-4.5
    static constexpr double kMaxGainDb = 30.0;

    double fs = 0.0;
    int count = 0;
    std::array<double, kMaxChannels> hz {};
    /** Response (dB, per dB of gain) of a channel's bell kReach channels below its centre to kReach above it; it widens a
        little with the gain: one row every half dB. Beyond, it falls by `fall` per channel from `far`. */
    static constexpr int kRows = 2 * (int) kMaxGainDb + 1;
    std::array<std::array<float, 2 * kReach + 1>, kRows> reach {};
    std::array<float, kRows> far {};
    float fall = 0.0f;
    [[nodiscard]] static std::size_t rowOf (float gainDb) noexcept { return (std::size_t) std::min (kRows - 1, (int) (2.0f * std::abs (gainDb) + 0.5f)); }

    /** The bell of a channel at a gain, exactly as it plays: designs at every whole dB, interpolated in between. */
    [[nodiscard]] SvfCoefficients bell (int channel, double gainDb) const noexcept;
    /** Its squared magnitude is a ratio of two polynomials in s2 = sin^2 (w / 2): three coefficients of the numerator, three of
        the denominator (any thread: the graph draws this). */
    [[nodiscard]] std::array<double, 6> polynomials (int channel, double gainDb) const noexcept;
    /** The same at one angular frequency (radians per sample). */
    [[nodiscard]] double power (int channel, double gainDb, double w) const noexcept;

    /** One grid per sample rate, shared by every instance. Not for the audio thread. */
    [[nodiscard]] static std::shared_ptr<const SpectralGrid> forRate (double fs);

private:
    static constexpr int kGains = 2 * (int) kMaxGainDb + 1;
    std::vector<std::array<double, 6>> table; // channel * kGains + (gain + 30)
};

/** Bands that move only the frequencies that stand out (BandSpectral; docs/DYNAMIC_EQ.md section 5), without latency.

    Analysis: a bank of complex resonators on the analytic signal, two poles per channel, a twelfth of an octave wide; at
    each control tick the power of every channel is read from the instantaneous envelope and smoothed over about forty
    periods. A tone between two channels, which reads up to 3 dB low on both, is recognised by its neighbours and put right. A
    channel stands out by its level minus the power mean of the octave on each side of it (without its two neighbours): partials
    are compared with partials, not with the valleys between them. Auto: more than 4 dB plus the
    offset; Relative: more than the threshold; Fixed: more than the threshold in dBFS, along a line that falls 1.5 dB per
    octave, the way music does.

    Action: one narrow bell per channel (1.75 / 12 octave between its half-gain points), in series, whose gains are divided so
    that the sum in dB is the wanted change at every channel: a whole region moves by the range (between two channels by 2 to 3 %
    less, never more), a single channel reaches its full depth. Wide and Medium spread each action over a third and a sixth of an octave.

    Every bell is an ordinary section, so the response at any moment is known exactly and the graph draws it (SpectralGrid).
    Real-time safe after prepare(). */
class SpectralBands
{
public:
    static constexpr int kInterval = 32;
    static constexpr int kMaxChannels = SpectralGrid::kMaxChannels;

    void prepare (double sampleRate);
    void reset() noexcept;
    void configure (const std::array<BandSettings, kNumBands>& bands, double scale, int lookAhead) noexcept;
    /** As DynamicBands::distrust. */
    void distrust (int emptySamples) noexcept;
    [[nodiscard]] bool idle() const noexcept { return numAwake == 0; }
    [[nodiscard]] bool uses (bool sidechain) const noexcept { return usesInput[sidechain ? 1 : 0]; }
    void tick() noexcept;
    void process (const AnalyticInput& input, const AnalyticInput& sidechain, double* const* audio, int channels, int n) noexcept;

    /** The largest change band b makes now (dB, signed), the level of the channel that makes it and the one above which it
        acts, both carried to the frequency of the band along the line of the fixed threshold. */
    [[nodiscard]] double gainDb (int b) const noexcept { return bands[(std::size_t) b].largest; }
    [[nodiscard]] double levelDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].level : -120.0; }
    [[nodiscard]] double thresholdDb (int b) const noexcept { return bands[(std::size_t) b].awake ? bands[(std::size_t) b].threshold : -120.0; }
    [[nodiscard]] bool awake (int b) const noexcept { return bands[(std::size_t) b].awake; }
    /** What band b compares, for the graph: the level of every channel it covers (lo <= c < hi) and the one above which it acts. */
    void look (int b, float* levelDb, float* thresholdDb, int& lo, int& hi) const noexcept;
    /** Gains of the bells that act on one part of the signal; null while none does. */
    [[nodiscard]] const float* gainsOf (StereoMode part) const noexcept
    {
        const auto& p = parts[(std::size_t) static_cast<int> (part)];
        return p.acting ? p.gain.data() : nullptr;
    }
    [[nodiscard]] const std::shared_ptr<const SpectralGrid>& getGrid() const noexcept { return grid; }

    /** The change that one band makes by itself, on another signal (listening to it): the band whose bells are kept ready from
        the next tick on (-1: none), and its bells at work, before process(). */
    void setSolo (int band) noexcept { soloBand = band; }
    void processSolo (double* const* audio, int lanes, int n) noexcept;

private:
    using Row = std::array<float, (std::size_t) kMaxChannels>;
    struct Band
    {
        bool awake = false, wanted = false, shaped = false;
        int settling = 0; // control ticks for which it stays as it is: what it hears cannot be believed yet
        BandSettings now, next;
        double range = 0.0, nextRange = 0.0;
        double logF = 0.0, logQ = 0.0;
        double largest = 0.0, level = -120.0, threshold = -120.0;
        int lo = 0, hi = 0;             // channels where the shape reaches at least 2 % of its range
        int first = 0, last = 0;        // the same and those it has left but still has to let go
        Row weight {}, quick {}, lasting {};
        Row rise {}, fall {}, slowRise {}, slowFall {}; // of the followers, per control tick
    };
    struct Bank // one input: left and right
    {
        alignas (16) std::array<Row, 8> y {}; // two stages of left (re, im) and right (re, im)
        // Control ticks until a channel that joined in the middle of a sound can be believed, and for which the levels stay as they are
        // because what it reads jumped in time.
        std::array<int, (std::size_t) kMaxChannels> young {}, held {};
        int lo = 0, hi = 0;
        bool used = false;
    };
    struct Levels // of one part of one input
    {
        Row power {}, db {}, around {};
        bool used = false;
        void forget (int channel) noexcept
        {
            power[(std::size_t) channel] = 0.0f;
            db[(std::size_t) channel] = around[(std::size_t) channel] = -130.0f;
        }
    };
    struct Section
    {
        double cur[6] { 0.25, 0.25, 0.25, 1.0, 0.0, 0.0 }, step[6] {}, goal[6] { 0.25, 0.25, 0.25, 1.0, 0.0, 0.0 };
        double s[4] {}; // s1, s2 of the two lanes
        bool live = false, ramping = false;
    };
    struct Part
    {
        std::array<Section, (std::size_t) kMaxChannels> section {};
        Row wanted {}, gain {};
        bool acting = false;
        int lo = 0, hi = 0;
    };

    void wake (Band& b) noexcept;
    void follow (Band& b) noexcept;
    void shape (Band& b) noexcept;
    void setTiming (Band& b) noexcept;
    void measure (int input, StereoMode part) noexcept;
    void act (Band& b) noexcept;
    [[nodiscard]] double thresholdAt (const Band& b, const Levels& l, int channel) const noexcept;
    void aim (Part& p) noexcept;
    /** Samples by which the bank reads its input behind the latest. */
    [[nodiscard]] int behind() const noexcept;
    /** Control ticks a channel needs to forget how it started. */
    [[nodiscard]] int ticksToForget (int channel, int emptySamples) const noexcept;
    void runBank (Bank& bank, const double* frames, int n) noexcept;
    static void runPart (Part& p, double* const* x, int lanes, int rampAt, int n) noexcept;
    [[nodiscard]] static std::size_t levelIndex (bool sidechain, StereoMode part) noexcept
    {
        return (std::size_t) (static_cast<int> (part) + (sidechain ? kNumStereoModes : 0));
    }

    double fs = 48000.0, aSmooth = 0.0;
    int numAwake = 0, ahead = 0, rampAt = 0;
    bool usesInput[2] { false, false };
    std::shared_ptr<const SpectralGrid> grid;
    Row poleRe {}, poleIm {}, poleGain {}, smoothing {}; // of the bank, and of the power at the control rate
    std::vector<Band> bands;
    std::array<Bank, 2> banks;
    std::array<Levels, 2 * kNumStereoModes> levels;
    std::vector<Part> parts;
    int soloBand = -1, soloReady = -1;
    Part soloPart;
};

} // namespace zygote::eq::dsp
