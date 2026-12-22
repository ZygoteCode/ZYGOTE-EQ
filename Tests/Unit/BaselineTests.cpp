// Bit-exact regression baselines of the DSP processor (Support/Baseline.h). Every scenario renders a
// deterministic stereo signal; the hash of the output must equal the one written from the released
// version, so no change can alter the sound of an existing setting unnoticed.

#include "DSP/EqProcessor.h"
#include "Support/Baseline.h"

#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <random>
#include <sstream>
#include <tuple>
#include <vector>

using namespace zygote::eq::dsp;
using zygote::eq::test::BaselineEntry;
using zygote::eq::test::BaselineFile;

namespace
{
struct Signal
{
    std::vector<float> l, r;
};

/** Pink noise (Kellet) on both channels with different seeds, plus a tone on each channel. */
Signal testSignal (double fs, double seconds)
{
    const int n = (int) (fs * seconds);
    Signal s;
    s.l.resize ((size_t) n);
    s.r.resize ((size_t) n);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::mt19937 rng (ch == 0 ? 101u : 202u);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        double b0 = 0, b1 = 0, b2 = 0;
        auto& v = ch == 0 ? s.l : s.r;
        const double tone = ch == 0 ? 997.0 : 3001.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = u (rng);
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            v[(size_t) i] = (float) (0.06 * (b0 + b1 + b2 + w * 0.1848) + 0.08 * std::sin (kTwoPi * tone * i / fs));
        }
    }
    return s;
}

void curve (EqParameters& p, LayoutId layout, int pattern)
{
    p.layout = layout;
    const auto& l = bandLayout (layout);
    auto& g = p.gains[(size_t) static_cast<int> (layout)];
    std::mt19937 rng (7u);
    std::uniform_real_distribution<double> u (-12.0, 12.0);
    for (int b = 0; b < l.numBands; ++b)
    {
        const double lf = std::log2 (l.centreHz[(size_t) b]);
        switch (pattern)
        {
            case 0: // vocal-style
                g[(size_t) b] = std::round (10.0 * (2.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (160.0)) / 0.5, 2.0))
                                                    - 3.5 * std::exp (-0.5 * std::pow ((lf - std::log2 (350.0)) / 0.45, 2.0))
                                                    + 4.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (3500.0)) / 0.6, 2.0))
                                                    + 3.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (12000.0)) / 0.5, 2.0))))
                                    / 10.0;
                break;
            case 1: // random +-12
                g[(size_t) b] = std::round (u (rng) * 10.0) / 10.0;
                break;
            default: // alternating +-6
                g[(size_t) b] = (b % 2 != 0) ? 6.0 : -6.0;
                break;
        }
    }
}

/** Renders the test signal in blocks; `during` may change the parameters before a block. */
BaselineEntry render (EqParameters p, double fs, double seconds, int block,
                      const std::function<void (EqProcessor&, EqParameters&, std::size_t sample)>& during = {},
                      const std::function<void (EqProcessor&)>& setup = {}, bool sidechain = false)
{
    auto s = testSignal (fs, seconds);
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, block, 2);
    if (setup)
        setup (eq);
    GraphicSolver service;
    std::vector<float> sc;
    if (sidechain)
    {
        sc.resize (s.l.size());
        for (size_t i = 0; i < sc.size(); ++i)
            sc[i] = (float) ((i / 12000) % 2 == 0 ? 0.3 * std::sin (kTwoPi * 2000.0 * (double) i / fs) : 0.0);
    }
    for (size_t at = 0; at < s.l.size(); at += (size_t) block)
    {
        if (during)
        {
            during (eq, p, at);
            eq.setParameters (p);
        }
        eq.serviceLinearPhase (eq.getParameters(), service);
        const int n = (int) std::min<size_t> ((size_t) block, s.l.size() - at);
        float* ch[2] = { s.l.data() + at, s.r.data() + at };
        if (sidechain)
        {
            const float* side[2] = { sc.data() + at, sc.data() + at };
            eq.process (ch, 2, n, side, 2);
        }
        else
            eq.process (ch, 2, n);
    }
    return zygote::eq::test::summarise (s.l, s.r);
}

