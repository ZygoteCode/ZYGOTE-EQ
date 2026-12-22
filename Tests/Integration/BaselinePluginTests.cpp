// Bit-exact baselines at the plugin level: every factory preset rendered through the processor, and
// a full session state (all features on) that must sound identical after a save / load cycle.

#include "PluginProcessor/PluginProcessor.h"
#include "Support/Baseline.h"

#include <catch2/catch_test_macros.hpp>

#include <random>

using namespace zygote::eq;
using zygote::eq::test::BaselineEntry;
using zygote::eq::test::BaselineFile;

namespace
{
struct TempFolder
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("zygote_eq_baseline_" + juce::String (juce::Random::getSystemRandom().nextInt()));
    TempFolder() { presets::PresetManager::setRootDirectoryOverride (dir); }
    ~TempFolder()
    {
        presets::PresetManager::setRootDirectoryOverride ({});
        dir.deleteRecursively();
    }
};

/** Renders 1 s of a deterministic stereo signal (pink noise and tones) through the processor. */
BaselineEntry renderProcessor (ZygoteEqProcessor& proc, double seconds = 1.0)
{
    const double fs = 48000.0;
    const int block = 512, n = (int) (fs * seconds);
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::mt19937 rng (ch == 0 ? 303u : 404u);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        double b0 = 0, b1 = 0, b2 = 0;
        auto& v = ch == 0 ? l : r;
        for (int i = 0; i < n; ++i)
        {
            const double w = u (rng);
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            v[(size_t) i] = (float) (0.06 * (b0 + b1 + b2 + w * 0.1848)
                                     + 0.08 * std::sin (juce::MathConstants<double>::twoPi * (ch == 0 ? 440.0 : 5500.0) * i / fs));
        }
    }
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    for (int at = 0; at < n; at += block)
    {
        const int len = juce::jmin (block, n - at);
        buffer.setSize (2, len, false, false, true);
        for (int c = 0; c < 2; ++c)
            buffer.copyFrom (c, 0, (c == 0 ? l : r).data() + at, len);
        proc.runServiceOnce();
        proc.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            std::copy (buffer.getReadPointer (c), buffer.getReadPointer (c) + len, (c == 0 ? l : r).begin() + at);
    }
    return zygote::eq::test::summarise (l, r);
}

void prepare (ZygoteEqProcessor& proc)
{
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
}
} // namespace

TEST_CASE ("Bit-exact baselines: every factory preset renders exactly as the released version", "[baseline][presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempFolder folder;
    BaselineFile file ("preset_baseline.txt");
    ZygoteEqProcessor proc;
    auto& pm = proc.getPresetManager();
    int compared = 0;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
    {
        const auto& info = pm.getPresets()[(size_t) i];
        if (! info.factory)
            continue;
        REQUIRE (pm.load (i));
        prepare (proc); // a fresh start for every preset (no history from the previous one)
        const auto got = renderProcessor (proc);
        const std::string name = (info.category + "/" + info.name).replaceCharacter (' ', '_').toStdString();
        if (file.writing())
        {
            file.record (name, got);
            continue;
        }
        BaselineEntry want;
        if (! file.expected (name, want))
            continue;
        INFO ("preset " << name << ": rms " << got.rmsDb << " dB (baseline " << want.rmsDb << ")");
        if (BaselineFile::comparable())
        {
            CHECK (got.hash == want.hash);
            ++compared;
        }
    }
    if (! file.writing() && BaselineFile::comparable())
        CHECK (compared >= 189);
}

TEST_CASE ("A full session renders identically after a save / load cycle", "[baseline][state]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto configure = [] (ZygoteEqProcessor& proc) {
        auto& s = proc.getValueTreeState();
        auto set = [&s] (const juce::String& id, float plain) {
            auto* p = s.getParameter (id);
            REQUIRE (p != nullptr);
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
        };
        for (int b = 1; b <= 31; ++b)
            set ("g31_" + juce::String (b).paddedLeft ('0', 2), (float) (6.0 * std::sin (0.4 * b)));
        set ("mode", 3.0f); // Perceptual
        set ("hpOn", 1.0f);
        set ("hpFreq", 60.0f);
        set ("stereo", 1.0f); // Mid
        set ("a1_on", 1.0f);
        set ("a1_freq", 440.0f);
        set ("a1_thresh", 2.0f);
        set ("a2_on", 1.0f);
        set ("a2_freq", 5500.0f);
        set ("a2_detect", 1.0f);
        set ("a2_thresh", -40.0f);
        set ("a2_stereo", 2.0f); // Side
        set ("gainComp", 2.0f);
        set ("outputGain", -1.5f);
    };
    ZygoteEqProcessor a;
    configure (a);
    prepare (a);
    a.selectSlot (1);
    a.getValueTreeState().getParameter ("g31_10")->setValueNotifyingHost (
        a.getValueTreeState().getParameter ("g31_10")->convertTo0to1 (-9.0f));
    juce::MemoryBlock state;
    a.getStateInformation (state);
    prepare (a);
    const auto original = renderProcessor (a);

    ZygoteEqProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());
    prepare (b);
    const auto restored = renderProcessor (b);
    // Diagnostics: which parameter values differ after the round trip.
    for (auto* prm : a.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const float va = a.getValueTreeState().getRawParameterValue (r->getParameterID())->load();
            const float vb = b.getValueTreeState().getRawParameterValue (r->getParameterID())->load();
            if (va != vb)
            {
                auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                juce::String saved;
                for (auto* e : xml->getChildIterator())
                    if (e->getStringAttribute ("id") == r->getParameterID())
                        saved = e->getStringAttribute ("value");
                UNSCOPED_INFO ("param " << r->getParameterID() << ": " << juce::String (va, 12) << " -> " << juce::String (vb, 12) << " saved '" << saved << "'");
            }
        }
    INFO ("original rms " << original.rmsDb << " dB, restored " << restored.rmsDb << " dB");
    CHECK (restored.hash == original.hash);
    CHECK (b.getActiveSlot() == 1);
}
