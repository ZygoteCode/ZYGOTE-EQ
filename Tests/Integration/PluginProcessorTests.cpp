#include "Support/PluginTestTools.h"

#include "DSP/Filters/BiquadDesign.h"
#include "Parameters/LegacyState.h"
#include "UI/PresetBrowser.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>

using namespace zygote::eq;
using namespace zygote::eq::test;
using Catch::Approx;
using dsp::BandShape;
using dsp::StereoMode;
using params::Field;

TEST_CASE ("Parameter set: 747 parameters with unique stable ids, the 459 of 0.7.0 first and in their order", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    const auto& list = proc.getParameters();
    CHECK (list.size() == 11 + 32 * 14 + 32 * 9);
    // Hosts that remember positions instead of names find every older parameter where it was.
    for (int b = 0; b < 32; ++b)
        for (int f = 0; f < params::kNumFields070; ++f)
            CHECK (dynamic_cast<juce::RangedAudioParameter*> (list[11 + 14 * b + f])->getParameterID() == params::bandId (b, static_cast<Field> (f)));
    std::set<juce::String> ids;
    for (auto* p : list)
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            ids.insert (r->getParameterID());
    CHECK (ids.size() == (std::size_t) list.size());
    for (const char* id : { "bypass", "model", "scale", "inputGain", "outputGain", "phase", "linQuality", "gainComp", "gainCompWeight", "character", "drive", "b01_used", "b01_on", "b01_freq",
                            "b01_gain", "b01_q", "b01_shape", "b01_slope", "b01_place", "b01_range", "b01_detect", "b01_thresh", "b01_attack", "b01_release", "b01_side", "b32_side", "b01_classic", "b01_auto",
                            "b01_speed", "b01_ratio", "b01_offset", "b01_free", "b01_dlow", "b01_dhigh", "b32_spectral" })
        CHECK (ids.count (id) == 1);
    CHECK (proc.getBypassParameter() != nullptr);
    int band = -1;
    Field field = Field::Used;
    CHECK (params::parseBandId ("b07_gain", band, field));
    CHECK (band == 6);
    CHECK (field == Field::Gain);
    CHECK_FALSE (params::parseBandId ("g31_07", band, field));
    // Every value a host can set comes back as the same value.
    for (auto* p : list)
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            for (const float n : { 0.0f, 0.25f, 0.5f, 0.8f, 1.0f })
            {
                const float v = r->convertFrom0to1 (n);
                INFO (r->getParameterID() << " at " << n << " = " << v);
                CHECK (std::isfinite (v));
                CHECK (r->convertFrom0to1 (r->convertTo0to1 (v)) == Approx (v).epsilon (1.0e-4).margin (1.0e-4));
            }
}

TEST_CASE ("Default state is a bit-exact pass-through with zero latency", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    prepare (proc);
    CHECK (proc.getLatencySamples() == 0);
    juce::AudioBuffer<float> buffer (2, 512), copy (2, 512);
    juce::Random rng (5);
    juce::MidiBuffer midi;
    for (int b = 0; b < 50; ++b)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, rng.nextFloat() - 0.5f);
        copy.makeCopyOf (buffer);
        proc.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                REQUIRE (buffer.getSample (c, i) == copy.getSample (c, i));
    }
    // Display-only work runs while an editor is open: nothing for the analysers without one.
    CHECK (proc.getAnalyzerInput().available() == 0);
    CHECK (proc.getAnalyzerOutput().available() == 0);
    proc.setEditorOpen (true);
    proc.processBlock (buffer, midi);
    CHECK (proc.getAnalyzerInput().available() > 0);
    CHECK (proc.getAnalyzerOutput().available() > 0);
}

