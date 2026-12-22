#include "DSP/Filters/BiquadDesign.h"
#include "DSP/ZPBA/EqDesign.h"
#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <algorithm>
#include <optional>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <functional>
#include <set>

using namespace zygote::eq;
using Catch::Approx;

namespace
{
void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float value)
{
    auto* p = s.getParameter (id);
    REQUIRE (p != nullptr);
    p->setValueNotifyingHost (p->convertTo0to1 (value));
}

float getParam (juce::AudioProcessorValueTreeState& s, const juce::String& id)
{
    return s.getRawParameterValue (id)->load();
}
} // namespace

TEST_CASE ("Parameter set: 247 parameters with unique stable IDs", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    const auto& params = proc.getParameters();
    CHECK (params.size() == 247); // 70 of v1 + 4 + 4 x 10 adaptive (v2) + 4 x 2 (v3) + 4 focus + 7 dynamics + 56 ranges + 56 placements (v4) + 2 character (v5)
    REQUIRE (params.size() >= 247);
    CHECK (dynamic_cast<juce::RangedAudioParameter*> (params[244])->getParameterID() == "r31_31"); // 0.5.0 ended here
    CHECK (dynamic_cast<juce::RangedAudioParameter*> (params[245])->getParameterID() == "character");
    CHECK (dynamic_cast<juce::RangedAudioParameter*> (params[246])->getParameterID() == "drive");
    // New parameters are appended: every earlier index is the one 0.4.0 had.
    REQUIRE (params.size() >= 123);
    CHECK (dynamic_cast<juce::RangedAudioParameter*> (params[121])->getParameterID() == "a4_source");
    CHECK (dynamic_cast<juce::RangedAudioParameter*> (params[122])->getParameterID() == "a1_focus");
    std::set<juce::String> ids;
    for (auto* p : params)
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            ids.insert (r->getParameterID());
    CHECK (ids.size() == (size_t) params.size());
    for (const char* id : { "layout", "mode", "scale", "width", "hpOn", "hpFreq", "hpSlope", "lpOn", "lpFreq", "lpSlope",
                            "inputGain", "outputGain", "stereo", "bypass", "g10_01", "g10_10", "g15_15", "g31_01", "g31_31",
                            "phase", "linQuality", "gainComp", "gainCompWeight", "a1_on", "a1_freq", "a4_sens", "a1_stereo",
                            "a4_source", "a1_focus", "a4_focus", "dynOn", "dynDetect", "dynSource", "d10_01", "d15_15", "d31_31", "r10_01", "r31_31",
                            "character", "drive" })
        CHECK (ids.count (id) == 1);
    CHECK (proc.getBypassParameter() != nullptr);
}

TEST_CASE ("Default state is a bit-exact pass-through with zero latency", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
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
    // Sidechain: mono or stereo, nothing wider.
    l.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (1) = juce::AudioChannelSet::mono();
    CHECK (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (1) = juce::AudioChannelSet::create5point1();
    CHECK_FALSE (proc.checkBusesLayoutSupported (l));
}

TEST_CASE ("State survives a save / restore cycle", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    auto& sa = a.getValueTreeState();
    setParam (sa, "layout", 0.0f);
    setParam (sa, "mode", 2.0f);
    setParam (sa, "g10_04", 7.5f);
    setParam (sa, "g31_20", -4.2f);
    setParam (sa, "hpOn", 1.0f);
    setParam (sa, "hpFreq", 85.0f);
    setParam (sa, "stereo", 2.0f);
    juce::MemoryBlock data;
    a.getStateInformation (data);
    b.setStateInformation (data.getData(), (int) data.getSize());
    auto& sb = b.getValueTreeState();
    CHECK (getParam (sb, "layout") == 0.0f);
    CHECK (getParam (sb, "mode") == 2.0f);
    CHECK (getParam (sb, "g10_04") == Approx (7.5f).margin (1.0e-4));
    CHECK (getParam (sb, "g31_20") == Approx (-4.2f).margin (1.0e-4));
    CHECK (getParam (sb, "hpOn") == 1.0f);
    CHECK (getParam (sb, "hpFreq") == Approx (85.0f).margin (0.01));
    CHECK (getParam (sb, "stereo") == 2.0f);
}

TEST_CASE ("Changing layout carries the curve over through the target interpolation", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    for (int b = 0; b < 31; ++b)
        setParam (s, params::bandId (dsp::LayoutId::Third31, b), (float) std::round (6.0 * std::sin (b * 0.4) * 10.0) / 10.0f);
    params::convertCurve (s, dsp::LayoutId::Third31, dsp::LayoutId::Octave10);

    dsp::EqParameters p;
    p.layout = dsp::LayoutId::Third31;
    for (int b = 0; b < 31; ++b)
        p.gains[2][(size_t) b] = getParam (s, params::bandId (dsp::LayoutId::Third31, b));
    const auto& oct = dsp::bandLayout (dsp::LayoutId::Octave10);
    for (int b = 0; b < 10; ++b)
        CHECK (getParam (s, params::bandId (dsp::LayoutId::Octave10, b))
               == Approx (dsp::targetCurveDb (p, oct.centreHz[(size_t) b])).margin (0.051)); // 0.1 dB parameter steps
}

TEST_CASE ("Parameter changes can be undone and redone", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto& undo = proc.getUndoManager();
    undo.beginNewTransaction();
    setParam (s, "g31_10", 5.0f);
    (void) s.copyState(); // flushes parameter values into the state tree (the editor's message loop does this on a timer)
    undo.beginNewTransaction();
    CHECK (getParam (s, "g31_10") == Approx (5.0f).margin (1.0e-4));
    CHECK (undo.undo());
    CHECK (getParam (s, "g31_10") == Approx (0.0f).margin (1.0e-4));
    CHECK (undo.redo());
    CHECK (getParam (s, "g31_10") == Approx (5.0f).margin (1.0e-4));
}

TEST_CASE ("The processor applies the parameter curve (impulse response check)", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "g31_18", 9.0f); // 1.26 kHz band
    proc.setPlayConfigDetails (1, 1, 48000.0, 4096);
    proc.prepareToPlay (48000.0, 4096);
    juce::AudioBuffer<float> buffer (1, 4096);
    juce::MidiBuffer midi;
    // Sine at the band centre: Precision mode must give +9 dB there.
    const double f = dsp::bandLayout (dsp::LayoutId::Third31).centreHz[17];
    double inPow = 0.0, outPow = 0.0;
    for (int b = 0; b < 30; ++b)
    {
        for (int i = 0; i < 4096; ++i)
            buffer.setSample (0, i, (float) (0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * f * (b * 4096 + i) / 48000.0)));
        juce::AudioBuffer<float> in;
        in.makeCopyOf (buffer);
        proc.processBlock (buffer, midi);
        if (b >= 10)
            for (int i = 0; i < 4096; ++i)
            {
                inPow += in.getSample (0, i) * in.getSample (0, i);
                outPow += buffer.getSample (0, i) * buffer.getSample (0, i);
            }
    }
    CHECK (10.0 * std::log10 (outPow / inPow) == Approx (9.0).margin (0.02));
}

