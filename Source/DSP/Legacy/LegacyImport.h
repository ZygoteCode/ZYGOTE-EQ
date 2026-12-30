#pragma once

#include "DSP/EqParameters.h"
#include "DSP/Legacy/GraphicSolver.h"

#include <array>
#include <vector>

namespace zygote::eq::dsp::legacy
{
/** ZYGOTE EQ up to 0.6.0 was a graphic equalizer: 10, 15 or 31 faders at fixed frequencies, two pass
    filters, four adaptive bands and dynamic faders. This is what a session or a preset of that time stores,
    and the only thing the old engine (BandLayout, GraphicSolver) is still used for. */
struct Settings
{
    struct Adaptive
    {
        bool enabled = false;
        double frequency = 1000.0, q = 4.0, thresholdDb = 3.0, rangeDb = 6.0;
        bool boost = false, relative = true, focused = false, sidechain = false;
        double attackMs = 5.0, releaseMs = 120.0, sensitivity = 1.0;
        StereoMode stereo = StereoMode::Stereo;
    };

    LayoutId layout = LayoutId::Third31;
    BandMode mode = BandMode::Precision;
    std::array<double, kMaxBands> gains {}; // dB, active layout
    double width = 1.0, scale = 1.0;
    bool hpOn = false, lpOn = false;
    double hpFreq = 30.0, lpFreq = 18000.0;
    int hpSlope = 12, lpSlope = 12;
    StereoMode stereo = StereoMode::Stereo;
    std::array<StereoMode, kMaxBands> placement {}; // already resolved (Global = stereo)
    std::array<Adaptive, 4> adaptive {};

    bool dynamicsOn = false;
    int dynamicsDetection = 1; // 0 relative, 1 temporal, 2 absolute
    double dynamicsThresholdDb = 3.0, dynamicsAttackMs = 10.0, dynamicsReleaseMs = 150.0;
    bool dynamicsSidechain = false;
    std::array<double, kMaxBands> dynamicRange {};
};

/** The static curve of the faders placed on one part of the signal, dB (what 0.6.0 played there). */
[[nodiscard]] double faderCurveDb (const Settings& s, StereoMode placement, double f, double fs) noexcept;

/** The same equalizer as free bands (docs/MATHEMATICAL_MODEL.md section 12): cuts one to one, the fader curve of
    each placement fitted with bells and shelves (0.1 dB where the bands allow it), adaptive bands and dynamic
    faders as dynamic bells with the equivalent thresholds. At most kNumBands bands, most important first. */
[[nodiscard]] std::vector<BandSettings> importBands (const Settings& s);

} // namespace zygote::eq::dsp::legacy
