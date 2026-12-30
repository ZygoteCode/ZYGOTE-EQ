#include "DSP/Legacy/LegacyImport.h"

#include "DSP/Bands/CurveFitter.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp::legacy
{
namespace
{
    constexpr double kFs = 48000.0;
    constexpr double kFullScaleSineDb = 3.0102999566398; // detector levels: 0 dB = full-scale sine since 0.7.0, mean square before
    constexpr double kKneeDb = 6.0;

    BandFilterSet solveGroup (const Settings& s, StereoMode placement, bool& any) noexcept
    {
        const auto& layout = bandLayout (s.layout);
        std::array<double, kMaxBands> sliders {};
        any = false;
        for (int b = 0; b < layout.numBands; ++b)
            if (s.placement[(std::size_t) b] == placement)
            {
                sliders[(std::size_t) b] = std::clamp (s.gains[(std::size_t) b], -18.0, 18.0) * std::clamp (s.scale, 0.0, 2.0);
                any = any || sliders[(std::size_t) b] != 0.0;
            }
        GraphicSolver solver;
        return solver.solve (s.layout, s.mode, sliders.data(), s.width, kFs);
    }
} // namespace

double faderCurveDb (const Settings& s, StereoMode placement, double f, double fs) noexcept
{
    bool any = false;
    const auto set = solveGroup (s, placement, any);
    return any ? GraphicSolver::responseDb (set, f, fs) : 0.0;
}

std::vector<BandSettings> importBands (const Settings& s)
{
    std::vector<BandSettings> out;
    auto base = [] {
        BandSettings b;
        b.used = b.on = true;
        return b;
    };

    // Pass filters: the same Butterworth filters, on the part of the signal the equalizer worked on.
    if (s.hpOn)
    {
        auto b = base();
        b.shape = BandShape::LowCut;
        b.frequency = s.hpFreq;
        b.q = 0.7071;
        b.slope = s.hpSlope;
        b.placement = s.stereo;
        out.push_back (b);
    }
    if (s.lpOn)
    {
        auto b = base();
        b.shape = BandShape::HighCut;
        b.frequency = s.lpFreq;
        b.q = 0.7071;
        b.slope = s.lpSlope;
        b.placement = s.stereo;
        out.push_back (b);
    }

    // Adaptive bands: a dynamic bell. A boost below a threshold is a static boost that goes away above it.
    for (const auto& a : s.adaptive)
    {
        if (! a.enabled || ! (a.rangeDb > 0.0))
            continue;
        auto b = base();
        const double knee = kKneeDb / std::clamp (a.sensitivity, 0.25, 4.0);
        b.frequency = a.frequency;
        b.q = a.q;
        b.placement = a.stereo;
        b.gainDb = a.boost ? a.rangeDb : 0.0;
        b.classic = true; // as 0.7.0 opened them
        b.rangeDb = -a.rangeDb;
        b.detection = a.relative ? BandDetection::Relative : BandDetection::Fixed;
        // The level where the old band was half way (its knee depended on the sensitivity) is where the new one is.
        double half = a.boost ? a.thresholdDb - 0.5 * knee : a.thresholdDb + 0.5 * knee;
        if (a.relative && ! a.focused)
            half *= 2.0; // the wide detector read about half the contrast
        const double t = half - 0.5 * kKneeDb;
        b.thresholdDb = a.relative ? std::clamp (t, -24.0, 24.0) : t + kFullScaleSineDb;
        b.attackMs = a.attackMs;
        b.releaseMs = a.releaseMs;
        b.sidechain = a.sidechain;
        out.push_back (b);
    }

    // Dynamic faders, largest ranges first.
    if (s.dynamicsOn)
    {
        const auto& layout = bandLayout (s.layout);
        std::vector<int> order;
        for (int b = 0; b < layout.numBands; ++b)
            if (std::abs (s.dynamicRange[(std::size_t) b]) > 0.05)
                order.push_back (b);
        std::sort (order.begin(), order.end(), [&] (int x, int y) {
            return std::abs (s.dynamicRange[(std::size_t) x]) > std::abs (s.dynamicRange[(std::size_t) y]);
        });
        for (int k : order)
        {
            if ((int) out.size() >= kNumBands - 8)
                break;
            auto b = base();
            b.frequency = layout.centreHz[(std::size_t) k];
            b.q = GraphicSolver::nominalQ (s.layout);
            b.placement = s.stereo;
            b.classic = true;
            b.rangeDb = s.dynamicRange[(std::size_t) k];
            b.detection = s.dynamicsDetection == 0 ? BandDetection::Relative : (s.dynamicsDetection == 2 ? BandDetection::Fixed : BandDetection::Auto);
            b.thresholdDb = s.dynamicsDetection == 2 ? s.dynamicsThresholdDb + kFullScaleSineDb : s.dynamicsThresholdDb;
            b.attackMs = s.dynamicsAttackMs;
            b.releaseMs = s.dynamicsReleaseMs;
            b.sidechain = s.dynamicsSidechain;
            out.push_back (b);
        }
    }

    // The fader curves, placement by placement.
    constexpr int points = 240;
    std::vector<double> hz ((std::size_t) points), db ((std::size_t) points), weight ((std::size_t) points, 1.0);
    for (int i = 0; i < points; ++i)
        hz[(std::size_t) i] = 16.0 * std::pow (21000.0 / 16.0, (double) i / (points - 1));
    for (int mode = 0; mode < kNumStereoModes; ++mode)
    {
        const auto placement = static_cast<StereoMode> (mode);
        bool any = false;
        const auto set = solveGroup (s, placement, any);
        const int room = kNumBands - (int) out.size();
        if (! any || room <= 0)
            continue;
        for (int i = 0; i < points; ++i)
            db[(std::size_t) i] = GraphicSolver::responseDb (set, hz[(std::size_t) i], kFs);
        CurveFitSettings fit;
        fit.maxBands = std::min (20, room);
        fit.toleranceDb = 0.1;
        fit.allowCuts = false; // the faders never cut
        fit.maxQ = 8.0;
        for (auto b : fitCurve (hz, db, weight, fit).bands)
        {
            b.placement = placement;
            out.push_back (b);
        }
    }
    if ((int) out.size() > kNumBands)
        out.resize ((std::size_t) kNumBands);
    return out;
}

} // namespace zygote::eq::dsp::legacy
