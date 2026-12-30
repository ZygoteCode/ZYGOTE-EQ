#include "Support/PluginTestTools.h"

#include "DSP/Filters/BiquadDesign.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <random>
#include <set>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandDetection;
using dsp::BandShape;
using dsp::StereoMode;

namespace
{
/** Level change of a design on a pink spectrum (equal power per octave), 20 Hz - 20 kHz, dB. */
double pinkLevelChangeDb (const dsp::EqDesign& d, double fs)
{
    double num = 0.0, den = 0.0;
    for (double f = 20.0; f < std::min (20000.0, 0.49 * fs); f *= std::exp2 (1.0 / 24.0))
    {
        num += std::pow (10.0, d.magnitudeDb (f) / 10.0);
        den += 1.0;
    }
    return 10.0 * std::log10 (num / den);
}

int indexOf (presets::PresetManager& pm, const juce::String& name)
{
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
        if (pm.getPresets()[(std::size_t) i].name == name)
            return i;
    return -1;
}
} // namespace

TEST_CASE ("User presets: save, reload, rename, duplicate, delete", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto& m = proc.getBandModel();
    auto& pm = proc.getPresetManager();
    auto b = band (BandShape::Bell, 432.1, -6.5, 2.25, 24, StereoMode::Mid);
    b.rangeDb = 4.0;
    b.detection = BandDetection::Relative;
    b.thresholdDb = 7.0;
    m.add (b);
    m.add (band (BandShape::HighCut, 15000.0, 0.0, 0.7071, 48));
    setParam (proc, params::id::scale, 0.8);
    REQUIRE (pm.saveUser ("My Curve", "User", "test").wasOk());

    m.replaceAll ({ band (BandShape::Bell, 100.0, 1.0) });
    setParam (proc, params::id::scale, 1.0);
    REQUIRE (pm.load (indexOf (pm, "My Curve")));
    CHECK (m.numUsed() == 2);
    CHECK (m.get (0).frequency == Approx (432.1).epsilon (1.0e-4));
    CHECK (m.get (0).gainDb == Approx (-6.5).margin (1.0e-3));
    CHECK (m.get (0).q == Approx (2.25).epsilon (1.0e-3));
    CHECK (m.get (0).slope == 24);
    CHECK (m.get (0).placement == StereoMode::Mid);
    CHECK (m.get (0).rangeDb == Approx (4.0).margin (1.0e-3));
    CHECK (m.get (0).detection == BandDetection::Relative);
    CHECK (m.get (0).thresholdDb == Approx (7.0).margin (1.0e-3));
    CHECK (m.get (1).shape == BandShape::HighCut);
    CHECK (m.get (1).slope == 48);
    CHECK (getParam (proc, params::id::scale) == Approx (0.8));
    CHECK (pm.getCurrentName() == "My Curve");

    REQUIRE (pm.renameUser (indexOf (pm, "My Curve"), "Renamed").wasOk());
    CHECK (pm.getCurrentName() == "Renamed");
    REQUIRE (indexOf (pm, "Renamed") >= 0);
    REQUIRE (pm.duplicate (indexOf (pm, "Renamed")).wasOk());
    const auto before = pm.getPresets().size();
    REQUIRE (pm.deleteUser (indexOf (pm, "Renamed")).wasOk());
    CHECK (pm.getPresets().size() == before - 1);
}

TEST_CASE ("Preset files: missing fields take their usual values, invalid files are refused", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto& m = proc.getBandModel();
    auto& pm = proc.getPresetManager();
    m.add (band (BandShape::Notch, 50.0));
    const juce::String json = R"({ "schema": "zygote-eq-preset", "schemaVersion": 2, "name": "Partial", "category": "Test",
        "bands": [ { "frequency": 800, "gain": -3.5 }, { "shape": "High Shelf", "frequency": 99999, "gain": 99, "unknown": 5 }, { "shape": "Low Cut", "frequency": 45, "slope": 18 } ],
        "parameters": { "outputGain": -2.0, "unknownKey": 5 } })";
    REQUIRE (pm.applyJson (json, {}).wasOk());
    CHECK (m.numUsed() == 3);
    CHECK (m.get (0).shape == BandShape::Bell);
    CHECK (m.get (0).q == Approx (1.0).epsilon (1.0e-3));
    CHECK (m.get (0).on);
    CHECK (m.get (1).frequency == Approx (dsp::kMaxBandHz).epsilon (1.0e-3)); // limited
    CHECK (m.get (1).gainDb == Approx (dsp::kMaxBandGainDb));
    CHECK (m.get (2).slope == 18);
    CHECK (getParam (proc, params::id::outputGain) == Approx (-2.0));

    CHECK (pm.applyJson ("{not json", {}).failed());
    CHECK (pm.applyJson (R"({"schema":"zygote-comp-preset","schemaVersion":1,"name":"x","parameters":{}})", {}).failed());
    CHECK (pm.applyJson (R"({"schema":"zygote-eq-preset","schemaVersion":99,"name":"x","bands":[]})", {}).failed());
    CHECK (m.numUsed() == 3); // nothing changed
}