TEST_CASE ("Linear phase reports its latency to the host and keeps the curve", "[plugin][linear]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "phase", 1.0f);
    setParam (s, "linQuality", 0.0f); // Standard
    setParam (s, "g31_18", 9.0f);
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    const int latency = proc.getLatencySamples();
    CHECK (latency == 4096 / 2);
    CHECK (proc.latencyForCurrentParameters() == latency);
    // A sine at the band centre comes out +9 dB, delayed by the latency.
    const double f = dsp::bandLayout (dsp::LayoutId::Third31).centreHz[17];
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    std::vector<float> in, out;
    for (int b = 0; b < 60; ++b)
    {
        for (int i = 0; i < 512; ++i)
        {
            const float v = (float) (0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * f * (b * 512 + i) / 48000.0));
            buffer.setSample (0, i, v);
            buffer.setSample (1, i, v);
            in.push_back (v);
        }
        proc.runServiceOnce();
        proc.processBlock (buffer, midi);
        for (int i = 0; i < 512; ++i)
            out.push_back (buffer.getSample (0, i));
    }
    double inPow = 0.0, outPow = 0.0;
    for (size_t n = 20000; n < out.size(); ++n)
    {
        outPow += (double) out[n] * out[n];
        inPow += (double) in[n - (size_t) latency] * in[n - (size_t) latency];
    }
    CHECK (10.0 * std::log10 (outPow / inPow) == Approx (9.0).margin (0.05));
}

TEST_CASE ("Version 1 states load with the defaults of the new settings", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    setParam (a.getValueTreeState(), "g31_05", 4.0f);
    juce::MemoryBlock data;
    a.getStateInformation (data);
    // Turn it into a version-1 file: no version 2 parameters, stateVersion 1.
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    tree.setProperty ("stateVersion", 1, nullptr);
    for (int i = tree.getNumChildren(); --i >= 0;)
    {
        const auto id = tree.getChild (i).getProperty ("id").toString();
        if (id == "phase" || id == "gainComp" || id.startsWith ("a1_") || tree.getChild (i).hasType ("ABC"))
            tree.removeChild (i, nullptr);
    }
    juce::MemoryBlock v1;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), v1);
    auto& sb = b.getValueTreeState();
    setParam (sb, "phase", 1.0f);
    setParam (sb, "a1_on", 1.0f);
    b.setStateInformation (v1.getData(), (int) v1.getSize());
    CHECK (getParam (sb, "g31_05") == Approx (4.0f).margin (1.0e-4));
    CHECK (getParam (sb, "phase") == 0.0f);
    CHECK (getParam (sb, "a1_on") == 0.0f);
}

TEST_CASE ("A/B/C slots keep separate curves; session settings are shared", "[plugin][abc]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "g31_10", 3.0f);
    setParam (s, "phase", 1.0f);
    proc.selectSlot (1); // B starts as a copy of A
    CHECK (getParam (s, "g31_10") == Approx (3.0f).margin (1.0e-4));
    setParam (s, "g31_10", -6.0f);
    proc.selectSlot (0);
    CHECK (getParam (s, "g31_10") == Approx (3.0f).margin (1.0e-4));
    CHECK (getParam (s, "phase") == 1.0f); // global: not part of the slots
    proc.selectSlot (1);
    CHECK (getParam (s, "g31_10") == Approx (-6.0f).margin (1.0e-4));
    proc.copySlot (1, 2);
    proc.selectSlot (2);
    CHECK (getParam (s, "g31_10") == Approx (-6.0f).margin (1.0e-4));

    // Slots and the level-match switch travel with the state.
    proc.setLevelMatched (true);
    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (other.getActiveSlot() == 2);
    CHECK (other.isLevelMatched());
    other.selectSlot (0);
    CHECK (getParam (other.getValueTreeState(), "g31_10") == Approx (3.0f).margin (1.0e-4));
}

TEST_CASE ("Loudness, adaptive and analysis data reach the GUI side", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 480);
    proc.prepareToPlay (48000.0, 480);
    proc.setAnalysisEnabled (true, true);
    juce::AudioBuffer<float> buffer (2, 480);
    juce::MidiBuffer midi;
    juce::Random rng (3);
    for (int b = 0; b < 500; ++b) // 5 s
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 480; ++i)
                buffer.setSample (c, i, 0.2f * (rng.nextFloat() - 0.5f));
        proc.processBlock (buffer, midi);
        if (b % 10 == 0)
            proc.runServiceOnce();
    }
    proc.runServiceOnce();
    const auto& m = proc.getMeters();
    CHECK (m.inMomentary.load() > -40.0f);
    CHECK (m.outShortTerm.load() == Approx (m.inShortTerm.load()).margin (0.01)); // flat curve
    double seconds = 0.0;
    (void) proc.getProblems (seconds);
    CHECK (seconds > 3.0);
    for (const auto& c : proc.getResonanceCandidates()) // white noise: nothing worth suggesting
    {
        INFO ("candidate " << c.frequency << " Hz, confidence " << c.confidence);
        CHECK (c.confidence < 0.6);
    }
}

