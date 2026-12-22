#pragma once

#include "DSP/EqParameters.h"
#include "DSP/Filters/Svf.h"
#include "DSP/ZPBA/BandLayout.h"

#include <array>

namespace zygote::eq::dsp
{
/** Dynamic faders (0.5.0, docs/MATHEMATICAL_MODEL.md): every fader of the active layout can move with
    the level of its own band, on top of the static curve.

    Detection, a constant-Q filter bank at the fader centres (magnitude-matched band-passes at twice the
    band's Q, on the routed detector signal), one power envelope per band over 8 Q / f (5 .. 500 ms):
      Relative  L_k = 10 log10 P_k - 10 log10 ((P_k-d + P_k+d) / 2), d = bands per octave, one side at the
                ends: equal-Q bands pass equal power on pink noise, so 0 dB means no excess over the
                neighbours an octave away;
      Temporal  L_k = 10 log10 P_k - 10 log10 S_k, S_k the band's own power over 3 s: 0 dB on a steady
                signal, positive while the band surges above its recent level;
      Absolute  L_k = 10 log10 P_k, dBFS.
    Gain, every 32 samples: g_k = R_k clamp ((L_k - T) / W, 0, 1), W = 6 dB / sensitivity, R_k the fader's
    dynamic range (negative: cuts as the band rises above the threshold, positive: boosts); attack
    while |target| grows, release while it shrinks, attack never shorter than the band filter's time
    constant Q / (pi f); digital silence never triggers. The linear gain ramps over the 32 samples.
    Audio, in parallel on the equalizer output: y = x + sum_k (K_k - 1) BP_k(x), BP_k the zero-phase
    matched band-pass at the fader centre with the band's Q, so a lone band reaches exactly g_k at its
    centre; the band-pass coefficients never change while a gain moves, only the feed-forward gains do.
    Off (or every range 0, every gain back at exactly 0 dB): idle() is true and nothing is computed. */
class DynamicFaders
{
public:
    static constexpr int kInterval = 32;
    static constexpr int kLanes = 2;

    void prepare (double sampleRate);
    void reset() noexcept;

    /** Control rate: the layout (a change resets the bank), settings and the active layout's ranges. */
    void configure (LayoutId layout, const DynamicSettings& settings, const std::array<double, kMaxBands>& rangesDb) noexcept;
    /** Nothing configured to act and every gain exactly 0 dB: process() may be skipped (the next
        non-idle call starts from clean states). */
    [[nodiscard]] bool idle() const noexcept { return ! active; }
    /** Control tick: levels, targets and ballistics; the gains ramp over the next kInterval samples. */
    void tick() noexcept;
    /** One sample: detector bank update from det, then the dynamic change applied to numLanes lanes. */
    void process (double det, double* lanes, int numLanes) noexcept;

    [[nodiscard]] double gainDb (int band) const noexcept { return band >= 0 && band < numBands ? gain[(std::size_t) band] : 0.0; }
    [[nodiscard]] double levelDb (int band) const noexcept { return band >= 0 && band < numBands ? level[(std::size_t) band] : -120.0; }
    [[nodiscard]] int bands() const noexcept { return numBands; }

    /** Nominal Q of a band of a layout (1, 2/3 or 1/3 octave): sqrt(2^N) / (2^N - 1). */
    static double bandQ (LayoutId layout) noexcept;

private:
    void design() noexcept;
    void wake() noexcept;

    double fs = 48000.0;
    LayoutId layoutId = LayoutId::Third31;
    int numBands = 31, neighbour = 3;
    bool configured = false, active = false, enabled = false;
    DynamicSettings settings;
    std::array<double, kMaxBands> range {}, gain {}, level {}, aAttack {}, aEnv {};
    double aRelease = 0.0, aSlow = 0.0;

    // Detector bank (direct form II transposed), structure of arrays so the band loops vectorise.
    std::array<double, kMaxBands> b0 {}, b1 {}, b2 {}, a1 {}, a2 {}, s1 {}, s2 {}, env {}, slow {};
    std::array<bool, kMaxBands> primed {};
    // Audio band-passes (SVF), per lane, and the gain ramp K - 1.
    std::array<double, kMaxBands> c1 {}, c2 {}, c3 {}, m0 {}, m1 {}, m2 {}, kNow {}, kStep {}, kTarget {};
    std::array<bool, kMaxBands> wasRunning {};
    std::array<std::array<double, kMaxBands>, kLanes> as1 {}, as2 {};
    std::array<int, kMaxBands> running {};
    int numRunning = 0;
};

} // namespace zygote::eq::dsp