TEST_CASE ("Dynamic bands in presets: every new field comes back; without the key they are those of 0.7.0", "[presets]")
{
    auto b = band (BandShape::Bell, 6500.0, 0.5, 2.0);
    b.rangeDb = -6.0;
    b.autoTime = GENERATE (true, false);
    b.speed = 2.0;
    b.steepness = 0.5;
    b.offsetDb = -1.5;
    b.freeDetection = true;
    b.detectLowHz = 5000.0;
    b.detectHighHz = 9000.0;
    b.spectral = dsp::BandSpectral::Medium;
    b.attackMs = 3.0;
    b.releaseMs = 77.0;
    auto c = presets::PresetManager::bandFromJson (presets::PresetManager::bandToJson (b));
    CHECK (c.autoTime == b.autoTime);
    CHECK (c.attackMs == Approx (3.0));
    CHECK (c.releaseMs == Approx (77.0));
    CHECK (c.steepness == Approx (0.5));
    CHECK (c.offsetDb == Approx (-1.5));
    CHECK (c.freeDetection);
    CHECK (c.detectLowHz == Approx (5000.0));
    CHECK (c.detectHighHz == Approx (9000.0));
    CHECK (c.spectral == dsp::BandSpectral::Medium);
    CHECK_FALSE (c.classic);
    if (b.autoTime)
        CHECK (c.speed == Approx (2.0));
    b.classic = true;
    CHECK (presets::PresetManager::bandFromJson (presets::PresetManager::bandToJson (b)).classic);
    CHECK (presets::PresetManager::bandFromJson (juce::JSON::parse (R"({ "shape": "Bell", "frequency": 3000.0, "range": -4.0, "detection": "Auto", "attack": 5.0, "release": 90.0 })")).classic);
}

TEST_CASE ("Presets of the graphic equalizer (schema 1) load as free bands", "[presets][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto& pm = proc.getPresetManager();
    REQUIRE (pm.applyJson (R"({ "schema": "zygote-eq-preset", "schemaVersion": 1, "name": "Old", "parameters":
        { "layout": "10 Bands", "mode": "Precision", "g10_03": -5.0, "g10_07": 6.0, "hpOn": true, "hpFreq": 60.0 } })", "Old").wasOk());
    const auto d = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
    CHECK (d.magnitudeDb (125.9) == Approx (-5.0).margin (0.7)); // 10-band fader 3
    CHECK (d.magnitudeDb (1995.3) == Approx (6.0).margin (0.7)); // fader 7
    CHECK (d.magnitudeDb (25.0) < -8.0);
    CHECK (proc.getBandModel().numUsed() <= 8);
}