TEST_CASE ("Version 2 states load with the defaults of the version 3 settings", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    setParam (a.getValueTreeState(), "a2_freq", 5000.0f);
    juce::MemoryBlock data;
    a.getStateInformation (data);
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    tree.setProperty ("stateVersion", 2, nullptr);
    for (int i = tree.getNumChildren(); --i >= 0;)
    {
        const auto id = tree.getChild (i).getProperty ("id").toString();
        if (id.endsWith ("_stereo") || id.endsWith ("_source") || tree.getChild (i).hasType ("MATCH"))
            tree.removeChild (i, nullptr);
    }
    juce::MemoryBlock v2;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), v2);
    auto& sb = b.getValueTreeState();
    setParam (sb, "a1_stereo", 2.0f);
    setParam (sb, "a1_source", 1.0f);
    b.setStateInformation (v2.getData(), (int) v2.getSize());
    CHECK (getParam (sb, "a2_freq") == Approx (5000.0f).margin (0.5f));
    CHECK (getParam (sb, "a1_stereo") == 0.0f);
    CHECK (getParam (sb, "a1_source") == 0.0f);
}

TEST_CASE ("A/B/C morph blends the stored slots without changing them; store keeps a blend", "[plugin][abc]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "g31_10", 0.0f);
    setParam (s, "mode", 0.0f); // Classic
    proc.selectSlot (1);
    setParam (s, "g31_10", 12.0f);
    setParam (s, "mode", 2.0f); // Musical
    proc.selectSlot (0);

    proc.beginMorph();
    proc.morphTo (0.5);
    CHECK (getParam (s, "g31_10") == Approx (6.0f).margin (0.01f));
    proc.morphTo (0.4);
    CHECK (getParam (s, "mode") == 0.0f); // discrete: switches at the midpoint
    proc.morphTo (0.6);
    CHECK (getParam (s, "mode") == 2.0f);
    proc.endMorph();
    CHECK (proc.isLiveBlend());

    // The blend is not written over the active slot.
    proc.selectSlot (1);
    CHECK (getParam (s, "g31_10") == Approx (12.0f).margin (1.0e-3));
    proc.selectSlot (0);
    CHECK (getParam (s, "g31_10") == Approx (0.0f).margin (1.0e-3));

    // Landing on a slot makes it active; storing a blend puts it in a slot.
    proc.morphTo (1.0);
    proc.endMorph();
    CHECK (proc.getActiveSlot() == 1);
    CHECK_FALSE (proc.isLiveBlend());
    proc.morphTo (0.25);
    proc.endMorph();
    CHECK (proc.isLiveBlend());
    proc.storeToSlot (2);
    CHECK (proc.getActiveSlot() == 2);
    CHECK_FALSE (proc.isLiveBlend());
    proc.selectSlot (0);
    proc.selectSlot (2);
    CHECK (getParam (s, "g31_10") == Approx (3.0f).margin (0.01f));

    // An edit after a morph makes the live curve the active slot's curve again.
    proc.morphTo (1.5);
    proc.endMorph();
    CHECK (proc.isLiveBlend());
    setParam (s, "g31_11", 2.0f);
    CHECK_FALSE (proc.isLiveBlend());
}

namespace
{
void processStereo (ZygoteEqProcessor& proc, juce::AudioBuffer<float>& buffer, int blocks,
                    const std::function<void (juce::AudioBuffer<float>&, int)>& fill)
{
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        fill (buffer, b);
        proc.processBlock (buffer, midi);
        if (b % 8 == 0)
            proc.runServiceOnce();
    }
    proc.runServiceOnce();
}
} // namespace

TEST_CASE ("Match EQ: captures, apply to the sliders through ZPBA, state round trip", "[plugin][match]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    setParam (s, "mode", 0.0f); // Classic: apply switches to Precision
    juce::AudioBuffer<float> buffer (2, 512);
    juce::Random rng (11);
    zygote::eq::dsp::Biquad shelf;
    shelf.setCoefficients (zygote::eq::dsp::design::lowShelfBilinear (150.0, 0.7071, 6.0, 48000.0));
    // Reference: white noise with +6 dB below about 150 Hz; source: plain white noise.
    proc.setMatchCapture (true, false, false);
    processStereo (proc, buffer, 1000, [&] (juce::AudioBuffer<float>& buf, int) {
        for (int i = 0; i < 512; ++i)
        {
            const float v = (float) shelf.process (0.2 * (rng.nextFloat() - 0.5f));
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }
    });
    proc.setMatchCapture (false, false, true);
    processStereo (proc, buffer, 1000, [&] (juce::AudioBuffer<float>& buf, int) {
        for (int i = 0; i < 512; ++i)
        {
            const float v = 0.2f * (rng.nextFloat() - 0.5f);
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }
    });
    proc.setMatchCapture (false, false, false);
    const auto spectra = proc.getMatchSpectra();
    INFO ("captured " << spectra.referenceSeconds << " s reference, " << spectra.sourceSeconds << " s source");
    REQUIRE (spectra.referenceSeconds > 9.5);
    REQUIRE (spectra.sourceSeconds > 9.5);
    REQUIRE (proc.applyMatch ({}));
    CHECK (getParam (s, "mode") == 1.0f); // Precision
    // Low sliders (31.5, 40, 50 Hz) against high ones (2 - 5 kHz), compared with the shelf itself.
    auto mean = [&] (std::initializer_list<int> bands) {
        double sum = 0.0;
        for (int b : bands)
            sum += getParam (s, "g31_" + juce::String (b).paddedLeft ('0', 2));
        return sum / (double) bands.size();
    };
    auto shelfDb = [&] (std::initializer_list<double> freqs) {
        double sum = 0.0;
        for (double f : freqs)
            sum += 20.0 * std::log10 (std::abs (shelf.coefficients().response (2.0 * juce::MathConstants<double>::pi * f / 48000.0)));
        return sum / (double) freqs.size();
    };
    const double measured = mean ({ 3, 4, 5 }) - mean ({ 21, 22, 23, 24, 25 });
    const double expected = shelfDb ({ 31.5, 40.0, 50.0 }) - shelfDb ({ 2000.0, 2500.0, 3150.0, 4000.0, 5000.0 });
    INFO ("low minus high sliders " << measured << " dB, shelf " << expected << " dB");
    CHECK (measured == Approx (expected).margin (0.75));

    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    const auto restored = other.getMatchSpectra();
    CHECK (restored.referenceSeconds == Approx (spectra.referenceSeconds));
    CHECK (restored.sourceSeconds == Approx (spectra.sourceSeconds));
    for (size_t b = 0; b < restored.reference.size(); ++b)
        CHECK (restored.reference[b] == Approx (spectra.reference[b]).epsilon (1.0e-6).margin (1.0e-30));
}

