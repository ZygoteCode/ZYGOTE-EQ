#include "DSP/EqProcessor.h"
#include "DSP/Filters/BiquadDesign.h"
#include "DSP/ZPBA/EqDesign.h"
#include "PluginProcessor/PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <random>
#include <set>

using namespace zygote::eq;
using Catch::Approx;

namespace
{
struct TempPresetFolder
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zygote_eq_preset_tests_" + juce::String (juce::Random::getSystemRandom().nextInt()));
    TempPresetFolder() { presets::PresetManager::setRootDirectoryOverride (dir); }
    ~TempPresetFolder()
    {
        presets::PresetManager::setRootDirectoryOverride ({});
        dir.deleteRecursively();
    }
};

/** Level change of a design on a pink spectrum (equal power per octave), 20 Hz - 20 kHz, dB. */
double pinkLevelChangeDb (const dsp::EqDesign& d, double fs)
{
    double num = 0.0, den = 0.0;
    for (double f = 20.0; f < std::min (20000.0, 0.49 * fs); f *= std::exp2 (1.0 / 24.0))
    {
        num += std::pow (10.0, d.magnitudeDb (f, fs) / 10.0);
        den += 1.0;
    }
    return 10.0 * std::log10 (num / den);
}
} // namespace

TEST_CASE ("User presets: save, reload, rename, duplicate, delete", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder folder;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto& pm = proc.getPresetManager();
    s.getParameter ("g31_05")->setValueNotifyingHost (s.getParameter ("g31_05")->convertTo0to1 (6.5f));
    s.getParameter ("mode")->setValueNotifyingHost (s.getParameter ("mode")->convertTo0to1 (2.0f));
    REQUIRE (pm.saveUser ("My Curve", "User", "test").wasOk());

    s.getParameter ("g31_05")->setValueNotifyingHost (s.getParameter ("g31_05")->convertTo0to1 (0.0f));
    s.getParameter ("mode")->setValueNotifyingHost (s.getParameter ("mode")->convertTo0to1 (1.0f));
    int index = -1;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
        if (pm.getPresets()[(size_t) i].name == "My Curve")
            index = i;
    REQUIRE (index >= 0);
    REQUIRE (pm.load (index));
    CHECK (s.getRawParameterValue ("g31_05")->load() == Approx (6.5f).margin (1.0e-3));
    CHECK (s.getRawParameterValue ("mode")->load() == 2.0f);
    CHECK (pm.getCurrentName() == "My Curve");

    REQUIRE (pm.renameUser (index, "Renamed").wasOk());
    CHECK (pm.getCurrentName() == "Renamed");
    int renamed = -1;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
        if (pm.getPresets()[(size_t) i].name == "Renamed")
            renamed = i;
    REQUIRE (renamed >= 0);
    REQUIRE (pm.duplicate (renamed).wasOk());
    const auto before = pm.getPresets().size();
    REQUIRE (pm.deleteUser (renamed).wasOk());
    CHECK (pm.getPresets().size() == before - 1);
}

TEST_CASE ("Preset JSON: missing parameters take defaults, invalid files are rejected", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder folder;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto& pm = proc.getPresetManager();
    s.getParameter ("g31_07")->setValueNotifyingHost (s.getParameter ("g31_07")->convertTo0to1 (4.0f));
    const juce::String json = R"({"schema":"zygote-eq-preset","schemaVersion":1,"name":"Partial","category":"Test",
        "parameters":{"layout":"10 Bands","g10_03":-3.5,"hpOn":true,"unknownKey":5}})";
    REQUIRE (pm.applyJson (json, {}).wasOk());
    CHECK (s.getRawParameterValue ("layout")->load() == 0.0f);
    CHECK (s.getRawParameterValue ("g10_03")->load() == Approx (-3.5f).margin (1.0e-3));
    CHECK (s.getRawParameterValue ("g31_07")->load() == 0.0f); // missing -> default
    CHECK (s.getRawParameterValue ("hpOn")->load() == 1.0f);

    CHECK (pm.applyJson ("{not json", {}).failed());
    CHECK (pm.applyJson (R"({"schema":"zygote-comp-preset","schemaVersion":1,"name":"x","parameters":{}})", {}).failed());
    CHECK (pm.applyJson (R"({"schema":"zygote-eq-preset","schemaVersion":99,"name":"x","parameters":{}})", {}).failed());
}

