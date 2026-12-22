#pragma once

#include "DSP/EqParameters.h"

#include <array>

namespace zygote::eq::dsp
{
/** Half-band low-pass as two parallel all-pass chains (polyphase IIR), for 2x up- and down-sampling with no
    latency. Coefficients from the closed-form elliptic design (Valenzuela & Constantinides, 1983): for a
    transition band t (fraction of the higher rate: pass band to 0.25 - t/2, stop band from 0.25 + t/2) and
    `count` all-pass sections. docs/MATHEMATICAL_MODEL.md section 15. */
struct HalfBandDesign
{
    static constexpr int kMaxCoefficients = 12;
    std::array<double, kMaxCoefficients> coef {};
    int count = 0;

    static HalfBandDesign make (int count, double transition) noexcept;
    /** Stop-band attenuation of an elliptic half-band of `count` sections for transition t (dB). */
    static double attenuationDb (int count, double transition) noexcept;
};

class HalfBandUp
{
public:
    void setDesign (const HalfBandDesign& d) noexcept { design = d; reset(); }
    void reset() noexcept { x.fill (0.0); y.fill (0.0); }
    /** One input sample at the low rate -> two output samples at the high rate. */
    void process (double in, double& out0, double& out1) noexcept;

private:
    HalfBandDesign design;
    std::array<double, HalfBandDesign::kMaxCoefficients> x {}, y {};
};

class HalfBandDown
{
public:
    void setDesign (const HalfBandDesign& d) noexcept { design = d; reset(); }
    void reset() noexcept { x.fill (0.0); y.fill (0.0); }
    /** Two input samples at the high rate (in0 first) -> one output sample at the low rate. */
    [[nodiscard]] double process (double in0, double in1) noexcept;

private:
    HalfBandDesign design;
    std::array<double, HalfBandDesign::kMaxCoefficients> x {}, y {};
};

/** The saturation stage of one or two channels. Each mode is a memoryless curve g with unity slope at zero,
    run at 176.4 kHz or more (4x at 44.1-48 kHz, 2x at 88.2-96 kHz, 1x above) between half-band filters (110 dB),
    so its harmonics do not fold back into the audible band:
        y = g (s d x) / (s d),    d = 10^(drive / 20),
    s placing 0 dBFS on the curve (Subtle 0.5, Warm 0.6, Tape 0.6). Small signals pass with unity gain
    whatever the drive; louder ones bend. Warm removes the DC its asymmetry makes (1 Hz high-pass); Tape
    shelves the highs up by 4 dB before the curve and exactly back after it.
    Mode and drive changes fade (20 ms) through the clean signal, so nothing clicks. */
class Saturator
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void set (CharacterMode mode, double driveDb) noexcept;
    /** True while the stage changes the signal (a mode other than Clean, or a fade). */
    [[nodiscard]] bool active() const noexcept { return mode != CharacterMode::Clean || mix > 0.0 || pending != mode; }
    /** Processes one frame of C (1 or 2) channels in place. */
    void process (double& l, double& r, int C) noexcept;
    [[nodiscard]] int oversampling() const noexcept { return factor; }

    /** The curve of a mode (u already scaled), exposed for tests and documentation. */
    [[nodiscard]] static double curve (CharacterMode m, double u) noexcept;
    [[nodiscard]] static double inputScale (CharacterMode m) noexcept;

private:
    static constexpr int kMaxStages = 3;
    struct Channel
    {
        std::array<HalfBandUp, kMaxStages> up;     // stage k: 2^k -> 2^(k+1) times the rate
        std::array<HalfBandDown, kMaxStages> down;
        double dcX = 0.0, dcY = 0.0;  // Warm: DC blocker
        double preX = 0.0, preY = 0.0, postX = 0.0, postY = 0.0; // Tape: emphasis shelves
    };
    [[nodiscard]] double shape (Channel& ch, double x) noexcept;
    [[nodiscard]] double oversampled (Channel& ch, int stage, double x) noexcept;
    void resetChannel (Channel& ch) noexcept;

    double fs = 48000.0;
    int factor = 4, stages = 2;
    CharacterMode mode = CharacterMode::Clean, pending = CharacterMode::Clean;
    double drive = 1.0, pendingDrive = 1.0, scale = 1.0, invScale = 1.0;
    double mix = 0.0, mixStep = 0.0, driveCoef = 0.0;
    double dcR = 0.0;
    double shelfB0 = 1.0, shelfB1 = 0.0, shelfA1 = 0.0; // pre-emphasis; the post filter is its inverse
    std::array<Channel, 2> channels;
};

} // namespace zygote::eq::dsp
