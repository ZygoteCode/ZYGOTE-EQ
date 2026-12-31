// Bit-exact regression baselines of the DSP processor (Support/Baseline.h). Every scenario renders a
// deterministic stereo signal; the hash of the output must equal the one written from the released
// version, so no change can alter the sound of an existing setting unnoticed.

#include "DSP/EqProcessor.h"
#include "Support/Baseline.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <random>
#include <vector>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;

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

/** Renders a setting, changed on the way by `automate` (called before every block), over a deterministic signal. */
BaselineEntry render (EqParameters p, double fs, double seconds, int block, const std::function<void (EqParameters&, int)>& automate = {}, int channels = 2)
{
    auto s = testSignal (fs, seconds);
    const auto key = s.r; // sidechain: the other channel's material
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (fs, block, channels);
    const int n = (int) s.l.size();
    for (int at = 0; at < n; at += block)
    {
        if (automate)
            automate (p, at);
        eq.setParameters (p);
        eq.serviceLinearPhase (p);
        const int count = std::min (block, n - at);
        float* ch[2] = { s.l.data() + at, s.r.data() + at };
        const float* sc[2] = { key.data() + at, key.data() + at };
        eq.process (ch, channels, count, sc, 2);
    }
    return summarise (s.l, s.r);
}

struct Scenario
{
    std::string name;
    std::function<BaselineEntry()> run;
};