TEST_CASE ("Sidechain bus drives an adaptive band set to sidechain detection", "[plugin][sidechain]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.outputBuses.add (juce::AudioChannelSet::stereo());
    REQUIRE (proc.setBusesLayout (l));
    proc.prepareToPlay (48000.0, 480);
    auto& s = proc.getValueTreeState();
    setParam (s, "a1_on", 1.0f);
    setParam (s, "a1_freq", 2000.0f);
    setParam (s, "a1_detect", 1.0f); // absolute
    setParam (s, "a1_thresh", -40.0f);
    setParam (s, "a1_range", 9.0f);
    setParam (s, "a1_source", 1.0f); // sidechain
    juce::AudioBuffer<float> buffer (4, 480);
    juce::Random rng (3);
    long n = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        processStereo (proc, buffer, 200, [&] (juce::AudioBuffer<float>& buf, int) {
            for (int i = 0; i < 480; ++i, ++n)
            {
                const float main = 0.1f * (rng.nextFloat() - 0.5f);
                const float side = pass == 1 ? (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 2000.0 * (double) n / 48000.0)) : 0.0f;
                buf.setSample (0, i, main);
                buf.setSample (1, i, main);
                buf.setSample (2, i, side);
                buf.setSample (3, i, side);
            }
        });
        const float gain = proc.getMeters().adaptiveGainDb[0].load();
        INFO ("pass " << pass << ": adaptive gain " << gain << " dB");
        if (pass == 0)
            CHECK (gain == 0.0f);
        else
            CHECK (gain == Approx (-9.0f).margin (0.1f));
    }
    CHECK (proc.getMeters().sidechainPresent.load());
}

namespace
{
/** A synthetic mouse event on a component (position in its own coordinates). */
juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> p, juce::ModifierKeys mods, juce::Point<float> down, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, mods, juce::MouseInputSource::defaultPressure,
                             juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &c, &c, now, down, now, 1,
                             dragged);
}
} // namespace

TEST_CASE ("Editor: a drawn stroke sets the faders it crosses; the morph strip blends the slots", "[plugin][gui]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ZygoteEqEditor*> (base.get());
    REQUIRE (editor != nullptr);
    editor->setSize (1280, 860);
    editor->refreshFromProcessor();

    SECTION ("draw: a horizontal stroke in the upper half sets every crossed fader to the same boost, as one undo step")
    {
        auto* display = editor->findChildWithID ("display");
        REQUIRE (display != nullptr);
        editor->setDrawMode (true);
        const float y = (float) display->getHeight() * 0.3f;
        const juce::Point<float> start (2.0f, y), end ((float) display->getWidth() - 2.0f, y);
        const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        proc.getUndoManager().beginNewTransaction();
        display->mouseDown (mouseAt (*display, start, mods, start, false));
        for (int i = 1; i <= 20; ++i)
        {
            const auto p = start + (end - start) * ((float) i / 20.0f);
            display->mouseDrag (mouseAt (*display, p, mods, start, true));
        }
        display->mouseUp (mouseAt (*display, end, {}, start, true));
        (void) s.copyState(); // flushes the parameter values into the state tree (a timer does it in a host)
        const float first = getParam (s, "g31_01");
        INFO ("drawn value " << first << " dB");
        CHECK (first > 3.0f);
        for (int b = 1; b <= 31; ++b)
            CHECK (getParam (s, "g31_" + juce::String (b).paddedLeft ('0', 2)) == Approx (first).margin (0.051f));
        REQUIRE (proc.getUndoManager().undo());
        for (int b = 1; b <= 31; ++b)
            CHECK (getParam (s, "g31_" + juce::String (b).paddedLeft ('0', 2)) == 0.0f);
    }
    SECTION ("morph strip: dragging to the middle between A and B blends their curves")
    {
        setParam (s, "g31_10", 0.0f);
        proc.selectSlot (1);
        setParam (s, "g31_10", 10.0f);
        proc.selectSlot (0);
        editor->resized();
        auto* strip = editor->findChildWithID ("morph");
        REQUIRE (strip != nullptr);
        const float a = 17.0f, b = 17.0f + ((float) strip->getWidth() - 34.0f) * 0.5f;
        const juce::Point<float> start (a, 3.0f), middle ((a + b) * 0.5f, 3.0f);
        const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        strip->mouseDown (mouseAt (*strip, start, mods, start, false));
        strip->mouseDrag (mouseAt (*strip, middle, mods, start, true));
        strip->mouseUp (mouseAt (*strip, middle, {}, start, true));
        INFO ("blend " << getParam (s, "g31_10") << " dB at position " << proc.getMorphPosition());
        CHECK (proc.getMorphPosition() == Approx (0.5).margin (0.03));
        CHECK (getParam (s, "g31_10") == Approx (5.0f).margin (0.3f));
        CHECK (proc.isLiveBlend());
    }
    base.reset();
}