TEST_CASE ("Mono and stereo layouts are supported, mismatched ones are not", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (juce::AudioChannelSet::mono());
    l.inputBuses.add (juce::AudioChannelSet::disabled()); // sidechain
    l.outputBuses.add (juce::AudioChannelSet::mono());
    CHECK (proc.checkBusesLayoutSupported (l));
    l.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    CHECK_FALSE (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (1) = juce::AudioChannelSet::mono();
    CHECK (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (1) = juce::AudioChannelSet::create5point1();
    CHECK_FALSE (proc.checkBusesLayoutSupported (l));
}

TEST_CASE ("State survives a save / restore cycle, every band and every field", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    std::mt19937 rng (12);
    auto p = randomSetting (rng, 32, true);
    for (int k = 0; k < dsp::kNumBands; ++k)
    {
        auto& s = p.bands[(std::size_t) k];
        s.on = k % 5 != 0;
        s.rangeDb = k % 3 == 0 ? -8.0 + 0.5 * k : 0.0;
        s.detection = static_cast<dsp::BandDetection> (k % 3);
        s.thresholdDb = -50.0 + k;
        s.attackMs = 1.0 + 3.0 * k;
        s.releaseMs = 40.0 + 30.0 * k;
        s.sidechain = k % 4 == 1;
        s.classic = k % 6 == 0;
        s.autoTime = k % 2 == 0;
        s.speed = 0.25 + 0.2 * k;
        s.steepness = 0.2 + 0.1 * k;
        s.offsetDb = -8.0 + 0.5 * k;
        s.freeDetection = k % 7 == 2;
        s.detectLowHz = 100.0 + 10.0 * k;
        s.detectHighHz = 4000.0 + 100.0 * k;
        s.spectral = static_cast<dsp::BandSpectral> (k % 4);
        a.getBandModel().write (k, s);
    }
    for (const auto& [id, v] : { std::pair { params::id::model, 2.0 }, { params::id::scale, 0.75 }, { params::id::outputGain, -3.5 }, { params::id::phase, 2.0 }, { params::id::character, 1.0 }, { params::id::drive, 6.0 } })
        setParam (a, id, v);
    juce::MemoryBlock data;
    a.getStateInformation (data);
    b.setStateInformation (data.getData(), (int) data.getSize());
    for (auto* q : a.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (q))
        {
            INFO (r->getParameterID());
            CHECK (getParam (b, r->getParameterID()) == getParam (a, r->getParameterID()));
        }
}

TEST_CASE ("Sessions of 0.7.0: the dynamic bands keep the engine they were made with, new ones get the new one", "[plugin][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    auto moving = band (BandShape::Bell, 3000.0, 1.0, 2.0);
    moving.rangeDb = -6.0;
    moving.classic = true;
    a.getBandModel().add (moving);
    a.getBandModel().add (band (BandShape::HighShelf, 9000.0, 2.0));
    a.selectSlot (1); // B holds the same curve, then its first band changes
    a.getBandModel().change (0, Field::Range, -9.0);
    a.selectSlot (0);
    juce::MemoryBlock data;
    a.getStateInformation (data);
    // The same session as 0.7.0 wrote it: version 6, none of the new fields anywhere.
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    tree.setProperty ("stateVersion", 6, nullptr);
    for (int k = 0; k < dsp::kNumBands; ++k)
        for (int f = params::kNumFields070; f < params::kNumFields; ++f)
        {
            const auto id = params::bandId (k, static_cast<Field> (f));
            tree.removeChild (tree.getChildWithProperty ("id", id), nullptr);
            for (auto slot : tree.getChildWithName ("ABC"))
                slot.removeProperty (juce::Identifier (id), nullptr);
        }
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
    b.getBandModel().add (moving); // whatever was there before
    b.getBandModel().change (0, Field::Spectral, 2.0);
    b.setStateInformation (old.getData(), (int) old.getSize());
    CHECK (b.getBandModel().get (0).classic);
    CHECK (b.getBandModel().get (0).spectral == dsp::BandSpectral::Off);
    CHECK (b.getBandModel().get (1).classic); // a static one too: the automation of the session may give it a range later
    b.selectSlot (1);
    CHECK (b.getBandModel().get (0).rangeDb == Approx (-9.0).margin (1.0e-3));
    CHECK (b.getBandModel().get (0).classic);
    CHECK (b.getBandModel().get (1).classic);
    // Saved again, it is a session of today and says the same.
    b.getStateInformation (data);
    ZygoteEqProcessor c;
    c.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (c.getBandModel().get (0).classic);
    CHECK (c.getBandModel().get (1).classic);
    // By hand it is another matter: a band that never moved starts with the dynamics of today, one that did keeps its own.
    prepare (c);
    Hand h (c);
    for (const int k : { 0, 1 })
    {
        h.click (h.graph.nodeAt (k));
        const auto p = h.graph.rangeAt (k);
        h.pull (p, { p.x, p.y + 50.0f });
        INFO ("band " << k << ", range " << h.band (k).rangeDb);
        CHECK (h.band (k).rangeDb < -2.0);
        CHECK (h.band (k).classic == (k == 0));
    }
    CHECK (h.band (1).autoTime);
    const int made = c.getBandModel().add (band (BandShape::Bell, 500.0, 3.0));
    CHECK_FALSE (c.getBandModel().get (made).classic);
}

TEST_CASE ("Parameter changes can be undone and redone", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& m = proc.getBandModel();
    const int k = m.add (band (BandShape::Bell, 500.0, 3.0));
    m.closeUndoStep ("New band");
    m.change (k, Field::Gain, -6.0);
    m.closeUndoStep ("Gain");
    auto& u = proc.getUndoManager();
    CHECK (u.getUndoDescription() == "Gain");
    CHECK (u.undo());
    CHECK (m.get (k).gainDb == Approx (3.0).margin (1.0e-4));
    CHECK (u.undo());
    CHECK (m.numUsed() == 0);
    CHECK (u.redo());
    CHECK (u.redo());
    CHECK (m.get (k).gainDb == Approx (-6.0).margin (1.0e-4));
}

TEST_CASE ("Linear and natural phase report their latency to the host and keep the curve", "[plugin][linear]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    for (const auto& [mode, quality, latency] : { std::tuple { "Linear Phase", "High", 4096 }, { "Linear Phase", "Lowest", 256 }, { "Natural Phase", "High", 64 } })
    {
        ZygoteEqProcessor proc;
        proc.setNonRealtime (true);
        for (const auto& b : vocalSetting().bands)
            if (b.used)
                proc.getBandModel().add (b);
        setParam (proc, "phase", params::phaseChoices().indexOf (mode));
        setParam (proc, "linQuality", params::qualityChoices().indexOf (quality));
        prepare (proc);
        INFO (mode << " " << quality);
        CHECK (proc.getLatencySamples() == latency);
        const auto ir = pluginImpulse (proc, 1 << 15);
        const auto design = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
        const double margin = juce::String (quality) == "Lowest" ? 1.5 : 0.1; // 512 taps cannot follow the lows
        for (double f = 300.0; f < 18000.0; f *= 1.4)
            CHECK (responseDb (ir, f, 48000.0) == Approx (design.magnitudeDb (f, StereoMode::Stereo, true)).margin (margin));
        const auto peak = std::max_element (ir.begin(), ir.end(), [] (double x, double y) { return std::abs (x) < std::abs (y); }) - ir.begin();
        CHECK (std::abs ((int) peak - latency) <= 1);
    }
}

// ---- sessions from before the free bands ---------------------------------------------------------

namespace
{
/** A session as 0.6.0 and earlier wrote it. */
juce::MemoryBlock oldSession (int version, std::initializer_list<std::pair<const char*, double>> values)
{
    juce::ValueTree tree ("ZYGOTE_EQ");
    {
        // The type of the tree is the one of the current plug-in.
        ZygoteEqProcessor proc;
        tree = juce::ValueTree (proc.getValueTreeState().state.getType());
    }
    tree.setProperty ("stateVersion", version, nullptr);
    for (const auto& [id, v] : values)
    {
        juce::ValueTree p ("PARAM");
        p.setProperty ("id", id, nullptr);
        p.setProperty ("value", v, nullptr);
        tree.addChild (p, -1, nullptr);
    }
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), data);
    return data;
}
} // namespace