TEST_CASE ("Every factory preset is complete, valid and verified through the design", "[presets][factory]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto& pm = proc.getPresetManager();
    std::set<juce::String> known;
    for (auto* p : proc.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            known.insert (r->getParameterID());
    const juce::StringArray categories { "Vocal", "Singing", "Podcast & Broadcast", "Instruments", "Mixing", "Mastering", "Creative", "Technical" };
    std::set<juce::String> names;
    int count = 0;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
    {
        const auto info = pm.getPresets()[(std::size_t) i];
        if (! info.factory)
            continue;
        ++count;
        INFO ("preset " << info.category << " / " << info.name);
        CHECK (names.insert (info.name).second);
        CHECK (categories.contains (info.category));
        CHECK (info.description.length() > 20);
        CHECK (info.useCase.isNotEmpty());
        CHECK (info.sourceType.isNotEmpty());
        CHECK (info.expectedResult.isNotEmpty());
        // Nothing left of the faders and pages of earlier versions.
        for (const char* word : { "fader", "slider", "layout", "31-band", "15-band", "10-band", "ADAPTIVE", "Musical mode", "Classic mode", "Precision" })
            CHECK_FALSE ((info.description + info.useCase + info.expectedResult + info.warnings).contains (word));

        presets::PresetInfo parsed;
        presets::PresetContent content;
        REQUIRE (presets::PresetManager::parse (info.json, parsed, content).wasOk());
        CHECK (juce::JSON::parse (info.json).getProperty ("schemaVersion", 0).equals (presets::kSchemaVersion));
        CHECK (content.bands.size() <= 12); // a preset is a starting point: it stays readable on the graph
        for (const auto& v : content.parameters)
            CHECK (known.count (v.name.toString()) == 1);
        // Loading it gives exactly what the file says.
        REQUIRE (pm.load (i));
        const auto p = proc.getBandModel().read();
        CHECK (proc.getBandModel().numUsed() == (int) content.bands.size());
        for (std::size_t k = 0; k < content.bands.size(); ++k)
        {
            CHECK (p.bands[k].shape == content.bands[k].shape);
            CHECK (p.bands[k].frequency == Approx (content.bands[k].frequency).epsilon (1.0e-3));
            CHECK (p.bands[k].gainDb == Approx (content.bands[k].gainDb).margin (1.0e-2));
        }
        for (const double fs : { 44100.0, 48000.0, 96000.0 })
        {
            const auto d = dsp::makeDesign (p, fs);
            double peak = -100.0;
            for (double f = 20.0; f < 20000.0; f *= 1.02)
                peak = std::max (peak, d.magnitudeDb (f));
            CHECK (peak <= 18.0);
            // Broadband level change on a pink spectrum stays moderate unless the preset warns about it.
            if (! info.warnings.containsIgnoreCase ("level"))
                CHECK (std::abs (pinkLevelChangeDb (d, fs)) <= 6.0);
        }
    }
    UNSCOPED_INFO ("factory presets: " << count);
    CHECK (count >= 199);
}

TEST_CASE ("Presets never change the session settings (bypass, phase mode, gain compensation)", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    setParam (proc, "phase", 1.0);
    setParam (proc, "linQuality", 2.0);
    setParam (proc, "gainComp", 2.0);
    setParam (proc, "gainCompWeight", 0.0);
    for (int k = 0; k < 20; ++k)
        proc.getBandModel().add (band (BandShape::Bell, 100.0 + 100.0 * k, 2.0));
    auto& pm = proc.getPresetManager();
    REQUIRE (! pm.getPresets().empty());
    REQUIRE (pm.load (0));
    CHECK (getParam (proc, "phase") == 1.0);
    CHECK (getParam (proc, "linQuality") == 2.0);
    CHECK (getParam (proc, "gainComp") == 2.0);
    CHECK (getParam (proc, "gainCompWeight") == 0.0);
    CHECK (proc.getBandModel().numUsed() <= 12); // the bands belong to the curve
}

namespace
{
/** What dynamic band k of p does (dB, mean of the last second of four) on a signal, with every other band off. */
double movementOn (dsp::EqParameters p, int k, const std::vector<float>& signal, const std::vector<float>* sidechain, bool antiphase = false)
{
    for (int b = 0; b < dsp::kNumBands; ++b)
        p.bands[(std::size_t) b].on = b == k;
    dsp::EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (48000.0, 480, 2);
    auto l = signal, r = signal;
    if (antiphase) // a pure side signal, for bands on the side
        for (auto& v : r)
            v = -v;
    double sum = 0.0;
    int count = 0;
    for (std::size_t s = 0; s + 480 <= l.size(); s += 480)
    {
        const float* sc[2] = { sidechain != nullptr ? sidechain->data() + s : nullptr, sidechain != nullptr ? sidechain->data() + s : nullptr };
        processStereo (eq, l, r, (int) s, 480, sidechain != nullptr ? sc : nullptr);
        if (s >= l.size() * 3 / 4)
        {
            sum += eq.getBlockTelemetry().bandActionDb[(std::size_t) k]; // spectral bands included
            ++count;
        }
    }
    return sum / count;
}

/** Pink noise, coloured by a filter, plus a tone. */
std::vector<float> material (double pinkLevel, const dsp::BiquadCoefficients& colour, double toneHz, double toneAmplitude, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    dsp::Biquad f;
    f.setCoefficients (colour);
    std::vector<float> v (48000 * 4);
    double b0 = 0, b1 = 0, b2 = 0;
    for (std::size_t n = 0; n < v.size(); ++n)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        v[n] = (float) (f.process (pinkLevel * (b0 + b1 + b2 + w * 0.1848)) + toneAmplitude * std::sin (dsp::kTwoPi * toneHz * (double) n / 48000.0));
    }
    return v;
}
} // namespace

