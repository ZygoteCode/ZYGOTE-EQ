#pragma once

#include "DSP/EqParameters.h"
#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Filters/Svf.h"

#include <array>

namespace zygote::eq::dsp
{
/** One band of the Adaptive Spectral EQ (docs/MATHEMATICAL_MODEL.md, adaptive section).

    It acts only while a measurable condition holds: the level in its band exceeds (cut) or falls
    below (boost) a threshold, measured either in dBFS (absolute) or relative to the spectral
    neighbourhood (relative: band level minus the power mean of two flank bands at f 2^(+-s) with the
    same Q, s = max(1/2, BW) octaves, BW the -3 dB bandwidth of the band: the flanks are adjacent
    constant-Q bands and never overlap the band itself, so wide bands keep their contrast; constant-Q
    bands pass equal power on pink noise, so 0 dB means "no excess" and the trigger does not depend on
    the input gain). Measured contrast (docs/MEASUREMENTS.md): a resonance of +12 dB with the band's Q
    reads about +3.5 to +4.2 dB for Q up to 3 and +6 dB at Q 6; pink noise reads 0 dB with a spread of
    about +-1.5 dB.

      detector    L = 10 log10(mean square of BP_f,Q(x)), one-pole power envelope over 8 Q / f seconds
                  (about 8 cycles of the bandwidth, 5 .. 500 ms: band-limited noise fluctuates as 1/sqrt(B T))
                  BP: magnitude-matched band-pass (design::bandPassMatched), which keeps the analog
                  band shape up to Nyquist (the bilinear one closes at Nyquist).
      gain        cut:   g = -range * clamp((L - T) / W, 0, 1)     boost: g = +range * clamp((T - L) / W, 0, 1)
                  digital silence (band level below -120 dBFS) never triggers the band
      ballistics  in dB; attack tau >= max(user, Q / (pi f)), release tau >= 4 attack
      audio       y = x + mix (10^(g/20) - 1) BP_f,Q(x), BP = design::bandPassMatchedZeroPhase:
                  impulse-invariant poles, exactly 1 at f0, so the band reaches exactly g at f0.
                  Four band-pass lanes: the caller cross-fades between two stereo routes (slots).

    The band-pass coefficients do not change while the band acts: only the feed-forward gain moves,
    so the structure is stable by construction whatever the gain modulation (proposal of the research
    note analysis_adaptive_loudness.md, section C). When the user moves the frequency or Q, the
    filters are redesigned in place without clearing their states (the caller smooths the values),
    and the audio band-pass is a trapezoidal SVF, whose state update stays bounded under coefficient
    changes. W (knee) = 6 dB / sensitivity. */
class AdaptiveBand
{
public:
    static constexpr int kLanes = 4; // audio band-pass states: two routing slots of two channels
    static constexpr double kSilenceDb = -120.0;

    using Settings = AdaptiveSettings;

    /** The audio band-pass (for displays: the band's response is |1 + (K - 1) BP|). */
    static BiquadCoefficients audioBandPass (double frequency, double q, double fs) noexcept
    {
        return design::bandPassMatchedZeroPhase (frequency, q, fs);
    }

    void prepare (double sampleRate);
    void reset() noexcept;
    /** Clears the audio band-pass states of one routing slot (lanes 2 slot, 2 slot + 1). */
    void resetAudio (int slot) noexcept;
    void setSettings (const Settings& s) noexcept;
    [[nodiscard]] const Settings& getSettings() const noexcept { return settings; }

    /** Detector update from the (linked) detector signal; call once per sample before processing
        the channels. The detector input is the band's routed input or sidechain (see EqProcessor). */
    void detect (double detectorSample) noexcept;
    /** Applies the current gain to one sample of a lane (0 .. 3). */
    double process (int lane, double x) noexcept { return x + delta (lane, x); }
    /** The change the band makes to one sample of a lane, (K - 1) BP(x): exactly 0 at 0 dB. */
    double delta (int lane, double x) noexcept;

    [[nodiscard]] double gainDb() const noexcept { return gain; }
    /** Focused relative detection: the detector band-pass has twice the band's Q and the flanks sit at
        f 2^(+-s), s = max(1, 2 BW) octaves, with the band's Q; the reading is corrected by
        10 log10(I(Q) / I(2 Q)), I(Q) = 2 atan(sqrt(4 Q^2 - 1)) / sqrt(4 Q^2 - 1) the power of a
        constant-Q band-pass on pink noise, so pink noise still reads about 0 dB (Q = 0.5: limit 2). */
    static double pinkPower (double q) noexcept;
    /** Disabled and back at exactly 0 dB: the caller may skip the band (and reset() it on waking). */
    [[nodiscard]] bool isIdle() const noexcept { return ! settings.enabled && gain == 0.0; }
    [[nodiscard]] double detectorDb() const noexcept { return level; }
    /** Last output of the detector band-pass: what the detector hears (for listening). */
    [[nodiscard]] double detectorBandSample() const noexcept { return lastBand; }

private:
    void design() noexcept;
    double focusCorrectionDb = 0.0;

    double fs = 48000.0;
    Settings settings;
    Biquad detBand, detLow, detHigh;
    std::array<Svf, kLanes> audioBand {};
    double envBand = 0.0, envLow = 0.0, envHigh = 0.0, aEnv = 0.0, lastBand = 0.0;
    double aAttack = 0.0, aRelease = 0.0;
    double gain = 0.0, linear = 1.0, level = -120.0;
};

} // namespace zygote::eq::dsp