TEST_CASE ("Plug-in processBlock cost with a flat curve (measurement)", "[.perf]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    for (int variant = 0; variant < 2; ++variant)
    {
        ZygoteEqProcessor proc;
        proc.setPlayConfigDetails (2, 2, 48000.0, 256);
        proc.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        juce::Random rng (1);
        double best = 1.0e9;
        for (int run = 0; run < 3; ++run)
        {
            double seconds = 0.0;
            for (int b = 0; b < 48000 * 10 / 256; ++b)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 256; ++i)
                        buffer.setSample (c, i, rng.nextFloat() - 0.5f);
                const auto t0 = std::chrono::steady_clock::now();
                proc.processBlock (buffer, midi);
                seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                if (variant == 1)
                    (void) proc.getMeters().inputRmsDb.load();
            }
            best = std::min (best, seconds);
        }
        WARN ("processBlock flat, " << (variant == 0 ? "first instance" : "second instance") << ": " << 100.0 * best / 10.0 << " % of a core");
    }
}

TEST_CASE ("Detector focus: new instances focused; sessions and presets from before 0.5.0 load wide", "[plugin][adaptive]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    CHECK (getParam (a.getValueTreeState(), "a1_focus") == 1.0f); // Focused
    // A version 3 session (0.4.0): no focus parameter.
    juce::MemoryBlock data;
    a.getStateInformation (data);
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    tree.setProperty ("stateVersion", 3, nullptr);
    for (int i = tree.getNumChildren(); --i >= 0;)
        if (tree.getChild (i).getProperty ("id").toString().endsWith ("_focus"))
            tree.removeChild (i, nullptr);
    juce::MemoryBlock v3;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), v3);
    b.setStateInformation (v3.getData(), (int) v3.getSize());
    for (int k = 1; k <= 4; ++k)
        CHECK (getParam (b.getValueTreeState(), "a" + juce::String (k) + "_focus") == 0.0f); // Wide
    // A current session keeps its choice.
    setParam (a.getValueTreeState(), "a2_focus", 0.0f);
    a.getStateInformation (data);
    ZygoteEqProcessor c;
    c.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (getParam (c.getValueTreeState(), "a1_focus") == 1.0f);
    CHECK (getParam (c.getValueTreeState(), "a2_focus") == 0.0f);
    // A preset without the field (every preset written before 0.5.0) loads wide.
    const juce::String preset = R"({ "schema": "zygote-eq-preset", "schemaVersion": 1, "name": "Old", "parameters": { "a1_on": true } })";
    REQUIRE (c.getPresetManager().applyJson (preset, "Old").wasOk());
    CHECK (getParam (c.getValueTreeState(), "a1_focus") == 0.0f);
    CHECK (getParam (c.getValueTreeState(), "a1_on") == 1.0f);
}

TEST_CASE ("Threshold learning collects the band's detector level and gives its percentiles", "[plugin][adaptive]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "a1_on", 1.0f);
    setParam (s, "a1_detect", 1.0f); // absolute: dBFS
    setParam (s, "a1_range", 0.0f);  // learn without acting
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    proc.startLearning (0, 2.0);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    juce::Random rng (3);
    for (int blk = 0; blk < 48000 * 3 / 512; ++blk)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, 0.2f * (rng.nextFloat() - 0.5f));
        proc.processBlock (buffer, midi);
    }
    const auto st = proc.getLearnStatus();
    CHECK (st.band == 0);
    CHECK (st.progress == 1.0f);
    const double p10 = proc.learnedPercentileDb (0.10), p90 = proc.learnedPercentileDb (0.90);
    INFO ("P10 " << p10 << " dBFS, P90 " << p90 << " dBFS");
    CHECK (std::isfinite (p10));
    CHECK (p90 >= p10);
    CHECK (p90 < -10.0);  // white noise at -21 dBFS RMS, a 200 Hz band at Q 4 reads far below
    CHECK (p10 > -80.0);
    proc.cancelLearning();
    CHECK (proc.getLearnStatus().band == -1);
}

TEST_CASE ("Dynamic faders: sessions and presets from before 0.5.0 load with dynamics off", "[plugin][dynamics]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    juce::MemoryBlock data;
    a.getStateInformation (data);
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    tree.setProperty ("stateVersion", 3, nullptr);
    for (int i = tree.getNumChildren(); --i >= 0;)
        if (params::isDynamicParameter (tree.getChild (i).getProperty ("id").toString()))
            tree.removeChild (i, nullptr);
    juce::MemoryBlock v3;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), v3);
    auto& sb = b.getValueTreeState();
    setParam (sb, "dynOn", 1.0f);
    setParam (sb, "d31_17", -6.0f);
    b.setStateInformation (v3.getData(), (int) v3.getSize());
    CHECK (getParam (sb, "dynOn") == 0.0f);
    CHECK (getParam (sb, "d31_17") == 0.0f);
    // A preset without them: off as well (defaults).
    setParam (sb, "dynOn", 1.0f);
    setParam (sb, "d31_17", -6.0f);
    const juce::String preset = R"({ "schema": "zygote-eq-preset", "schemaVersion": 1, "name": "Old", "parameters": { "g31_17": 3.0 } })";
    REQUIRE (b.getPresetManager().applyJson (preset, "Old").wasOk());
    CHECK (getParam (sb, "dynOn") == 0.0f);
    CHECK (getParam (sb, "d31_17") == 0.0f);
    // The current format keeps them.
    setParam (sb, "dynOn", 1.0f);
    setParam (sb, "d31_17", -6.0f);
    b.getStateInformation (data);
    ZygoteEqProcessor c;
    c.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (getParam (c.getValueTreeState(), "dynOn") == 1.0f);
    CHECK (getParam (c.getValueTreeState(), "d31_17") == Approx (-6.0f));
}

