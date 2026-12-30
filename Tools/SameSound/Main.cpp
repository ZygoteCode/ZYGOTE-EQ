// zygote_eq_same_sound - loads two builds of the plug-in in one host, gives both the same sessions and compares what
// they play bit for bit. The sessions are made and saved by the first one (the released version), so this is what an
// owner of old projects hears after an update.
//
//   zygote_eq_same_sound <released.vst3> <new.vst3> [sessions]

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdio>
#include <random>

namespace
{
std::unique_ptr<juce::AudioPluginInstance> load (const juce::String& path, double fs, int block)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, path);
    if (types.isEmpty())
        return {};
    juce::AudioPluginFormatManager manager;
    manager.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::String error;
    auto p = manager.createPluginInstance (*types[0], fs, block, error);
    if (p == nullptr)
        std::printf ("%s\n", error.toRawUTF8());
    return p;
}

juce::AudioProcessorParameter* named (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* q : p.getParameters())
        if (q->getName (128) == name)
            return q;
    return nullptr;
}

/** Two seconds of noise and tones through a fresh instance that has just loaded a session. */
juce::AudioBuffer<float> play (const juce::String& path, const juce::MemoryBlock& state, double fs, int session)
{
    constexpr int kBlock = 480;
    auto p = load (path, fs, kBlock);
    if (p == nullptr)
        return {};
    p->setNonRealtime (true);
    p->setStateInformation (state.getData(), (int) state.getSize());
    p->prepareToPlay (fs, kBlock);
    const int channels = juce::jmax (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), n = 200 * kBlock;
    juce::AudioBuffer<float> buffer (channels, kBlock), out (2, n);
    juce::MidiBuffer midi;
    std::mt19937 rng ((unsigned) session);
    std::uniform_real_distribution<float> u (-0.25f, 0.25f);
    for (int b = 0; b < 200; ++b)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            const double t = (b * kBlock + i) / fs, swell = 0.5 + 0.5 * std::sin (5.0 * t);
            for (int c = 0; c < channels; ++c)
                buffer.setSample (c, i, (float) (swell * (u (rng) + 0.3 * std::sin (6.2831853 * (c < 2 ? 220.0 : 2500.0) * t) + 0.15 * std::sin (6.2831853 * 3100.0 * t))));
        }
        p->processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            out.copyFrom (c, b * kBlock, buffer, c, 0, kBlock);
    }
    p->releaseResources();
    return out;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::printf ("usage: zygote_eq_same_sound <released.vst3> <new.vst3> [sessions]\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    const juce::String released (argv[1]), made (argv[2]);
    const int sessions = argc > 3 ? std::atoi (argv[3]) : 24;
    int different = 0, dynamicBands = 0;
    for (int s = 0; s < sessions; ++s)
    {
        const double fs = s % 4 == 3 ? 96000.0 : (s % 4 == 2 ? 44100.0 : 48000.0);
        juce::MemoryBlock state;
        {
            // A session of the released version: a few bands, every second one dynamic, all phase modes and models in turn.
            auto p = load (released, fs, 480);
            if (p == nullptr)
                return 3;
            std::mt19937 rng (100u + (unsigned) s);
            auto u = [&rng] { return std::uniform_real_distribution<float> (0.0f, 1.0f) (rng); };
            auto set = [&p] (const juce::String& name, float value) {
                if (auto* q = named (*p, name))
                    q->setValueNotifyingHost (value);
            };
            const int bands = 2 + s % 9;
            for (int b = 1; b <= bands; ++b)
            {
                const auto name = "Band " + juce::String (b) + " ";
                set (name + "Used", 1.0f);
                for (const char* f : { "Frequency", "Shape", "Slope", "Placement" })
                    set (name + f, u());
                set (name + "Gain", 0.3f + 0.4f * u());
                set (name + "Q", 0.2f + 0.5f * u());
                if ((b + s) % 2 == 0)
                {
                    ++dynamicBands;
                    for (const char* f : { "Detection", "Threshold", "Attack", "Release", "Sidechain" })
                        set (name + f, u());
                    set (name + "Dynamic Range", 0.2f + 0.6f * u());
                }
            }
            set ("Gain Model", (float) (s % 3) / 2.0f);
            set ("Phase Mode", (float) (s % 5 == 1 ? 1 : (s % 5 == 2 ? 0.5 : 0)));
            set ("Character", (float) (s % 7 == 6 ? 1 : 0));
            set ("Curve Scale", 0.35f + 0.3f * u());
            set ("Output Gain", 0.4f + 0.2f * u());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            p->getStateInformation (state);
        }
        const auto a = play (released, state, fs, s), b = play (made, state, fs, s);
        double largest = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < a.getNumSamples(); ++i)
                largest = juce::jmax (largest, (double) std::abs (a.getSample (c, i) - b.getSample (c, i)));
        const bool same = a.getNumSamples() > 0 && largest == 0.0;
        different += same ? 0 : 1;
        if (! same || s < 3)
            std::printf ("session %d at %.0f Hz: %s (largest difference %g, peak %g)\n", s, fs, same ? "the same bits" : "DIFFERENT", largest, (double) a.getMagnitude (0, a.getNumSamples()));
    }
    std::printf ("%d sessions with %d dynamic bands, %d different\n", sessions, dynamicBands, different);
    return different == 0 ? 0 : 1;
}
