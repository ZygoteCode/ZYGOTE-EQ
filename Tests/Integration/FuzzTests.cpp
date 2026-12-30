// Fuzzing of the plug-in's inputs that come from outside: saved states, preset files, parameter values,
// block sizes and sample rates. Deterministic seeds; every case must load without crashing and keep the
// output finite (and below 1e8: the largest legitimate gain, every stage at its maximum, is far below; a
// filter that went unstable would grow without bound).

#include "PluginProcessor/PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace zygote::eq;

namespace
{
bool processFinite (ZygoteEqProcessor& proc, int blocks, int blockSize, std::mt19937& rng)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    for (int b = 0; b < blocks; ++b)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                buffer.setSample (c, i, 0.5f * u (rng));
        proc.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                if (! std::isfinite (buffer.getSample (c, i)) || std::abs (buffer.getSample (c, i)) > 1.0e8f)
                    return false;
    }
    return true;
}

juce::String weirdValue (std::mt19937& rng)
{
    const char* weird[] = { "nan", "inf", "-inf", "1e308", "-1e308", "abc", "", "0", "3.5", "-0", "1e-320", "999999999" };
    return (rng() % 3 == 0) ? juce::String (weird[rng() % 12]) : juce::String ((double) (int) (rng() % 200000) / 100.0 - 1000.0);
}
} // namespace

TEST_CASE ("Fuzz: random, corrupted and out-of-range states load safely", "[fuzz]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    std::mt19937 rng (20261222u);
    ZygoteEqProcessor reference;
    for (int k = 0; k < 12; ++k)
    {
        dsp::BandSettings b;
        b.used = true;
        b.shape = static_cast<dsp::BandShape> (k % dsp::kNumBandShapes);
        b.frequency = 40.0 * std::pow (1.7, k);
        b.gainDb = k % 2 == 0 ? 6.0 : -6.0;
        b.rangeDb = k % 3 == 0 ? -5.0 : 0.0;
        reference.getBandModel().add (b);
    }
    juce::MemoryBlock valid;
    reference.getStateInformation (valid);
    const auto xmlText = juce::AudioProcessor::getXmlFromBinary (valid.getData(), (int) valid.getSize())->toString();
    for (int trial = 0; trial < 90; ++trial)
    {
        ZygoteEqProcessor proc;
        proc.setPlayConfigDetails (2, 2, 48000.0, 256);
        proc.prepareToPlay (48000.0, 256);
        const int kind = trial % 3;
        if (kind == 0)
        {
            // Random bytes.
            juce::MemoryBlock junk (1 + rng() % 4096);
            for (size_t i = 0; i < junk.getSize(); ++i)
                junk[i] = (char) (rng() & 0xff);
            proc.setStateInformation (junk.getData(), (int) junk.getSize());
        }
        else if (kind == 1)
        {
            // A well-formed state whose values are anything: out of range, NaN, infinities, text.
            auto xml = juce::parseXML (xmlText);
            REQUIRE (xml != nullptr);
            for (auto* child : xml->getChildIterator())
                if (child->hasAttribute ("value") && rng() % 2 == 0)
                    child->setAttribute ("value", weirdValue (rng));
            xml->setAttribute ("stateVersion", (int) (rng() % 9) - 1);
            juce::MemoryBlock data;
            juce::AudioProcessor::copyXmlToBinary (*xml, data);
            proc.setStateInformation (data.getData(), (int) data.getSize());
        }
        else
        {
            // A valid state, truncated or with flipped bits.
            juce::MemoryBlock data (valid);
            if (rng() % 2 == 0)
                data.setSize (rng() % data.getSize());
            else
                for (int f = 0; f < 8; ++f)
                    data[(size_t) (rng() % data.getSize())] ^= (char) (1 << (rng() % 8));
            proc.setStateInformation (data.getData(), (int) data.getSize());
        }
        // Every raw parameter value is finite and inside its range.
        for (auto* p : proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const float v = proc.getValueTreeState().getRawParameterValue (r->getParameterID())->load();
                const auto range = r->getNormalisableRange();
                INFO ("trial " << trial << ": " << r->getParameterID() << " = " << v);
                CHECK (std::isfinite (v));
                CHECK (v >= range.start);
                CHECK (v <= range.end);
            }
        INFO ("trial " << trial << " kind " << kind);
        CHECK (processFinite (proc, 12, 256, rng));
    }
}

