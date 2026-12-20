#include "DSP/ZPBA/EqDesign.h"
#include "PluginProcessor/PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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

TEST_CASE ("Parameter set: 70 parameters with unique stable IDs", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    const auto& params = proc.getParameters();
    CHECK (params.size() == 70);
    std::set<juce::String> ids;
    for (auto* p : params)
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            ids.insert (r->getParameterID());
    CHECK (ids.size() == (size_t) params.size());
    for (const char* id : { "layout", "mode", "scale", "width", "hpOn", "hpFreq", "hpSlope", "lpOn", "lpFreq", "lpSlope",
                            "inputGain", "outputGain", "stereo", "bypass", "g10_01", "g10_10", "g15_15", "g31_01", "g31_31" })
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
    CHECK (proc.getAnalyzerInput().available() > 0);
    CHECK (proc.getAnalyzerOutput().available() > 0);
}

TEST_CASE ("Mono and stereo layouts are supported, mismatched ones are not", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteEqProcessor proc;
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (juce::AudioChannelSet::mono());
    l.outputBuses.add (juce::AudioChannelSet::mono());
    CHECK (proc.checkBusesLayoutSupported (l));
    l.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    CHECK_FALSE (proc.checkBusesLayoutSupported (l));
    l.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    CHECK (proc.checkBusesLayoutSupported (l));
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