TEST_CASE ("Editor snapshots of every page (manual look, PNG in the build folder)", "[.snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "dynOn", 1.0f);
    for (int b : { 8, 17, 25 })
        setParam (s, "d31_" + juce::String (b).paddedLeft ('0', 2), b == 25 ? 4.0f : -6.0f);
    setParam (s, "g31_17", 3.0f);
    setParam (s, "r31_17", 2.0f); // Mid
    setParam (s, "g31_24", -4.0f);
    setParam (s, "r31_24", 3.0f); // Side
    std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ZygoteEqEditor*> (base.get());
    REQUIRE (editor != nullptr);
    editor->setSize (1280, 860);
    editor->refreshFromProcessor();
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("snapshots");
    dir.createDirectory();
    for (int page = 0; page < 5; ++page)
    {
        editor->showPage (page);
        editor->refreshFromProcessor();
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out (dir.getChildFile ("page" + juce::String (page) + ".png"));
        REQUIRE (out.openedOk());
        out.setPosition (0);
        out.truncate();
        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (image, out));
    }
    // Phase and group delay views (0.6.0), with a high-pass in the curve.
    setParam (s, "hpOn", 1.0f);
    setParam (s, "hpFreq", 60.0f);
    editor->showPage (0);
    editor->refreshFromProcessor();
    auto* display = dynamic_cast<ui::ResponseDisplay*> (editor->findChildWithID ("display"));
    REQUIRE (display != nullptr);
    for (int view = 0; view < 2; ++view)
    {
        auto o = display->getOptions();
        o.showPhase = view == 0;
        o.showGroupDelay = view == 1;
        display->setOptions (o);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out (dir.getChildFile (view == 0 ? "phase.png" : "groupdelay.png"));
        REQUIRE (out.openedOk());
        out.setPosition (0);
        out.truncate();
        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (image, out));
    }
}

TEST_CASE ("Masking: instances publish their output spectrum while an editor watches", "[plugin][masking]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    auto& registry = MaskingRegistry::instance();
    // Each sees the other, published or not (for the menu).
    const auto seen = registry.others (a.getMaskingId(), 0.0, false);
    CHECK (std::any_of (seen.begin(), seen.end(), [&b] (const MaskingRegistry::Entry& e) { return e.id == b.getMaskingId(); }));
    b.updateTrackProperties ({ juce::String ("Bass"), std::nullopt });
    MaskingRegistry::Entry entry;
    REQUIRE (registry.find (b.getMaskingId(), entry));
    CHECK (entry.name == "Bass");
    // With a viewer, b's output spectrum is analysed by its service thread and published.
    registry.addViewer();
    b.setPlayConfigDetails (2, 2, 48000.0, 512);
    b.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    for (int blk = 0; blk < 200; ++blk)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 250.0 * (blk * 512 + i) / 48000.0));
        b.processBlock (buffer, midi);
    }
    bool published = false;
    for (int wait = 0; wait < 750 && ! published; ++wait) // up to 15 s: a low-priority thread on a loaded machine
    {
        juce::Thread::sleep (20);
        published = registry.find (b.getMaskingId(), entry) && entry.hasSpectrum;
    }
    registry.removeViewer();
    REQUIRE (published);
    // The 250 Hz tone dominates its band (k = 6 log2 (250 / 20) = 21.9).
    CHECK (entry.db[22] > entry.db[40] + 20.0f);
}

TEST_CASE ("MIDI learn: a controller drives the learned parameter; mappings survive the session", "[plugin][midi]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 256);
    proc.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buffer (2, 256);
    buffer.clear();
    proc.startMidiLearn ("g31_17");
    CHECK (proc.midiLearnTarget() == "g31_17");
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (3, 21, 64), 0);
    proc.processBlock (buffer, midi);
    CHECK (midi.isEmpty());
    CHECK (proc.midiLearnTarget().isEmpty());
    CHECK (proc.midiKeyFor ("g31_17") == 2 * 128 + 21);
    // Now the controller moves the fader (applied on the message thread).
    midi.addEvent (juce::MidiMessage::controllerEvent (3, 21, 127), 0);
    proc.processBlock (buffer, midi);
    proc.applyMidiChanges();
    CHECK (getParam (proc.getValueTreeState(), "g31_17") == Approx (dsp::kMaxSliderDb).margin (0.05));
    midi.addEvent (juce::MidiMessage::controllerEvent (3, 21, 0), 0);
    proc.processBlock (buffer, midi);
    proc.applyMidiChanges();
    CHECK (getParam (proc.getValueTreeState(), "g31_17") == Approx (-dsp::kMaxSliderDb).margin (0.05));
    // Saved with the session.
    juce::MemoryBlock data;
    proc.getStateInformation (data);
    ZygoteEqProcessor other;
    other.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (other.midiKeyFor ("g31_17") == 2 * 128 + 21);
    other.forgetMidi ("g31_17");
    CHECK (other.midiKeyFor ("g31_17") == -1);
}

TEST_CASE ("Preset browser: search, tags, preview and cancel back to the exact values", "[plugin][presets][browser]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    setParam (s, "g31_12", 4.5f);
    setParam (s, "a2_on", 1.0f);
    std::vector<float> before;
    for (auto* p : proc.getParameters())
        before.push_back (s.getRawParameterValue (dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID())->load());
    ui::PresetBrowser browser (proc.getPresetManager(), s);
    browser.open();
    const auto total = browser.visiblePresets().size();
    REQUIRE (total >= 189);
    browser.setSearchText ("vocal");
    REQUIRE (! browser.visiblePresets().empty());
    CHECK (browser.visiblePresets().size() < total);
    browser.setSearchText ("");
    browser.setTag ("Adaptive");
    CHECK (browser.visiblePresets().size() >= 24);
    CHECK (browser.visiblePresets().size() < total);
    browser.preview (0);
    auto raw = [&] (int i) { return s.getRawParameterValue (dynamic_cast<juce::RangedAudioParameter*> (proc.getParameters()[i])->getParameterID())->load(); };
    bool changed = false;
    for (int i = 0; i < (int) before.size(); ++i)
        changed = changed || raw (i) != before[(size_t) i];
    CHECK (changed);
    browser.cancel();
    for (int i = 0; i < (int) before.size(); ++i)
        CHECK (raw (i) == before[(size_t) i]);
}