TEST_CASE ("Sessions of the graphic equalizer (0.1 to 0.6) open as free bands with the same curve", "[plugin][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    for (int version = 1; version <= 5; ++version)
    {
        ZygoteEqProcessor proc;
        proc.getBandModel().add (band (BandShape::Bell, 777.0, 9.0)); // what was there before goes
        const auto data = oldSession (version, { { "layout", 2.0 }, { "mode", 1.0 }, { "g31_09", 3.0 }, { "g31_10", 4.0 }, { "g31_11", 3.0 }, { "g31_20", -5.0 }, { "g31_21", -6.0 }, { "g31_22", -5.0 }, { "hpOn", 1.0 }, { "hpFreq", 40.0 },
                                                 { "hpSlope", 1.0 }, { "outputGain", -1.5 } });
        proc.setStateInformation (data.getData(), (int) data.getSize());
        prepare (proc);
        INFO ("state version " << version << ", bands " << proc.getBandModel().numUsed());
        CHECK (proc.getBandModel().numUsed() >= 3);
        CHECK (proc.getBandModel().numUsed() <= 16);
        CHECK (getParam (proc, "outputGain") == Approx (-1.5));
        const auto design = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
        // Fader 10 of 31 is 160 Hz, fader 21 is 2 kHz (IEC 61260, Precision mode: the curve passes through the faders).
        CHECK (design.magnitudeDb (1000.0 * std::pow (10.0, -0.8)) == Approx (4.0).margin (0.6));
        CHECK (design.magnitudeDb (1000.0 * std::pow (10.0, 0.3)) == Approx (-6.0).margin (0.6));
        CHECK (design.magnitudeDb (630.0) == Approx (0.0).margin (0.7));
        CHECK (design.magnitudeDb (18.0) < -6.0); // the high-pass
        CHECK (proc.getBandModel().read().model == dsp::GainModel::Sum);
        for (int k = 0; k < dsp::kNumBands; ++k)
            CHECK (std::abs (proc.getBandModel().get (k).frequency - 777.0) > 1.0);
    }
}

TEST_CASE ("Old sessions: the choices (layout, mode, slopes, placements) are read as they were stored", "[plugin][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    // Ten bands; every band on the side signal but one; a steep high-pass.
    const auto data = oldSession (5, { { "layout", 0.0 }, { "mode", 1.0 }, { "stereo", 2.0 }, { "g10_06", 8.0 }, { "g10_09", 5.0 }, { "r10_09", 2.0 }, { "g31_20", -9.0 }, { "hpOn", 1.0 }, { "hpFreq", 100.0 }, { "hpSlope", 7.0 } });
    proc.setStateInformation (data.getData(), (int) data.getSize());
    const auto d = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
    const double f6 = 1000.0, f9 = 1000.0 * std::pow (10.0, 0.9);
    CHECK (d.magnitudeDb (f6, StereoMode::Side) == Approx (8.0).margin (0.7)); // band 6 of ten: 1 kHz
    CHECK (d.magnitudeDb (f6, StereoMode::Mid) == Approx (0.0).margin (0.7));  // and the 31-band fader is not used
    CHECK (d.magnitudeDb (f9, StereoMode::Mid) == Approx (5.0).margin (0.9));  // route 2: mid
    CHECK (d.magnitudeDb (50.0, StereoMode::Side) < -40.0);                    // 48 dB per octave
}