TEST_CASE ("Every factory preset is complete, valid and verified through the DSP", "[presets][factory]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder folder;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto& pm = proc.getPresetManager();
    std::set<juce::String> known;
    for (auto* p : proc.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            known.insert (r->getParameterID());

    const juce::StringArray categories { "Vocal", "Singing", "Podcast & Broadcast", "Instruments", "Mixing", "Mastering", "Creative", "Technical" };
    std::set<juce::String> names;
    params::ParameterReader reader (s);
    dsp::GraphicSolver solver;
    int factoryCount = 0;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
    {
        const auto& info = pm.getPresets()[(size_t) i];
        if (! info.factory)
            continue;
        ++factoryCount;
        INFO ("preset " << info.category << " / " << info.name);
        CHECK (names.insert (info.name).second);
        CHECK (categories.contains (info.category));
        CHECK (info.description.length() > 20);
        CHECK (info.useCase.isNotEmpty());
        CHECK (info.sourceType.isNotEmpty());
        CHECK (info.expectedResult.isNotEmpty());

        presets::PresetInfo parsed;
        juce::var values;
        REQUIRE (presets::PresetManager::parse (info.json, parsed, values).wasOk());
        for (const auto& prop : values.getDynamicObject()->getProperties())
            CHECK (known.count (prop.name.toString()) == 1);

        REQUIRE (pm.load (i));
        const auto p = reader.read();
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            const auto d = dsp::makeDesign (p, fs, solver);
            for (int b = 0; b < d.bands.numBands; ++b)
                REQUIRE (d.bandSections[(size_t) b].isStable (0.0));
            if (p.mode == dsp::BandMode::Precision)
            {
                CHECK_FALSE (d.bands.clamped);
                CHECK (d.bands.maxCentreErrorDb < 0.05);
            }
            double peak = -100.0;
            for (double f = 20.0; f < 20000.0; f *= 1.02)
                peak = std::max (peak, d.magnitudeDb (f, fs));
            CHECK (peak <= 18.0);
            // Broadband level change on a pink spectrum stays moderate unless the preset warns about it.
            if (! info.warnings.containsIgnoreCase ("level"))
                CHECK (std::abs (pinkLevelChangeDb (d, fs)) <= 6.0);
        }
    }
    UNSCOPED_INFO ("factory presets: " << factoryCount);
    CHECK (factoryCount >= 150); // the product specification asks for at least 150
}

TEST_CASE ("Presets never change the session settings (bypass, phase mode, gain compensation)", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder folder;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto set = [&s] (const char* id, float v) {
        auto* p = s.getParameter (id);
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    set ("phase", 1.0f);
    set ("linQuality", 2.0f);
    set ("gainComp", 2.0f);
    set ("gainCompWeight", 0.0f);
    set ("a2_on", 1.0f);
    auto& pm = proc.getPresetManager();
    REQUIRE (! pm.getPresets().empty());
    REQUIRE (pm.load (0));
    CHECK (s.getRawParameterValue ("phase")->load() == 1.0f);
    CHECK (s.getRawParameterValue ("linQuality")->load() == 2.0f);
    CHECK (s.getRawParameterValue ("gainComp")->load() == 2.0f);
    CHECK (s.getRawParameterValue ("gainCompWeight")->load() == 0.0f);
    CHECK (s.getRawParameterValue ("a2_on")->load() == 0.0f); // adaptive bands belong to the curve: reset to default
}

namespace
{
/** Mean adaptive gain of band k (dB) over the last second of a 4-second run of `signal` through a
    processor with only band k of `p` enabled; `sidechain` (optional) feeds the sidechain input. */
double adaptiveGainOn (dsp::EqParameters p, int k, const std::vector<float>& signal, const std::vector<float>* sidechain,
                       bool antiphase = false)
{
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
        p.adaptive[(size_t) b].enabled = b == k;
    for (auto& set : p.gains)
        set.fill (0.0); // the adaptive band alone
    p.hpOn = p.lpOn = false;
    dsp::EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (48000.0, 480, 2);
    std::vector<float> l = signal, r = signal;
    if (antiphase) // a pure side signal, for bands on the side route
        for (auto& v : r)
            v = -v;
    double sum = 0.0;
    int count = 0;
    for (size_t s = 0; s < l.size(); s += 480)
    {
        float* ch[2] = { l.data() + s, r.data() + s };
        if (sidechain != nullptr)
        {
            const float* sc[2] = { sidechain->data() + s, sidechain->data() + s };
            eq.process (ch, 2, 480, sc, 2);
        }
        else
            eq.process (ch, 2, 480);
        if (s >= l.size() * 3 / 4)
        {
            sum += eq.getBlockTelemetry().adaptiveGainDb[(size_t) k];
            ++count;
        }
    }
    return sum / count;
}

/** Pink noise at a low level (band levels well below -40 dBFS) plus a sine at f with amplitude a. */
std::vector<float> toneOnQuietPink (double f, double amplitude, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<float> v (48000 * 4);
    double b0 = 0, b1 = 0, b2 = 0;
    for (size_t n = 0; n < v.size(); ++n)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        v[n] = (float) (0.002 * (b0 + b1 + b2 + w * 0.1848) + amplitude * std::sin (dsp::kTwoPi * f * (double) n / 48000.0));
    }
    return v;
}

std::vector<float> pinkThrough (const dsp::BiquadCoefficients& colour, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    dsp::Biquad f;
    f.setCoefficients (colour);
    std::vector<float> v (48000 * 4);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = (float) f.process (0.05 * (b0 + b1 + b2 + w * 0.1848));
    }
    return v;
}
} // namespace