TEST_CASE ("Fuzz: mutated preset files are refused or applied, never harmful", "[fuzz]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    std::mt19937 rng (424242u);
    ZygoteEqProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    auto& pm = proc.getPresetManager();
    const auto& presets = pm.getPresets();
    REQUIRE (presets.size() >= 189);
    int applied = 0, refused = 0;
    for (int trial = 0; trial < 150; ++trial)
    {
        const auto& source = presets[(size_t) (rng() % presets.size())];
        juce::String text = source.factory ? source.json : source.file.loadFileAsString();
        if (trial % 2 == 0)
        {
            // Character-level damage.
            for (int m = 0; m < 1 + (int) (rng() % 6); ++m)
            {
                const int at = (int) (rng() % (unsigned) juce::jmax (1, text.length()));
                switch (rng() % 3)
                {
                    case 0: text = text.substring (0, at) + text.substring (at + 1); break;
                    case 1: text = text.substring (0, at) + juce::String::charToString ((juce::juce_wchar) (33 + rng() % 90)) + text.substring (at); break;
                    default: text = text.substring (0, at); break;
                }
            }
        }
        else
        {
            // Structurally valid JSON with hostile values.
            auto json = juce::JSON::parse (text);
            std::vector<juce::DynamicObject*> objects { json["parameters"].getDynamicObject() };
            if (auto* bands = json["bands"].getArray())
                for (auto& b : *bands)
                    objects.push_back (b.getDynamicObject());
            for (auto* o : objects)
                if (o != nullptr)
                    for (const auto& prop : juce::NamedValueSet (o->getProperties()))
                    {
                        if (rng() % 2 != 0)
                            continue;
                        switch (rng() % 4)
                        {
                            case 0: o->setProperty (prop.name, weirdValue (rng)); break;
                            case 1: o->setProperty (prop.name, juce::var (juce::Array<juce::var> { 1, 2, 3 })); break;
                            case 2: o->setProperty (prop.name, (double) (rng() % 100000) - 50000.0); break;
                            default: o->setProperty (prop.name, juce::var()); break;
                        }
                    }
            text = juce::JSON::toString (json);
        }
        if (pm.applyJson (text, "fuzz").wasOk())
            ++applied;
        else
            ++refused;
        INFO ("trial " << trial);
        CHECK (processFinite (proc, 4, 512, rng));
    }
    INFO ("applied " << applied << ", refused " << refused);
    CHECK (applied > 0);
    CHECK (refused > 0);
}

TEST_CASE ("Fuzz: random parameter values, block sizes and sample rates", "[fuzz]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    std::mt19937 rng (777u);
    const double rates[] = { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
    for (int trial = 0; trial < 24; ++trial)
    {
        ZygoteEqProcessor proc;
        const double fs = rates[rng() % 6];
        const int maxBlock = 1 + (int) (rng() % 2048);
        proc.setPlayConfigDetails (2, 2, fs, maxBlock);
        proc.prepareToPlay (fs, maxBlock);
        juce::AudioBuffer<float> buffer (2, maxBlock);
        juce::MidiBuffer midi;
        std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        for (int b = 0; b < 30; ++b)
        {
            // A few random parameters move every block (automation from a hostile host).
            for (int k = 0; k < 6; ++k)
            {
                auto* p = proc.getParameters()[(int) (rng() % (unsigned) proc.getParameters().size())];
                p->setValueNotifyingHost ((float) (rng() % 1001) / 1000.0f);
            }
            const int n = 1 + (int) (rng() % (unsigned) maxBlock);
            buffer.setSize (2, n, false, false, true);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    buffer.setSample (c, i, (b % 7 == 3) ? 0.0f : 0.8f * u (rng));
            proc.processBlock (buffer, midi);
            bool finite = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    finite = finite && std::isfinite (buffer.getSample (c, i)) && std::abs (buffer.getSample (c, i)) < 1.0e8f;
            INFO ("trial " << trial << " block " << b << " fs " << fs << " n " << n);
            REQUIRE (finite);
        }
    }
}