TEST_CASE ("Old sessions: adaptive bands and dynamic faders become dynamic bands", "[plugin][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    const auto data = oldSession (5, { { "layout", 2.0 }, { "mode", 1.0 }, { "a1_on", 1.0 }, { "a1_freq", 6500.0 }, { "a1_q", 2.0 }, { "a1_range", 6.0 }, { "a1_thresh", -30.0 }, { "a1_detect", 1.0 }, { "a1_attack", 2.0 }, { "a1_release", 80.0 } });
    proc.setStateInformation (data.getData(), (int) data.getSize());
    REQUIRE (proc.getBandModel().numUsed() == 1);
    const auto b = proc.getBandModel().get (0);
    CHECK (b.dynamic());
    CHECK (b.frequency == Approx (6500.0).epsilon (1.0e-3));
    CHECK (b.rangeDb == Approx (-6.0).margin (1.0e-3));
    CHECK (b.detection == dsp::BandDetection::Fixed);
    CHECK (b.gainDb == Approx (0.0).margin (1.0e-6));
}

// ---- A / B / C -----------------------------------------------------------------------------------

TEST_CASE ("A/B/C slots keep separate curves; session settings are shared", "[plugin][abc]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& m = proc.getBandModel();
    m.add (band (BandShape::Bell, 200.0, 3.0));
    setParam (proc, "phase", 1.0);
    proc.selectSlot (1); // B starts as a copy of A
    CHECK (m.get (0).gainDb == Approx (3.0).margin (1.0e-4));
    m.change (0, Field::Gain, -6.0);
    m.add (band (BandShape::HighShelf, 8000.0, 2.0));
    proc.selectSlot (0);
    CHECK (m.get (0).gainDb == Approx (3.0).margin (1.0e-4));
    CHECK (m.numUsed() == 1);
    CHECK (getParam (proc, "phase") == 1.0); // global: not part of the slots
    proc.selectSlot (1);
    CHECK (m.numUsed() == 2);
    proc.copySlot (1, 2);
    proc.selectSlot (2);
    CHECK (m.get (0).gainDb == Approx (-6.0).margin (1.0e-4));

    proc.setLevelMatched (true);
    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (other.getActiveSlot() == 2);
    CHECK (other.isLevelMatched());
    other.selectSlot (0);
    CHECK (other.getBandModel().get (0).gainDb == Approx (3.0).margin (1.0e-4));
    CHECK (other.getBandModel().numUsed() == 1);
}

TEST_CASE ("A/B/C morph blends the stored slots without changing them; store keeps a blend", "[plugin][abc]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& m = proc.getBandModel();
    const int k = m.add (band (BandShape::Bell, 1000.0, 0.0));
    proc.selectSlot (1);
    m.change (k, Field::Gain, 12.0);
    proc.selectSlot (0);
    proc.beginMorph();
    proc.morphTo (0.5);
    CHECK (m.get (k).gainDb == Approx (6.0).margin (0.01));
    proc.endMorph();
    CHECK (proc.isLiveBlend());
    proc.selectSlot (1);
    CHECK (m.get (k).gainDb == Approx (12.0).margin (1.0e-3));
    proc.selectSlot (0);
    CHECK (m.get (k).gainDb == Approx (0.0).margin (1.0e-3));
    proc.morphTo (1.0);
    proc.endMorph();
    CHECK (proc.getActiveSlot() == 1);
    CHECK_FALSE (proc.isLiveBlend());
    proc.morphTo (0.25);
    proc.endMorph();
    proc.storeToSlot (2);
    CHECK (proc.getActiveSlot() == 2);
    CHECK_FALSE (proc.isLiveBlend());
    proc.selectSlot (0);
    proc.selectSlot (2);
    CHECK (m.get (k).gainDb == Approx (3.0).margin (0.01));
    proc.morphTo (1.5);
    proc.endMorph();
    CHECK (proc.isLiveBlend());
    m.change (k, Field::Q, 2.0); // an edit makes the live curve the active slot's curve again
    CHECK_FALSE (proc.isLiveBlend());
}

// ---- analysis, match, side-chain ------------------------------------------------------------------

TEST_CASE ("Loudness data reach the interface", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    prepare (proc, 48000.0, 480);
    juce::AudioBuffer<float> buffer (2, 480);
    juce::Random rng (3);
    play (proc, buffer, 500, [&] (juce::AudioBuffer<float>& b, int) {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 480; ++i)
                b.setSample (c, i, 0.2f * (rng.nextFloat() - 0.5f));
    });
    proc.runServiceOnce();
    const auto& m = proc.getMeters();
    CHECK (m.inMomentary.load() > -40.0f);
    CHECK (m.outShortTerm.load() == Approx (m.inShortTerm.load()).margin (0.01)); // flat curve
}

