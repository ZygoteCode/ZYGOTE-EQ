#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"

#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** The levels of a recording over time and frequency, as the advice needs them (docs/ADVICE.md section 2).

    Sixth-octave bands from 20 Hz to 20.5 kHz, every 20 ms, for the mid and the side signal: power of the bins inside a band
    (Hann window) over the noise bandwidth of the window, so a full-scale sine reads 0 dB. Two window lengths: 171 ms below
    320 Hz, 43 ms above. */
struct LevelMap
{
    static constexpr int kPerOctave = 6, kBands = 60;
    static constexpr double kHopSeconds = 0.020, kSilenceDb = -120.0;

    [[nodiscard]] static double edgeHz (int band) noexcept { return 20.0 * std::exp2 ((double) band / kPerOctave); }
    [[nodiscard]] static double centreHz (int band) noexcept { return 20.0 * std::exp2 ((band + 0.5) / kPerOctave); }
    /** The band a frequency falls into, limited to the ones there are. */
    [[nodiscard]] static int bandOf (double hz) noexcept { return std::clamp ((int) std::floor (kPerOctave * std::log2 (std::max (hz, 1.0) / 20.0)), 0, kBands - 1); }

    int frames = 0;
    std::vector<float> mid, side; // frames * kBands, dB

    [[nodiscard]] const float* midAt (int frame) const noexcept { return mid.data() + frame * kBands; }
    [[nodiscard]] const float* sideAt (int frame) const noexcept { return side.data() + frame * kBands; }
};

/** Measures level maps. Not for the audio thread. */
class LevelListener
{
public:
    explicit LevelListener (double sampleRate);
    /** right may be null (mono). Only the bands from firstBand to lastBand are measured; the others read as silence. Once `stop`
        is true it returns soon, with a map that is not complete. */
    [[nodiscard]] LevelMap listen (const float* left, const float* right, int samples, int firstBand = 0, int lastBand = LevelMap::kBands, const std::atomic<bool>* stop = nullptr);

private:
    struct Window
    {
        int n = 0;
        std::unique_ptr<RealFft> fft;
        std::vector<double> window, frame;
        std::vector<std::complex<double>> bins;
        double normalisation = 1.0;
        std::array<int, LevelMap::kBands> from {}, to {};
        std::array<std::vector<float>, LevelMap::kBands> weight;
    };
    void prepare (Window& w, int order);
    void measure (Window& w, const std::vector<float>& x, int centre, int firstBand, int lastBand, float* out);

    double fs = 48000.0;
    int split = 24; // bands below it use the long window
    Window longer, shorter;
};

/** How loud a level is for the ear at an ordinary listening volume: B weighting, dB. */
[[nodiscard]] double earWeightDb (double hz) noexcept;

/** The ear's view of a level map: how much every band counts at every moment. A band counts by its loudness (0.3 power of its
    weighted intensity) above what the rest of the frame masks (27 dB per bark towards the lows, 10 towards the highs, from
    12 dB below the masker) and above what is too soft beside the loud moments (60 dB below them). Only levels against each other
    matter: the same recording, softer, is heard the same way. */
class Audibility
{
public:
    explicit Audibility (const LevelMap& map);

    /** Loudness of a level (dB) in a band of a frame, 0 when it is masked. */
    [[nodiscard]] double loudness (int frame, int band, double levelDb) const noexcept
    {
        const double over = stevens (levelDb + ear[(std::size_t) band]) - threshold[(std::size_t) (frame * LevelMap::kBands + band)];
        return over > 0.0 ? over : 0.0;
    }
    [[nodiscard]] double total() const noexcept { return sum; }
    /** Weighted level of the whole frame (dB). */
    [[nodiscard]] double frameDb (int frame) const noexcept { return level[(std::size_t) frame]; }
    /** The frames with sound: within 35 dB of the loud ones. */
    [[nodiscard]] const std::vector<int>& active() const noexcept { return awake; }
    /** The weighted level that one frame in twenty reaches (dB). */
    [[nodiscard]] double loudDb() const noexcept { return loud; }
    /** The usual weighted level of those frames (median, dB). */
    [[nodiscard]] double usualDb() const noexcept { return usual; }

    [[nodiscard]] static double stevens (double weightedDb) noexcept { return std::exp (0.06907755278982137 * weightedDb); } // 10^(0.03 dB)

private:
    std::array<double, LevelMap::kBands> ear {};
    std::vector<float> threshold;
    std::vector<double> level;
    std::vector<int> awake;
    double usual = -120.0, loud = -120.0, sum = 0.0;
};

/** What a level map should have been: the recording minus what is wrong with it. */
struct IdealMap
{
    explicit IdealMap (const LevelMap& map) : source (&map), midLess (map.mid.size(), 0.0f), sideLess (map.side.size(), 0.0f) {}
    const LevelMap* source;
    std::vector<float> midLess, sideLess; // frames * kBands: dB to take away (negative: to add)
};

/** Audible distance of a map from an ideal, over some bands: the mean of sqrt (d^2 + 1) - 1, d in dB, every band and moment
    weighted by its loudness in the ideal (or in the map, where it adds sound). About d^2 / 2 for small differences and |d|
    for large ones. Relative to the loudness of all bands, so the distances of separate regions add up. The map may be an
    excerpt that starts at a later frame of the ideal. */
[[nodiscard]] double audibleDistance (const LevelMap& map, const IdealMap& ideal, const Audibility& ear, int firstBand = 0, int lastBand = LevelMap::kBands, int firstFrame = 0) noexcept;

} // namespace zygote::eq::dsp