TEST_CASE ("Choices appended in 0.6.0 keep the older normalised values; natural phase reports 64 samples", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    auto& s = proc.getValueTreeState();
    auto* phase = s.getParameter ("phase");
    auto* quality = s.getParameter ("linQuality");
    REQUIRE (phase != nullptr);
    REQUIRE (quality != nullptr);
    // Older normalised values: Minimum 0, Linear 1; Standard 0, High 1/3, Max 2/3, Ultra 1 (automation recorded
    // with 0.5.0 and earlier keeps its meaning).
    CHECK (phase->convertFrom0to1 (0.0f) == 0.0f);
    CHECK (phase->convertFrom0to1 (1.0f) == 1.0f);
    CHECK (phase->convertFrom0to1 (0.5f) == 2.0f);
    CHECK (phase->getText (0.5f, 64) == "Natural Phase");
    CHECK (phase->getText (1.0f, 64) == "Linear Phase");
    CHECK (phase->getDefaultValue() == 0.0f);
    CHECK (quality->convertFrom0to1 (0.0f) == 0.0f);
    CHECK (quality->convertFrom0to1 (1.0f / 3.0f) == 1.0f);
    CHECK (quality->convertFrom0to1 (2.0f / 3.0f) == 2.0f);
    CHECK (quality->convertFrom0to1 (1.0f) == 3.0f);
    CHECK (quality->getDefaultValue() == Approx (1.0f / 3.0f));
    CHECK (quality->getText (quality->convertTo0to1 (6.0f), 64) == "Lowest");
    // A host steps a discrete parameter on k / (steps - 1): every step is another choice, and every choice is a step.
    for (auto* prm : { phase, quality })
    {
        std::set<int> seen;
        const int steps = prm->getNumSteps();
        CHECK (steps == prm->getAllValueStrings().size());
        for (int k = 0; k < steps; ++k)
            seen.insert (juce::roundToInt (prm->convertFrom0to1 ((float) k / (float) (steps - 1))));
        CHECK ((int) seen.size() == steps);
        for (int i = 0; i < steps; ++i)
            CHECK (juce::roundToInt (prm->convertFrom0to1 (prm->convertTo0to1 ((float) i))) == i);
    }
    CHECK (getParam (s, "phase") == 0.0f);
    CHECK (getParam (s, "linQuality") == 1.0f);
    // Natural phase: 64 samples at 48 kHz, whatever the quality; linear phase Lowest: 256.
    setParam (s, "phase", 2.0f);
    proc.prepareToPlay (48000.0, 512);
    CHECK (proc.getLatencySamples() == 64);
    proc.releaseResources();
    setParam (s, "phase", 1.0f);
    setParam (s, "linQuality", 6.0f);
    proc.prepareToPlay (48000.0, 512);
    CHECK (proc.getLatencySamples() == 256);
    proc.releaseResources();
}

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
    // The front pair comes first (it drives the displays and the gain compensation).
    const auto s51 = juce::AudioChannelSet::create5point1();
    const auto g51 = ZygoteEqProcessor::channelGroupsFor (s51);
    CHECK (g51[0].count == 2);
    CHECK (g51[0].channel[0] == s51.getChannelIndexForType (T::left));
    CHECK (g51[0].channel[1] == s51.getChannelIndexForType (T::right));
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::LFE) == 0.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::leftSurround) == 1.41);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::leftSurroundRear) == 1.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::centre) == 1.0);
    CHECK (ZygoteEqProcessor::loudnessWeightFor (T::topFrontLeft) == 1.0);
}

namespace
{
/** Runs `blocks` blocks of every channel of `buffer`, filled by `fill` before each block. */
void processAll (ZygoteEqProcessor& proc, juce::AudioBuffer<float>& buffer, int blocks,
                 const std::function<void (juce::AudioBuffer<float>&, int)>& fill)
{
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        fill (buffer, b);
        proc.processBlock (buffer, midi);
    }
}
} // namespace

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
    auto& s = proc.getValueTreeState();
    setParam (s, "g31_20", 9.0f); // 1.6 kHz
    setParam (s, "g31_08", -6.0f); // 100 Hz
    proc.prepareToPlay (48000.0, 480);
    CHECK (proc.getNumChannelGroups() == 7);
    const int n = set.size();
    juce::AudioBuffer<float> buffer (n, 480);
    juce::Random rng (11);
    std::vector<float> noise (480);
    // The same signal on every channel: every output channel equals the front left one.
    double worst = 0.0, change = 0.0;
    processAll (proc, buffer, 40, [&] (juce::AudioBuffer<float>& b, int) {
        for (auto& v : noise)
            v = 0.2f * (rng.nextFloat() - 0.5f);
        for (int c = 0; c < n; ++c)
            b.copyFrom (c, 0, noise.data(), 480);
    });
    for (int c = 1; c < n; ++c)
        for (int i = 0; i < 480; ++i)
            worst = std::max (worst, (double) std::abs (buffer.getSample (c, i) - buffer.getSample (0, i)));
    for (int i = 0; i < 480; ++i)
        change = std::max (change, (double) std::abs (buffer.getSample (0, i) - noise[(size_t) i]));
    CHECK (worst < 1.0e-6);
    CHECK (change > 1.0e-3); // the curve acts

    // A fader placed on the side signal: with the same signal in every channel nothing changes anywhere
    // (the pairs have no side signal, the lone channels are not part of it).
    setParam (s, "g31_08", 0.0f);
    setParam (s, "r31_20", 3.0f); // Side
    double sideWorst = 0.0;
    processAll (proc, buffer, 60, [&] (juce::AudioBuffer<float>& b, int) {
        for (auto& v : noise)
            v = 0.2f * (rng.nextFloat() - 0.5f);
        for (int c = 0; c < n; ++c)
            b.copyFrom (c, 0, noise.data(), 480);
    });
    for (int c = 0; c < n; ++c)
        for (int i = 0; i < 480; ++i)
            sideWorst = std::max (sideWorst, (double) std::abs (buffer.getSample (c, i) - noise[(size_t) i]));
    CHECK (sideWorst < 1.0e-5);

    // Linear phase: one latency for the bus, every channel aligned.
    setParam (s, "r31_20", 0.0f);
    setParam (s, "phase", 1.0f);
    setParam (s, "linQuality", 0.0f); // Standard: 2048 samples
    proc.prepareToPlay (48000.0, 480);
    CHECK (proc.getLatencySamples() == 2048);
    int at = 0;
    std::vector<int> peakAt ((size_t) n, -1);
    std::vector<float> peak ((size_t) n, 0.0f);
    processAll (proc, buffer, 20, [&] (juce::AudioBuffer<float>& b, int block) {
        if (block > 0)
            for (int c = 0; c < n; ++c)
                for (int i = 0; i < 480; ++i)
                    if (std::abs (b.getSample (c, i)) > peak[(size_t) c])
                    {
                        peak[(size_t) c] = std::abs (b.getSample (c, i));
                        peakAt[(size_t) c] = at - 480 + i;
                    }
        b.clear();
        if (block == 0)
            for (int c = 0; c < n; ++c)
                b.setSample (c, 0, 1.0f);
        at += 480;
    });
    for (int c = 0; c < n; ++c)
    {
        INFO ("channel " << c);
        CHECK (peakAt[(size_t) c] == peakAt[0]);
        CHECK (peak[(size_t) c] == Approx (peak[0]).margin (1.0e-5));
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
        processAll (proc, buffer, 400, [&] (juce::AudioBuffer<float>& b, int) {
            b.clear();
            for (int i = 0; i < 480; ++i)
                b.setSample (ch, i, 0.2f * (rng.nextFloat() - 0.5f));
        });
        return (double) proc.getMeters().inShortTerm.load();
    };
    using T = juce::AudioChannelSet::ChannelType;
    const double left = measure (T::left), surround = measure (T::leftSurround), lfe = measure (T::LFE);
    INFO ("left " << left << " LUFS, left surround " << surround << ", LFE " << lfe);
    CHECK (surround - left == Approx (10.0 * std::log10 (1.41)).margin (0.05));
    CHECK (lfe < -60.0);
}