TEST_CASE ("Match: the bands it makes bring the sound to the reference; captures survive the session", "[plugin][match]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    prepare (proc);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::Random rng (11);
    dsp::Biquad low, bell;
    low.setCoefficients (dsp::design::lowShelfBilinear (150.0, 0.7071, 6.0, 48000.0));
    bell.setCoefficients (dsp::design::peakingMatched (3000.0, 1.0, -5.0, 48000.0));
    // Reference: white noise with +6 dB below about 150 Hz and -5 dB around 3 kHz; source: plain white noise.
    auto fill = [&] (bool coloured) {
        return [&, coloured] (juce::AudioBuffer<float>& b, int) {
            for (int i = 0; i < 512; ++i)
            {
                double v = 0.2 * (rng.nextFloat() - 0.5f);
                if (coloured)
                    v = bell.process (low.process (v));
                b.setSample (0, i, (float) v);
                b.setSample (1, i, (float) v);
            }
        };
    };
    proc.setMatchCapture (true, false, false);
    play (proc, buffer, 1000, fill (true));
    proc.setMatchCapture (false, false, true);
    play (proc, buffer, 1000, fill (false));
    proc.setMatchCapture (false, false, false);
    proc.runServiceOnce();
    const auto spectra = proc.getMatchSpectra();
    REQUIRE (spectra.referenceSeconds > 9.5);
    REQUIRE (spectra.sourceSeconds > 9.5);
    const int made = proc.applyMatch ({});
    INFO ("bands: " << made);
    REQUIRE (made >= 2);
    CHECK (made <= 8);
    const auto design = dsp::makeDesign (proc.getBandModel().read(), 48000.0);
    auto wanted = [&] (double f) {
        const double w = dsp::kTwoPi * f / 48000.0;
        return 20.0 * std::log10 (std::abs (low.coefficients().response (w) * bell.coefficients().response (w)));
    };
    // The match keeps the level: compare the shapes.
    double offset = 0.0;
    int n = 0;
    for (double f = 50.0; f < 12000.0; f *= 1.2, ++n)
        offset += design.magnitudeDb (f) - wanted (f);
    offset /= n;
    for (double f = 50.0; f < 12000.0; f *= 1.2)
    {
        INFO (f << " Hz: " << design.magnitudeDb (f) - offset << " dB, wanted " << wanted (f));
        CHECK (design.magnitudeDb (f) - offset == Approx (wanted (f)).margin (1.2));
    }
    CHECK (proc.getUndoManager().undo());
    CHECK (proc.getBandModel().numUsed() == 0);

    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    const auto restored = other.getMatchSpectra();
    CHECK (restored.referenceSeconds == Approx (spectra.referenceSeconds));
    CHECK (restored.sourceSeconds == Approx (spectra.sourceSeconds));
}

TEST_CASE ("The side-chain drives a dynamic band set to listen to it", "[plugin][sidechain]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.outputBuses.add (juce::AudioChannelSet::stereo());
    REQUIRE (proc.setBusesLayout (l));
    proc.prepareToPlay (48000.0, 480);
    auto b = band (BandShape::Bell, 2000.0, 0.0, 2.0);
    b.rangeDb = -9.0;
    b.detection = dsp::BandDetection::Fixed;
    b.thresholdDb = -40.0;
    b.sidechain = true;
    const int k = proc.getBandModel().add (b);
    juce::AudioBuffer<float> buffer (4, 480);
    juce::Random rng (3);
    long n = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        play (proc, buffer, 200, [&] (juce::AudioBuffer<float>& buf, int) {
            for (int i = 0; i < 480; ++i, ++n)
            {
                const float main = 0.1f * (rng.nextFloat() - 0.5f);
                const float side = pass == 1 ? (float) (0.3 * std::sin (dsp::kTwoPi * 2000.0 * (double) n / 48000.0)) : 0.0f;
                buf.setSample (0, i, main);
                buf.setSample (1, i, main);
                buf.setSample (2, i, side);
                buf.setSample (3, i, side);
            }
        });
        const float gain = proc.getMeters().bandGainDb[(std::size_t) k].load();
        INFO ("pass " << pass << ": " << gain << " dB");
        if (pass == 0)
            CHECK (gain == 0.0f);
        else
            CHECK (gain == Approx (-9.0f).margin (0.1f));
    }
    CHECK (proc.getMeters().sidechainPresent.load());
}

