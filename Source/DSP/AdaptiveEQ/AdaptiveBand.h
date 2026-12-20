#pragma once

#include "DSP/Filters/BiquadDesign.h"

#include <array>

namespace zygote::eq::dsp
{
/** One band of the Adaptive Spectral EQ (docs/MATHEMATICAL_MODEL.md, adaptive section).

    It acts only while a measurable condition holds: the level in its band exceeds (cut) or falls
    below (boost) a threshold, measured either in dBFS (absolute) or relative to the spectral
    neighbourhood (relative: band level minus the power mean of two flank bands at f 2^(+-1/2) with
    the same Q; constant-Q bands pass equal power on pink noise, so 0 dB means "no excess" and the
    trigger does not depend on the input gain).

      detector    L = 10 log10(mean square of BP_f,Q(x)), one-pole power envelope over 8 Q / f seconds
                  (about 8 cycles of the bandwidth, 5 .. 500 ms: band-limited noise fluctuates as 1/sqrt(B T))
      gain        cut:   g = -range * clamp((L - T) / W, 0, 1)     boost: g = +range * clamp((T - L) / W, 0, 1)
      ballistics  in dB; attack tau >= max(user, Q / (pi f)), release tau >= 4 attack
      audio       y = x + (10^(g/20) - 1) BP_f,Q(x)

    The band-pass coefficients never change while the band runs: only the feed-forward gain moves,
    so the structure is stable by construction whatever the modulation (proposal of the research
    note analysis_adaptive_loudness.md, section C). W (knee) = 6 dB / sensitivity. */
class AdaptiveBand
{
public:
    static constexpr int kMaxChannels = 2;

    struct Settings
    {
        bool enabled = false;
        double frequency = 1000.0;
        double q = 4.0;
        double thresholdDb = 6.0;     // relative: dB above the neighbourhood; absolute: dBFS
        double rangeDb = 6.0;         // 0 .. 24
        bool boost = false;           // false: cut above the threshold; true: boost below it
        bool relative = true;
        double attackMs = 5.0;        // 0.5 .. 100
        double releaseMs = 120.0;     // 10 .. 2000
        double sensitivity = 1.0;     // knee width W = 6 dB / sensitivity (0.25 .. 4)
    };

    void prepare (double sampleRate);
    void reset() noexcept;
    void setSettings (const Settings& s) noexcept;
    [[nodiscard]] const Settings& getSettings() const noexcept { return settings; }

    /** Detector update from the (linked) detector signal power; call once per sample before
        processing the channels. The detector input is typically the mono sum of the band input. */
    void detect (double detectorSample) noexcept;
    /** Applies the current gain to one channel sample. */
    double process (int channel, double x) noexcept;

    [[nodiscard]] double gainDb() const noexcept { return gain; }
    [[nodiscard]] double detectorDb() const noexcept { return level; }

private:
    void design() noexcept;

    double fs = 48000.0;
    Settings settings;
    Biquad detBand, detLow, detHigh;
    std::array<Biquad, kMaxChannels> audioBand {};
    double envBand = 0.0, envLow = 0.0, envHigh = 0.0, aEnv = 0.0;
    double aAttack = 0.0, aRelease = 0.0;
    double gain = 0.0, linear = 1.0, level = -120.0;
};

} // namespace zygote::eq::dsp