struct Scenario
{
    std::string name;
    std::function<BaselineEntry()> run;
};

std::vector<Scenario> scenarios()
{
    std::vector<Scenario> list;
    auto add = [&list] (std::string name, std::function<BaselineEntry()> f) { list.push_back ({ std::move (name), std::move (f) }); };
    const char* modeNames[] = { "classic", "precision", "musical", "perceptual" };
    const char* layoutNames[] = { "10", "15", "31" };
    const char* patternNames[] = { "vocal", "random", "alternating" };

    // Band modes x layouts x curves, minimum phase, 48 kHz.
    for (int m = 0; m < 4; ++m)
        for (int l = 0; l < 3; ++l)
            for (int c = 0; c < 3; ++c)
                add (std::string ("min/") + layoutNames[l] + "/" + modeNames[m] + "/" + patternNames[c], [m, l, c] {
                    EqParameters p;
                    p.mode = static_cast<BandMode> (m);
                    curve (p, static_cast<LayoutId> (l), c);
                    return render (p, 48000.0, 1.0, 256);
                });
    // Stereo modes, pass filters, gains, scale and width.
    const char* stereoNames[] = { "stereo", "mid", "side", "left", "right" };
    for (int s = 1; s < 5; ++s)
        add (std::string ("min/31/precision/vocal/") + stereoNames[s], [s] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            p.stereo = static_cast<StereoMode> (s);
            return render (p, 48000.0, 1.0, 256);
        });
    for (int slope : { 6, 12, 24, 48 })
        add ("min/31/precision/vocal/passfilters-" + std::to_string (slope), [slope] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            p.hpOn = p.lpOn = true;
            p.hpFreq = 80.0;
            p.lpFreq = 12000.0;
            p.hpSlope = p.lpSlope = slope;
            return render (p, 48000.0, 1.0, 256);
        });
    add ("min/31/musical/vocal/width-scale-gains", [] {
        EqParameters p;
        p.mode = BandMode::Musical;
        curve (p, LayoutId::Third31, 0);
        p.width = 1.6;
        p.scale = 1.5;
        p.inputGainDb = -4.0;
        p.outputGainDb = 2.5;
        return render (p, 48000.0, 1.0, 256);
    });
    // Linear phase, every quality, and a stereo mode.
    const char* qualityNames[] = { "standard", "high", "max", "ultra", "low", "lower", "lowest" };
    static_assert (std::size (qualityNames) == (std::size_t) kNumLinearQualities);
    for (int q = 0; q < kNumLinearQualities; ++q)
        add (std::string ("lin/31/precision/vocal/") + qualityNames[q], [q] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            p.phase = PhaseMode::Linear;
            p.linearQuality = static_cast<LinearQuality> (q);
            return render (p, 48000.0, 1.2, 256);
        });
    add ("lin/31/precision/random/high/mid", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 1);
        p.phase = PhaseMode::Linear;
        p.stereo = StereoMode::Mid;
        return render (p, 48000.0, 1.0, 256);
    });
    // Natural phase (0.6.0): plain, mid/side and per-fader placement (2 x 2 responses).
    add ("nat/31/precision/vocal/high", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        p.phase = PhaseMode::Natural;
        return render (p, 48000.0, 1.0, 256);
    });
    add ("nat/31/precision/random/standard/side", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 1);
        p.phase = PhaseMode::Natural;
        p.linearQuality = LinearQuality::Standard;
        p.stereo = StereoMode::Side;
        return render (p, 48000.0, 1.0, 256);
    });
    add ("nat/31/precision/vocal/high/placed", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        p.phase = PhaseMode::Natural;
        auto& r = p.routes[(std::size_t) static_cast<int> (LayoutId::Third31)];
        r[10] = FaderRoute::Mid;
        r[22] = FaderRoute::Side;
        r[28] = FaderRoute::Left;
        return render (p, 48000.0, 1.0, 256);
    });
    add ("rate/96000/nat/high/vocal", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        p.phase = PhaseMode::Natural;
        return render (p, 96000.0, 0.6, 256);
    });
    // Character (0.6.0): every mode, a linear-phase case and a high sample rate.
    for (auto [name, mode, drive] : { std::tuple<const char*, CharacterMode, double> { "subtle/drive6", CharacterMode::Subtle, 6.0 },
                                      { "warm/drive9", CharacterMode::Warm, 9.0 }, { "tape/drive12", CharacterMode::Tape, 12.0 } })
        add (std::string ("character/") + name, [mode, drive] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            p.character = mode;
            p.driveDb = drive;
            p.inputGainDb = 6.0;
            return render (p, 48000.0, 1.0, 256);
        });
    add ("character/warm/linear/96000", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 1);
        p.phase = PhaseMode::Linear;
        p.character = CharacterMode::Warm;
        p.driveDb = 12.0;
        return render (p, 96000.0, 0.6, 256);
    });
    // Sample rates.
    for (double fs : { 44100.0, 96000.0, 192000.0 })
        add ("rate/" + std::to_string ((int) fs) + "/min/precision/vocal", [fs] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            return render (p, fs, 0.5, 256);
        });
    add ("rate/96000/lin/high/vocal", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        p.phase = PhaseMode::Linear;
        return render (p, 96000.0, 0.6, 256);
    });
    // Adaptive bands: detection modes, directions, routes, sidechain, listening.
    auto adaptive = [] (EqParameters& p) {
        auto& a = p.adaptive[0];
        a.enabled = true;
        a.frequency = 997.0;
        a.q = 4.0;
        a.thresholdDb = 2.0;
        a.rangeDb = 9.0;
        auto& b = p.adaptive[1];
        b.enabled = true;
        b.frequency = 3001.0;
        b.q = 2.0;
        b.relative = false;
        b.thresholdDb = -40.0;
        b.rangeDb = 6.0;
        auto& c = p.adaptive[2];
        c.enabled = true;
        c.frequency = 200.0;
        c.q = 1.0;
        c.boost = true;
        c.thresholdDb = -1.0;
        c.rangeDb = 4.0;
    };
    add ("adaptive/three-bands", [adaptive] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        adaptive (p);
        return render (p, 48000.0, 1.0, 256);
    });
    for (int s = 1; s < 5; ++s)
        add (std::string ("adaptive/route-") + stereoNames[s], [adaptive, s] {
            EqParameters p;
            adaptive (p);
            for (auto& a : p.adaptive)
                a.stereo = static_cast<StereoMode> (s);
            return render (p, 48000.0, 1.0, 256);
        });
    add ("adaptive/sidechain", [] {
        EqParameters p;
        auto& a = p.adaptive[0];
        a.enabled = true;
        a.frequency = 2000.0;
        a.relative = false;
        a.thresholdDb = -40.0;
        a.rangeDb = 9.0;
        a.sidechain = true;
        return render (p, 48000.0, 1.0, 256, {}, {}, true);
    });
    add ("adaptive/sidechain/lin", [] {
        EqParameters p;
        p.phase = PhaseMode::Linear;
        p.linearQuality = LinearQuality::Standard;
        auto& a = p.adaptive[0];
        a.enabled = true;
        a.frequency = 2000.0;
        a.relative = false;
        a.thresholdDb = -40.0;
        a.rangeDb = 9.0;
        a.sidechain = true;
        return render (p, 48000.0, 1.0, 256, {}, {}, true);
    });
    for (int mode = 0; mode < 2; ++mode)
        add (mode == 0 ? "adaptive/listen-detector" : "adaptive/listen-delta", [adaptive, mode] {
            EqParameters p;
            adaptive (p);
            return render (p, 48000.0, 1.0, 256, {}, [mode] (EqProcessor& eq) { eq.setAdaptiveListen (0, mode == 1); });
        });
    add ("audition/bandpass", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        return render (p, 48000.0, 1.0, 256, {}, [] (EqProcessor& eq) { eq.setAudition (true, 1500.0, 3.0); });
    });
    // Gain compensation.
    for (int gc = 1; gc < 3; ++gc)
        for (int k = 0; k < 2; ++k)
            add (std::string ("gaincomp/") + (gc == 1 ? "curve" : "program") + (k == 1 ? "-k" : "-rms"), [gc, k] {
                EqParameters p;
                curve (p, LayoutId::Third31, 1);
                p.gainComp = static_cast<GainCompMode> (gc);
                p.gainCompLoudness = k == 1;
                return render (p, 48000.0, 1.5, 256);
            });
    // Automation: gain ramps, a layout change, a structural change, a phase switch and bypass.
    add ("automation/sliders-and-gains", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        return render (p, 48000.0, 1.5, 256, [] (EqProcessor&, EqParameters& q, std::size_t at) {
            const double t = (double) at / 48000.0;
            q.gains[2][17] = 9.0 * std::sin (6.0 * t);
            q.outputGainDb = -3.0 * t;
            q.width = 1.0 + 0.5 * std::sin (3.0 * t);
        });
    });
    add ("automation/layout-and-stereo", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        curve (p, LayoutId::Octave10, 1);
        return render (p, 48000.0, 1.5, 256, [] (EqProcessor&, EqParameters& q, std::size_t at) {
            q.layout = at >= 24064 ? LayoutId::Octave10 : LayoutId::Third31;
            q.stereo = at >= 48128 ? StereoMode::Side : StereoMode::Stereo;
            q.hpOn = at >= 36096;
        });
    });
    add ("automation/phase-switch", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        p.linearQuality = LinearQuality::Standard;
        return render (p, 48000.0, 2.0, 256, [] (EqProcessor&, EqParameters& q, std::size_t at) {
            q.phase = (at >= 24064 && at < 72192) ? PhaseMode::Linear : PhaseMode::Minimum;
        });
    });
    add ("automation/bypass", [] {
        EqParameters p;
        curve (p, LayoutId::Third31, 0);
        return render (p, 48000.0, 1.0, 256, [] (EqProcessor&, EqParameters& q, std::size_t at) {
            q.bypass = at >= 12032 && at < 36096;
        });
    });
    // Block sizes: identical output to the 256 blocks by design (block independence).
    for (int block : { 64, 1000 })
        add ("blocks/" + std::to_string (block) + "/vocal", [block] {
            EqParameters p;
            curve (p, LayoutId::Third31, 0);
            return render (p, 48000.0, 1.0, block);
        });
    return list;
}
} // namespace

TEST_CASE ("Bit-exact baselines: every scenario renders exactly as the released version", "[baseline]")
{
    BaselineFile file ("dsp_baseline.txt");
    int compared = 0, fresh = 0;
    for (const auto& s : scenarios())
    {
        const auto got = s.run();
        if (file.writing())
        {
            file.record (s.name, got);
            continue;
        }
        BaselineEntry want;
        if (! file.expected (s.name, want))
        {
            ++fresh; // a scenario added after the baseline was written
            continue;
        }
        INFO ("scenario " << s.name << ": rms " << got.rmsDb << " dB (baseline " << want.rmsDb << "), peak " << got.peak
                          << " (baseline " << want.peak << ")");
        if (BaselineFile::comparable())
        {
            CHECK (got.hash == want.hash);
            ++compared;
        }
    }
    UNSCOPED_INFO ("compared " << compared << " scenarios, " << fresh << " without a baseline");
    if (! file.writing() && BaselineFile::comparable())
        CHECK (compared > 50);
}