TEST_CASE ("Masking: instances publish their output spectrum while an editor watches", "[plugin][masking]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    auto& registry = MaskingRegistry::instance();
    const auto seen = registry.others (a.getMaskingId(), 0.0, false);
    CHECK (std::any_of (seen.begin(), seen.end(), [&b] (const MaskingRegistry::Entry& e) { return e.id == b.getMaskingId(); }));
    b.updateTrackProperties ({ juce::String ("Bass"), std::nullopt });
    MaskingRegistry::Entry entry;
    REQUIRE (registry.find (b.getMaskingId(), entry));
    CHECK (entry.name == "Bass");
    registry.addViewer();
    prepare (b);
    juce::AudioBuffer<float> buffer (2, 512);
    play (b, buffer, 200, [] (juce::AudioBuffer<float>& buf, int blk) {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buf.setSample (c, i, 0.3f * (float) std::sin (dsp::kTwoPi * 250.0 * (blk * 512 + i) / 48000.0));
    }, 0);
    bool published = false;
    for (int wait = 0; wait < 750 && ! published; ++wait) // up to 15 s: a low-priority thread on a loaded machine
    {
        juce::Thread::sleep (20);
        published = registry.find (b.getMaskingId(), entry) && entry.hasSpectrum;
    }
    registry.removeViewer();
    REQUIRE (published);
    CHECK (entry.db[22] > entry.db[40] + 20.0f); // the 250 Hz tone dominates its band (k = 6 log2 (250 / 20) = 21.9)
}

TEST_CASE ("MIDI learn: a controller drives the learned parameter; mappings survive the session", "[plugin][midi]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    prepare (proc, 48000.0, 256);
    juce::AudioBuffer<float> buffer (2, 256);
    buffer.clear();
    const auto id = params::bandId (4, Field::Gain);
    proc.startMidiLearn (id);
    CHECK (proc.midiLearnTarget() == id);
    juce::MidiBuffer midi;
    auto turn = [&] (int value) {
        midi.addEvent (juce::MidiMessage::controllerEvent (3, 21, value), 0);
        proc.processBlock (buffer, midi);
        proc.applyMidiChanges();
    };
    turn (64);
    CHECK (midi.isEmpty());
    CHECK (proc.midiLearnTarget().isEmpty());
    CHECK (proc.midiKeyFor (id) == 2 * 128 + 21);
    turn (127);
    CHECK (getParam (proc, id) == Approx (dsp::kMaxBandGainDb).margin (0.05));
    turn (0);
    CHECK (getParam (proc, id) == Approx (-dsp::kMaxBandGainDb).margin (0.05));
    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (other.midiKeyFor (id) == 2 * 128 + 21);
    other.forgetMidi (id);
    CHECK (other.midiKeyFor (id) == -1);
}

TEST_CASE ("Presets that were only listened to leave no trace in the undo history", "[plugin][presets][detail]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    prepare (proc);
    auto& m = proc.getBandModel();
    const int k = m.add (band (BandShape::Bell, 1000.0, 3.0));
    m.closeUndoStep ("New band");
    m.change (k, Field::Gain, 5.0);
    m.closeUndoStep ("Gain");
    const auto own = m.read();
    auto& u = proc.getUndoManager();
    const int steps = u.getUndoDescriptions().size();
    ui::PresetBrowser browser (proc.getPresetManager(), proc.getValueTreeState());
    browser.open();
    for (const int row : { 3, 40, 90 })
    {
        browser.preview (row);
        (void) proc.getValueTreeState().copyState(); // what its timer does
    }
    REQUIRE_FALSE (m.read().bands == own.bands);
    browser.cancel();
    CHECK (m.read().bands == own.bands);
    CHECK (u.getUndoDescriptions().size() == steps);
    m.change (k, Field::Frequency, 2000.0);
    m.closeUndoStep ("Frequency");
    CHECK (u.undo());
    CHECK (m.read().bands == own.bands);
    CHECK (u.undo());
    CHECK (m.get (k).gainDb == Approx (3.0).margin (1.0e-4));
    CHECK (u.redo());

    // One that is kept is one step, however many were heard before it.
    browser.open();
    for (const int row : { 5, 60, 12 })
        browser.preview (row);
    const auto heard = m.read();
    browser.commit();
    CHECK (u.getUndoDescription().startsWith ("Preset"));
    CHECK (u.undo());
    CHECK (m.read().bands == own.bands);
    CHECK (u.redo());
    CHECK (m.read().bands == heard.bands);
}

TEST_CASE ("Preset browser: search, tags, preview and cancel back to the exact values", "[plugin][presets][browser]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    proc.getBandModel().add (band (BandShape::Bell, 2345.0, 4.5, 1.7));
    proc.getBandModel().add (band (BandShape::LowCut, 33.0));
    std::vector<double> before;
    auto raw = [&] (int i) { return getParam (proc, dynamic_cast<juce::RangedAudioParameter*> (proc.getParameters()[i])->getParameterID()); };
    for (int i = 0; i < proc.getParameters().size(); ++i)
        before.push_back (raw (i));
    ui::PresetBrowser browser (proc.getPresetManager(), proc.getValueTreeState());
    browser.open();
    const auto total = browser.visiblePresets().size();
    REQUIRE (total >= 189);
    browser.setSearchText ("vocal");
    REQUIRE (! browser.visiblePresets().empty());
    CHECK (browser.visiblePresets().size() < total);
    browser.setSearchText ("");
    browser.setTag ("Dynamic");
    CHECK (browser.visiblePresets().size() >= 24);
    CHECK (browser.visiblePresets().size() < total);
    browser.preview (0);
    bool changed = false;
    for (int i = 0; i < (int) before.size(); ++i)
        changed = changed || raw (i) != before[(std::size_t) i];
    CHECK (changed);
    browser.cancel();
    for (int i = 0; i < (int) before.size(); ++i)
        CHECK (raw (i) == before[(std::size_t) i]);
}