TEST_CASE ("Dynamic factory presets act on their target and rest on ordinary material", "[presets][factory][dynamics]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    auto& pm = proc.getPresetManager();
    const auto neutral = material (0.05, dsp::BiquadCoefficients::identity(), 1000.0, 0.0, 5u);
    int dynamicPresets = 0;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
    {
        if (! pm.getPresets()[(std::size_t) i].factory)
            continue;
        REQUIRE (pm.load (i));
        const auto p = proc.getBandModel().read();
        bool any = false;
        for (int k = 0; k < dsp::kNumBands; ++k)
        {
            const auto& b = p.bands[(std::size_t) k];
            if (! b.dynamic())
                continue;
            any = true;
            INFO ("preset " << pm.getPresets()[(std::size_t) i].name << ", band " << k + 1 << " at " << b.frequency << " Hz");
            const bool side = b.placement == StereoMode::Side;
            const double range = std::abs (b.rangeDb);
            // Every dynamic preset moves in the direction of its range; the bands that lift what is quiet are
            // written as a boost that gives way when the level rises.
            if (b.sidechain)
            {
                CHECK (movementOn (p, k, neutral, nullptr) == 0.0);
                std::vector<float> tone (neutral.size());
                for (std::size_t n = 0; n < tone.size(); ++n)
                    tone[n] = (float) (0.5 * std::sin (dsp::kTwoPi * b.frequency * (double) n / 48000.0));
                CHECK (std::abs (movementOn (p, k, neutral, &tone)) > 0.5 * range);
            }
            else if (b.detection == BandDetection::Fixed)
            {
                // A tone 9 dB over the threshold moves it, 12 dB under it does not.
                auto amplitude = [] (double db) { return std::pow (10.0, db / 20.0); };
                const auto quiet = dsp::BiquadCoefficients::identity();
                const double on = movementOn (p, k, material (0.0012, quiet, b.frequency, amplitude (b.thresholdDb + 9.0), 7u), nullptr, side);
                const double off = movementOn (p, k, material (0.0012, quiet, b.frequency, amplitude (b.thresholdDb - 12.0), 8u), nullptr, side);
                UNSCOPED_INFO ("fixed: over the threshold " << on << " dB, under it " << off << " dB");
                CHECK (std::abs (on) > 0.5 * range);
                CHECK (std::abs (off) < 0.06 * range);
            }
            else if (b.detection == BandDetection::Relative)
            {
                // What the band adds in all: on pink noise nothing, on its target (a resonance, or a hole for the
                // bands that lift what is missing) most of its range.
                const bool lifts = b.gainDb > 0.0;
                const double rest = b.gainDb + movementOn (p, k, neutral, nullptr, side);
                const auto colour = dsp::design::peakingMatched (b.frequency, std::clamp (b.q, 0.5, 20.0), lifts ? -14.0 : 14.0, 48000.0);
                // A band this narrow, or one that looks for what stands out, waits for a tone: a ring, a feedback.
                const bool tonal = b.spectral != dsp::BandSpectral::Off || b.q >= 10.0;
                const auto target = tonal ? material (0.05, dsp::BiquadCoefficients::identity(), b.frequency, 0.5, 6u) : material (0.05, colour, 1000.0, 0.0, 6u);
                const double on = b.gainDb + movementOn (p, k, target, nullptr, side);
                UNSCOPED_INFO ("relative: on pink noise " << rest << " dB, on the target " << on << " dB");
                CHECK (std::abs (on) > 0.5 * range);
                CHECK (std::abs (rest) < 0.2 * range);
            }
            else
            {
                // Automatic: rests on a steady sound, whatever its level; answers a burst in its band.
                CHECK (std::abs (movementOn (p, k, neutral, nullptr, side)) < 0.2 * range);
                auto bursts = neutral;
                for (std::size_t n = 0; n < bursts.size(); ++n)
                    if (n % 24000 < 4800) // 100 ms, twice a second
                        bursts[n] += (float) (0.5 * std::sin (dsp::kTwoPi * b.frequency * (double) n / 48000.0));
                auto q = p;
                for (int other = 0; other < dsp::kNumBands; ++other)
                    q.bands[(std::size_t) other].on = other == k;
                dsp::EqProcessor eq;
                eq.setParameters (q);
                eq.prepare (48000.0, 480, 2);
                auto l = bursts, r = bursts;
                double deepest = 0.0;
                for (std::size_t s = 0; s + 480 <= l.size(); s += 480)
                {
                    processStereo (eq, l, r, (int) s, 480);
                    if (s > l.size() / 2)
                        deepest = std::max (deepest, (double) std::abs (eq.getBlockTelemetry().bandActionDb[(std::size_t) k]));
                }
                UNSCOPED_INFO ("automatic: at most " << deepest << " dB on bursts");
                CHECK (deepest > 0.7 * range);
            }
        }
        dynamicPresets += any ? 1 : 0;
    }
    UNSCOPED_INFO ("factory presets with dynamic bands: " << dynamicPresets);
    CHECK (dynamicPresets >= 20);
}
