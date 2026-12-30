#pragma once

#include "DSP/Advice/LevelMap.h"

#include <array>
#include <string>
#include <vector>

namespace zygote::eq::dsp
{
/** A sound of one's own, learnt from finished tracks (docs/ADVICE.md section 5). Statistics in closed form, no network.

    Every track is its average level in sixth-octave bands. Over the tracks: their mean, and how much they differ from each
    other, band by band and together (covariance), pulled towards an ordinary spread while there are few of them. For another
    sound x the correction is the most likely smooth curve that explains its distance from the mean, given that tracks differ
    anyway:

        c = K (K + S (1 + 1/n) + e)^-1 (mean - x),     K: curves of about 5 dB, smooth over an octave,  S: covariance of the tracks,

    with the overall level free. Where the tracks themselves go everywhere (the lowest octave, say) nothing is asked for;
    where they always agree, the correction is almost the whole distance. Bands without sound in x are left out. */
class Signature
{
public:
    static constexpr int B = LevelMap::kBands;
    using Levels = std::array<double, B>;

    struct Track
    {
        std::string name;
        double seconds = 0.0;
        Levels level {}; // dB, 0: its own average from 250 Hz to 4 kHz
    };
    std::vector<Track> tracks;

    [[nodiscard]] bool empty() const noexcept { return tracks.empty(); }
    [[nodiscard]] Levels mean() const noexcept;
    /** How far a track of this sound may be from the mean (standard deviation, dB). */
    [[nodiscard]] Levels spread() const;
    /** dB to add to a sound with these levels (any overall level); amount 0 .. 1. */
    [[nodiscard]] Levels correction (const Levels& level, double amount = 1.0) const;

private:
    [[nodiscard]] std::vector<double> covariance() const; // B * B
};

/** Gathers the average levels of a recording piece by piece: a file of any length, or what is playing. */
class AverageLevels
{
public:
    explicit AverageLevels (double sampleRate) : listener (sampleRate), fs (sampleRate) {}
    /** A piece of some seconds. */
    void add (const float* left, const float* right, int samples);
    void add (const LevelMap& map);
    [[nodiscard]] double seconds() const noexcept { return LevelMap::kHopSeconds * (double) frames; }
    /** dB per band, 0: the average from 250 Hz to 4 kHz; bands that never sounded read -120. */
    [[nodiscard]] Signature::Levels levels() const noexcept;

private:
    LevelListener listener;
    double fs = 48000.0;
    std::array<double, LevelMap::kBands> power {};
    long frames = 0;
};

} // namespace zygote::eq::dsp