TEST_CASE ("Choices keep their normalised values; every step of a host is a choice", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto* phase = s.getParameter ("phase");
    auto* quality = s.getParameter ("linQuality");
    // Minimum 0, Linear 1 since 0.2.0; Standard 0, High 1/3, Max 2/3, Ultra 1.
    CHECK (phase->getText (0.5f, 64) == "Natural Phase");
    CHECK (phase->getText (1.0f, 64) == "Linear Phase");
    CHECK (phase->getDefaultValue() == 0.0f);
    CHECK (quality->convertFrom0to1 (1.0f / 3.0f) == 1.0f);
    CHECK (quality->convertFrom0to1 (1.0f) == 3.0f);
    CHECK (quality->getText (quality->convertTo0to1 (6.0f), 64) == "Lowest");
    for (const char* id : { "phase", "linQuality", "model", "b01_shape", "b01_slope", "b01_place", "b01_detect", "character", "gainComp" })
    {
        auto* p = s.getParameter (id);
        const int steps = p->getNumSteps();
        INFO (id << ": " << steps << " steps");
        CHECK (steps == p->getAllValueStrings().size());
        std::set<int> seen;
        for (int k = 0; k < steps; ++k)
            seen.insert (juce::roundToInt (p->convertFrom0to1 ((float) k / (float) (steps - 1))));
        CHECK ((int) seen.size() == steps);
    }
}

// ---- surround --------------------------------------------------------------------------------------

TEST_CASE ("Surround: channel groups of the usual layouts and their loudness weights", "[plugin][surround]")
{
    using T = juce::AudioChannelSet::ChannelType;
    auto describe = [] (const juce::AudioChannelSet& set) {
        int pairs = 0, lone = 0;
        for (const auto& g : ZygoteEqProcessor::channelGroupsFor (set))
            (g.count == 2 ? pairs : lone)++;
        return std::pair<int, int> { pairs, lone };
    };
    CHECK (describe (juce::AudioChannelSet::mono()) == std::pair<int, int> { 0, 1 });
    CHECK (describe (juce::AudioChannelSet::stereo()) == std::pair<int, int> { 1, 0 });
    CHECK (describe (juce::AudioChannelSet::createLCR()) == std::pair<int, int> { 1, 1 });
    CHECK (describe (juce::AudioChannelSet::create5point1()) == std::pair<int, int> { 2, 2 });
    CHECK (describe (juce::AudioChannelSet::create7point1()) == std::pair<int, int> { 3, 2 });
    CHECK (describe (juce::AudioChannelSet::create7point1point4()) == std::pair<int, int> { 5, 2 });
    CHECK (describe (juce::AudioChannelSet::create9point1point6()) == std::pair<int, int> { 7, 2 });
    CHECK (describe (juce::AudioChannelSet::ambisonic (1)) == std::pair<int, int> { 0, 4 });
    const auto s51 = juce::AudioChannelSet::create5point1();
    const auto g51 = ZygoteEqProcessor::channelGroupsFor (s51); // the front pair comes first
    CHECK (g51[0].count == 2);
    CHECK (g51[0].channel[0] == s51.getChannelIndexForType (T::left));
    CHECK (g51[0].channel[1] == s51.getChannelIndexForType (T::right));
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::LFE) == 0.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::leftSurround) == 1.41);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::leftSurroundRear) == 1.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::centre) == 1.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::topFrontLeft) == 1.0);
}