TEST_CASE ("Character: sessions and presets from before 0.6.0 load Clean; the current format keeps it", "[plugin][character]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor a, b;
    juce::MemoryBlock data;
    a.getStateInformation (data);
    auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    CHECK ((int) tree.getProperty ("stateVersion") == 5);
    tree.setProperty ("stateVersion", 4, nullptr);
    for (int i = tree.getNumChildren(); --i >= 0;)
    {
        const auto pid = tree.getChild (i).getProperty ("id").toString();
        if (pid == "character" || pid == "drive")
            tree.removeChild (i, nullptr);
    }
    juce::MemoryBlock v4;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), v4);
    auto& sb = b.getValueTreeState();
    setParam (sb, "character", 2.0f);
    setParam (sb, "drive", 9.0f);
    b.setStateInformation (v4.getData(), (int) v4.getSize());
    CHECK (getParam (sb, "character") == 0.0f);
    CHECK (getParam (sb, "drive") == 0.0f);
    // A preset without them: Clean as well.
    setParam (sb, "character", 3.0f);
    const juce::String preset = R"({ "schema": "zygote-eq-preset", "schemaVersion": 1, "name": "Old", "parameters": { "g31_17": 3.0 } })";
    REQUIRE (b.getPresetManager().applyJson (preset, "Old").wasOk());
    CHECK (getParam (sb, "character") == 0.0f);
    // The current format keeps them.
    setParam (sb, "character", 2.0f);
    setParam (sb, "drive", 9.0f);
    b.getStateInformation (data);
    ZygoteEqProcessor c;
    c.setStateInformation (data.getData(), (int) data.getSize());
    CHECK (getParam (c.getValueTreeState(), "character") == 2.0f);
    CHECK (getParam (c.getValueTreeState(), "drive") == Approx (9.0f));
    // Warm at 9 dB changes a loud signal and reports no latency.
    c.prepareToPlay (48000.0, 480);
    CHECK (c.getLatencySamples() == 0);
    juce::AudioBuffer<float> buffer (2, 480);
    juce::MidiBuffer midi;
    double diff = 0.0;
    for (int blk = 0; blk < 50; ++blk)
    {
        for (int i = 0; i < 480; ++i)
        {
            const float x = 0.7f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (blk * 480 + i) / 48000.0);
            buffer.setSample (0, i, x);
            buffer.setSample (1, i, x);
        }
        c.processBlock (buffer, midi);
        if (blk > 20)
            for (int i = 0; i < 480; ++i)
                diff = std::max (diff, (double) std::abs (buffer.getSample (0, i)
                                                         - 0.7f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (blk * 480 + i) / 48000.0)));
    }
    CHECK (diff > 0.01);
}

TEST_CASE ("UI size: the zoom scales the editor on top of the host scale and is remembered", "[plugin][gui]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zygote_eq_zoom_test");
    dir.deleteRecursively();
    presets::PresetManager::setRootDirectoryOverride (dir);
    {
        ZygoteEqProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ZygoteEqEditor*> (ed.get());
        REQUIRE (editor != nullptr);
        CHECK (editor->getUserZoom() == 1.0f);
        editor->setUserZoom (1.5f);
        CHECK (editor->getTransform().mat00 == Approx (1.5f));
        editor->setScaleFactor (2.0f); // the host's display scale multiplies
        CHECK (editor->getTransform().mat00 == Approx (3.0f));
        editor->setUserZoom (5.0f); // limited to 200 %
        CHECK (editor->getUserZoom() == 2.0f);
        ed.reset();
    }
    {
        ZygoteEqProcessor proc;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ZygoteEqEditor*> (ed.get());
        REQUIRE (editor != nullptr);
        CHECK (editor->getUserZoom() == 2.0f); // remembered (ui-settings.json)
        CHECK (editor->getTransform().mat00 == Approx (2.0f));
        ed.reset();
    }
    presets::PresetManager::setRootDirectoryOverride ({});
    dir.deleteRecursively();
}