TEST_CASE ("Adaptive factory presets act on their target and stay neutral on neutral material", "[presets][factory][adaptive]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder folder;
    ZygoteEqProcessor proc;
    auto& pm = proc.getPresetManager();
    params::ParameterReader reader (proc.getValueTreeState());
    const auto neutral = pinkThrough (dsp::BiquadCoefficients::identity(), 5u);
    int adaptivePresets = 0;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
    {
        if (! pm.getPresets()[(size_t) i].factory)
            continue;
        REQUIRE (pm.load (i));
        const auto p = reader.read();
        bool any = false;
        for (int k = 0; k < dsp::kNumAdaptiveBands; ++k)
        {
            const auto& a = p.adaptive[(size_t) k];
            if (! a.enabled)
                continue;
            any = true;
            INFO ("preset " << pm.getPresets()[(size_t) i].name << ", band " << k + 1 << " at " << a.frequency << " Hz");
            if (a.sidechain)
            {
                // Without a sidechain the band never acts; a loud tone at its frequency in the sidechain triggers it.
                CHECK (adaptiveGainOn (p, k, neutral, nullptr) == 0.0);
                std::vector<float> tone (neutral.size());
                for (size_t n = 0; n < tone.size(); ++n)
                    tone[n] = (float) (0.5 * std::sin (dsp::kTwoPi * a.frequency * (double) n / 48000.0));
                CHECK (adaptiveGainOn (p, k, neutral, &tone) < -0.5 * a.rangeDb);
                continue;
            }
            const bool side = a.stereo == dsp::StereoMode::Side;
            if (! a.relative)
            {
                // Absolute: a tone at the band frequency (|BP(f0)| = 1, band level = a^2 / 2) 9 dB beyond the
                // threshold triggers the band; 12 dB on the other side it stays at 0 dB.
                auto amplitudeFor = [] (double levelDb) { return std::sqrt (2.0 * std::pow (10.0, levelDb / 10.0)); };
                const double sign = a.boost ? -1.0 : 1.0;
                const double onTarget = adaptiveGainOn (p, k, toneOnQuietPink (a.frequency, amplitudeFor (a.thresholdDb + 9.0 * sign), 7u),
                                                        nullptr, side);
                const double onNeutral = adaptiveGainOn (p, k, toneOnQuietPink (a.frequency, amplitudeFor (a.thresholdDb - 12.0 * sign), 8u),
                                                         nullptr, side);
                UNSCOPED_INFO ("absolute: beyond the threshold " << onTarget << " dB, below it " << onNeutral << " dB");
                CHECK (std::abs (onTarget) > 0.5 * a.rangeDb);
                CHECK (std::abs (onNeutral) < 0.05 * a.rangeDb);
                continue;
            }
            const double onNeutral = adaptiveGainOn (p, k, neutral, nullptr, side);
            // Relative: a resonance (cut bands) or a hole (boost bands) of 12 dB with the band's Q.
            const auto colour = dsp::design::peakingMatched (a.frequency, a.q, a.boost ? -12.0 : 12.0, 48000.0);
            const double onTarget = adaptiveGainOn (p, k, pinkThrough (colour, 6u), nullptr, side);
            UNSCOPED_INFO ("relative: on pink noise " << onNeutral << " dB, on the target " << onTarget << " dB");
            if (a.boost)
            {
                CHECK (onTarget > 0.4 * a.rangeDb);
                CHECK (onNeutral < 0.15 * a.rangeDb);
            }
            else
            {
                CHECK (onTarget < -0.4 * a.rangeDb);
                CHECK (onNeutral > -0.15 * a.rangeDb);
            }
        }        adaptivePresets += any ? 1 : 0;
    }
    UNSCOPED_INFO ("factory presets with adaptive bands: " << adaptivePresets);
    CHECK (adaptivePresets >= 20);
}