TEST_CASE ("Surround 7.1.4: every channel gets the curve, lone channels keep out of side placements, one latency", "[plugin][surround]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    const auto set = juce::AudioChannelSet::create7point1point4();
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (set);
    l.inputBuses.add (juce::AudioChannelSet::disabled());
    l.outputBuses.add (set);
    REQUIRE (proc.checkBusesLayoutSupported (l));
    REQUIRE (proc.setBusesLayout (l));
    proc.setNonRealtime (true); // designs in processBlock: the run does not depend on thread timing
    auto& m = proc.getBandModel();
    const int high = m.add (band (BandShape::Bell, 1600.0, 9.0)), low = m.add (band (BandShape::Bell, 100.0, -6.0));
    proc.prepareToPlay (48000.0, 480);
    CHECK (proc.getNumChannelGroups() == 7);
    const int n = set.size();
    juce::AudioBuffer<float> buffer (n, 480);
    juce::Random rng (11);
    std::vector<float> noise1 (480);
    auto same = [&] (juce::AudioBuffer<float>& b, int) {
        for (auto& v : noise1)
            v = 0.2f * (rng.nextFloat() - 0.5f);
        for (int c = 0; c < n; ++c)
            b.copyFrom (c, 0, noise1.data(), 480);
    };
    play (proc, buffer, 40, same, 0);
    double worst = 0.0, change = 0.0;
    for (int c = 1; c < n; ++c)
        for (int i = 0; i < 480; ++i)
            worst = std::max (worst, (double) std::abs (buffer.getSample (c, i) - buffer.getSample (0, i)));
    for (int i = 0; i < 480; ++i)
        change = std::max (change, (double) std::abs (buffer.getSample (0, i) - noise1[(std::size_t) i]));
    CHECK (worst < 1.0e-6);
    CHECK (change > 1.0e-3); // the curve acts

    // A band on the side signal: with the same signal in every channel nothing changes anywhere.
    m.remove (low);
    m.change (high, Field::Placement, static_cast<int> (StereoMode::Side));
    play (proc, buffer, 60, same, 0);
    double side = 0.0;
    for (int c = 0; c < n; ++c)
        for (int i = 0; i < 480; ++i)
            side = std::max (side, (double) std::abs (buffer.getSample (c, i) - noise1[(std::size_t) i]));
    CHECK (side < 1.0e-5);

    // Linear phase: one latency for the bus, every channel aligned.
    m.change (high, Field::Placement, static_cast<int> (StereoMode::Stereo));
    setParam (proc, "phase", 1.0);
    setParam (proc, "linQuality", 0.0); // Standard: 2048 samples
    proc.prepareToPlay (48000.0, 480);
    CHECK (proc.getLatencySamples() == 2048);
    std::vector<int> peakAt ((std::size_t) n, -1);
    std::vector<float> peak ((std::size_t) n, 0.0f);
    juce::MidiBuffer midi;
    for (int block = 0; block < 20; ++block)
    {
        buffer.clear();
        if (block == 0)
            for (int c = 0; c < n; ++c)
                buffer.setSample (c, 0, 1.0f);
        proc.processBlock (buffer, midi);
        for (int c = 0; c < n; ++c)
            for (int i = 0; i < 480; ++i)
                if (std::abs (buffer.getSample (c, i)) > peak[(std::size_t) c])
                {
                    peak[(std::size_t) c] = std::abs (buffer.getSample (c, i));
                    peakAt[(std::size_t) c] = block * 480 + i;
                }
    }
    for (int c = 0; c < n; ++c)
    {
        INFO ("channel " << c);
        CHECK (peakAt[(std::size_t) c] == peakAt[0]);
        CHECK (peak[(std::size_t) c] == Approx (peak[0]).margin (1.0e-5));
    }
    CHECK (peakAt[0] == 2048);
}

TEST_CASE ("Surround loudness: LFE does not count, side surrounds weigh 1.41", "[plugin][surround]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto measure = [] (juce::AudioChannelSet::ChannelType type) {
        ZygoteEqProcessor proc;
        const auto set = juce::AudioChannelSet::create5point1();
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (set);
        l.inputBuses.add (juce::AudioChannelSet::disabled());
        l.outputBuses.add (set);
        REQUIRE (proc.setBusesLayout (l));
        proc.prepareToPlay (48000.0, 480);
        juce::AudioBuffer<float> buffer (set.size(), 480);
        juce::Random rng (5);
        const int ch = set.getChannelIndexForType (type);
        play (proc, buffer, 400, [&] (juce::AudioBuffer<float>& b, int) {
            b.clear();
            for (int i = 0; i < 480; ++i)
                b.setSample (ch, i, 0.2f * (rng.nextFloat() - 0.5f));
        }, 0);
        return (double) proc.getMeters().inShortTerm.load();
    };
    using T = juce::AudioChannelSet::ChannelType;
    const double left = measure (T::left), surround = measure (T::leftSurround), lfe = measure (T::LFE);
    INFO ("left " << left << " LUFS, left surround " << surround << ", LFE " << lfe);
    CHECK (surround - left == Approx (10.0 * std::log10 (1.41)).margin (0.05));
    CHECK (lfe < -60.0);
}

TEST_CASE ("Character: colours a loud signal without latency; presets without it are clean", "[plugin][character]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    ZygoteEqProcessor proc;
    setParam (proc, "character", 2.0);
    setParam (proc, "drive", 9.0);
    prepare (proc, 48000.0, 480);
    CHECK (proc.getLatencySamples() == 0);
    juce::AudioBuffer<float> buffer (2, 480);
    juce::MidiBuffer midi;
    double diff = 0.0;
    for (int blk = 0; blk < 50; ++blk)
    {
        auto x = [&] (int i) { return 0.7f * (float) std::sin (dsp::kTwoPi * 220.0 * (blk * 480 + i) / 48000.0); };
        for (int i = 0; i < 480; ++i)
            for (int c = 0; c < 2; ++c)
                buffer.setSample (c, i, x (i));
        proc.processBlock (buffer, midi);
        if (blk > 20)
            for (int i = 0; i < 480; ++i)
                diff = std::max (diff, (double) std::abs (buffer.getSample (0, i) - x (i)));
    }
    CHECK (diff > 0.01);
    REQUIRE (proc.getPresetManager().applyJson (R"({ "schema": "zygote-eq-preset", "schemaVersion": 2, "name": "Plain", "bands": [] })", "Plain").wasOk());
    CHECK (getParam (proc, "character") == 0.0);
}