std::vector<Scenario> scenarios()
{
    std::vector<Scenario> list;
    auto add = [&] (const std::string& name, std::function<BaselineEntry()> f) { list.push_back ({ name, std::move (f) }); };
    for (auto shape : kAllShapes)
        for (int slope : { 6, 12, 24, 48, 96 })
            add ("shape/" + std::string (bandShapeName (shape)) + "/" + std::to_string (slope), [=] {
                return render (setting ({ band (shape, 1500.0, 7.0, 1.3, slope) }), 48000.0, 0.3, 256);
            });
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        add ("rate/" + std::to_string ((int) fs), [=] { return render (vocalSetting(), fs, 0.5, 256); });
    for (int model = 0; model < kNumGainModels; ++model)
        add ("model/" + std::string (gainModelName (static_cast<GainModel> (model))), [=] {
            auto p = vocalSetting();
            p.model = static_cast<GainModel> (model);
            p.scale = 1.3;
            return render (p, 48000.0, 0.5, 256);
        });
    for (int placement = 0; placement < kNumStereoModes; ++placement)
        for (auto phase : { PhaseMode::Minimum, PhaseMode::Linear, PhaseMode::Natural })
            add ("placement/" + std::string (stereoModeName (static_cast<StereoMode> (placement))) + "/" + phaseModeName (phase), [=] {
                auto p = vocalSetting();
                p.phase = phase;
                p.linearQuality = LinearQuality::Low;
                p.bands[1].placement = p.bands[3].placement = static_cast<StereoMode> (placement);
                return render (p, 48000.0, 0.5, 256);
            });
    for (int q = 0; q < kNumLinearQualities; ++q)
        add ("quality/" + std::to_string (q), [=] {
            auto p = vocalSetting();
            p.phase = PhaseMode::Linear;
            p.linearQuality = static_cast<LinearQuality> (q);
            return render (p, 48000.0, 0.8, 256);
        });
    for (int detection = 0; detection < kNumBandDetections; ++detection)
        for (auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::FlatTilt })
            add ("dynamic/" + std::to_string (detection) + "/" + bandShapeName (shape), [=] {
                auto p = vocalSetting();
                p.bands[6] = band (shape, 1200.0, 2.0, 1.5);
                p.bands[6].classic = true;
                p.bands[6].rangeDb = -9.0;
                p.bands[6].detection = static_cast<BandDetection> (detection);
                p.bands[6].thresholdDb = detection == 1 ? 1.0 : -35.0;
                p.bands[6].sidechain = shape == BandShape::HighShelf;
                return render (p, 48000.0, 1.0, 256);
            });
    for (int mode = 1; mode < kNumCharacterModes; ++mode)
        add ("character/" + std::to_string (mode), [=] {
            auto p = vocalSetting();
            p.character = static_cast<CharacterMode> (mode);
            p.driveDb = 9.0;
            return render (p, 48000.0, 0.5, 256);
        });
    for (int gc = 1; gc < kNumGainCompModes; ++gc)
        add ("gaincomp/" + std::to_string (gc), [=] {
            auto p = vocalSetting();
            p.gainComp = static_cast<GainCompMode> (gc);
            return render (p, 48000.0, 1.0, 256);
        });
    add ("move/drag", [] {
        return render (vocalSetting(), 48000.0, 1.0, 256, [] (EqParameters& p, int at) {
            p.bands[3].frequency = 1000.0 * std::exp2 (2.0 * std::sin (at / 9000.0));
            p.bands[3].gainDb = 9.0 * std::cos (at / 7000.0);
            p.bands[3].q = std::exp2 (std::sin (at / 5000.0));
        });
    });
    add ("move/structure", [] {
        return render (vocalSetting(), 48000.0, 1.0, 256, [] (EqParameters& p, int at) {
            p.bands[3].shape = static_cast<BandShape> ((at / 6144) % kNumBandShapes);
            p.bands[2].used = (at / 9984) % 2 == 0;
            p.bands[1].slope = 12 * (1 + (at / 7936) % 5);
        });
    });
    add ("move/phase", [] {
        return render (vocalSetting(), 48000.0, 1.0, 256, [] (EqParameters& p, int at) {
            p.linearQuality = LinearQuality::Lowest;
            p.phase = at < 12288 ? PhaseMode::Minimum : (at < 30720 ? PhaseMode::Linear : PhaseMode::Natural);
        });
    });
    add ("move/bypass", [] {
        return render (vocalSetting(), 48000.0, 0.6, 256, [] (EqParameters& p, int at) { p.bypass = at >= 12032 && at < 20000; });
    });
    add ("mono", [] { return render (vocalSetting(), 48000.0, 0.5, 256, {}, 1); });
    std::mt19937 rng (2027);
    for (int i = 0; i < 12; ++i)
    {
        const auto p = randomSetting (rng, 4 + 2 * i, true);
        add ("random/" + std::to_string (i), [p] { return render (p, 48000.0, 0.4, 256); });
    }

    // The dynamics of 0.8.0: every kind of threshold, trigger, time and width, in every phase mode.
    const auto moving = [] (BandShape shape, BandDetection detection) {
        auto b = band (shape, 1200.0, 2.0, 1.5);
        b.rangeDb = -9.0;
        b.detection = detection;
        b.thresholdDb = detection == BandDetection::Relative ? 1.0 : -35.0;
        return b;
    };
    const auto add2 = [&add] (const std::string& name, const BandSettings& b, PhaseMode phase = PhaseMode::Minimum, double fs = 48000.0) {
        add (name, [=] {
            auto p = vocalSetting();
            p.phase = phase;
            p.linearQuality = LinearQuality::Low;
            p.bands[6] = b;
            return render (p, fs, 1.0, 256);
        });
    };
    for (int detection = 0; detection < kNumBandDetections; ++detection)
        for (auto shape : { BandShape::Bell, BandShape::LowShelf, BandShape::HighShelf, BandShape::FlatTilt })
            add2 ("dynamic2/" + std::to_string (detection) + "/" + bandShapeName (shape), moving (shape, static_cast<BandDetection> (detection)));
    for (double fs : { 44100.0, 96000.0, 192000.0 })
        add2 ("dynamic2/rate/" + std::to_string ((int) fs), moving (BandShape::Bell, BandDetection::Auto), PhaseMode::Minimum, fs);
    for (auto phase : { PhaseMode::Natural, PhaseMode::Linear })
        add2 (std::string ("dynamic2/ahead/") + phaseModeName (phase), moving (BandShape::Bell, BandDetection::Fixed), phase);
    {
        auto b = moving (BandShape::Bell, BandDetection::Auto);
        b.offsetDb = -3.0;
        b.steepness = 0.5;
        b.speed = 2.0;
        add2 ("dynamic2/offset", b);
        b = moving (BandShape::Bell, BandDetection::Fixed);
        b.autoTime = false;
        b.attackMs = 3.0;
        b.releaseMs = 40.0;
        add2 ("dynamic2/times", b);
        b = moving (BandShape::Bell, BandDetection::Fixed);
        b.freeDetection = true;
        b.detectLowHz = 2500.0;
        b.detectHighHz = 6000.0;
        add2 ("dynamic2/free", b);
        b = moving (BandShape::Bell, BandDetection::Fixed);
        b.sidechain = true;
        b.placement = StereoMode::Side;
        add2 ("dynamic2/sidechain", b);
        b.rangeDb = 6.0;
        b.placement = StereoMode::Mid;
        add2 ("dynamic2/up", b);
    }
    for (int width = 1; width < kNumBandSpectrals; ++width)
        for (int detection = 0; detection < kNumBandDetections; ++detection)
        {
            auto b = moving (BandShape::Bell, static_cast<BandDetection> (detection));
            b.q = 0.5;
            b.thresholdDb = detection == 1 ? 4.0 : -45.0;
            b.spectral = static_cast<BandSpectral> (width);
            add2 ("spectral/" + std::to_string (width) + "/" + std::to_string (detection), b);
            if (width == 2)
                add2 ("spectral/ahead/" + std::to_string (detection), b, PhaseMode::Linear);
            if (detection == 0)
            {
                b.placement = StereoMode::Side;
                b.shape = BandShape::HighShelf;
                add2 ("spectral/side/" + std::to_string (width), b, PhaseMode::Minimum, 96000.0);
            }
        }
    add ("move/dynamic2", [moving] {
        auto p = vocalSetting();
        p.bands[6] = moving (BandShape::Bell, BandDetection::Fixed);
        p.bands[7] = moving (BandShape::Bell, BandDetection::Auto);
        p.bands[7].spectral = BandSpectral::Medium;
        p.bands[7].q = 0.4;
        return render (p, 48000.0, 1.0, 256, [] (EqParameters& q, int at) {
            q.bands[6].frequency = 1000.0 * std::exp2 (2.0 * std::sin (at / 9000.0));
            q.bands[6].rangeDb = -9.0 * std::cos (at / 7000.0);
            q.bands[7].frequency = 3000.0 * std::exp2 (std::sin (at / 6000.0));
            q.bands[7].spectral = static_cast<BandSpectral> ((at / 12000) % kNumBandSpectrals);
        });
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
        CHECK (compared == (int) scenarios().size());
}
