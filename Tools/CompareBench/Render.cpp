// Listening stimuli for Tools/ListeningTest: the same equalizer move rendered by several plug-ins and by
// an ideal zero-phase reference, aligned by each plug-in's reported latency, normalised to one integrated
// loudness (ITU-R BS.1770, measured with the equalizer's own meter) and written as 24-bit WAV files with
// the manifest the listening page reads. Format of the render file: docs/COMPARISON.md.

#include "Bench.h"

#include "DSP/Core/Fft.h"
#include "DSP/Metering/LoudnessMeter.h"

#include <cmath>
#include <functional>

namespace zygote::eq::bench
{
namespace
{
    constexpr int kBlock = 256;
    constexpr double kFadeSeconds = 0.020;
    constexpr double kPeakCeilingDb = -1.0;

    struct Stereo
    {
        std::vector<float> l, r;
        [[nodiscard]] size_t size() const noexcept { return l.size(); }
    };

    juce::File resolve (const juce::File& base, const juce::String& path)
    {
        if (path.isEmpty())
            return {};
        return juce::File::isAbsolutePath (path) ? juce::File (path) : base.getChildFile (path);
    }

    bool readSource (const juce::File& file, double offset, double seconds, Stereo& out, double& fs, juce::String& error)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
        {
            error = "cannot read " + file.getFullPathName();
            return false;
        }
        fs = reader->sampleRate;
        const auto start = (juce::int64) std::llround (offset * fs);
        if (start >= reader->lengthInSamples)
        {
            error = "the offset is beyond the end of " + file.getFileName();
            return false;
        }
        const auto n = (int) std::min ((juce::int64) std::llround (seconds * fs), reader->lengthInSamples - start);
        const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
        juce::AudioBuffer<float> buffer (channels, n);
        reader->read (&buffer, 0, n, start, true, channels > 1);
        out.l.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + n);
        const float* right = buffer.getReadPointer (channels > 1 ? 1 : 0);
        out.r.assign (right, right + n);
        return true;
    }

    void fadeEdges (Stereo& s, double fs)
    {
        const int len = std::min ((int) (kFadeSeconds * fs), (int) s.size() / 4);
        for (int i = 0; i < len; ++i)
        {
            const float g = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (i + 0.5) / len));
            for (auto* ch : { &s.l, &s.r })
            {
                (*ch)[(size_t) i] *= g;
                (*ch)[s.size() - 1 - (size_t) i] *= g;
            }
        }
    }

    /** Zero-phase filtering through one long FFT (the signal is padded so nothing wraps around). */
    void zeroPhase (Stereo& s, double fs, const std::function<double (double)>& magnitude)
    {
        constexpr size_t kPad = 1 << 15;
        int order = 1;
        while (((size_t) 1 << order) < s.size() + 2 * kPad)
            ++order;
        dsp::RealFft fft (order);
        const int n = fft.size();
        std::vector<double> buffer ((size_t) n);
        std::vector<std::complex<double>> bins ((size_t) fft.numBins());
        std::vector<double> gain ((size_t) fft.numBins());
        for (int k = 0; k < fft.numBins(); ++k)
            gain[(size_t) k] = magnitude ((double) k * fs / n);
        for (auto* ch : { &s.l, &s.r })
        {
            std::fill (buffer.begin(), buffer.end(), 0.0);
            for (size_t i = 0; i < s.size(); ++i)
                buffer[kPad + i] = (*ch)[i];
            fft.forward (buffer.data(), bins.data());
            for (size_t k = 0; k < bins.size(); ++k)
                bins[k] *= gain[k];
            fft.inverse (bins.data(), buffer.data());
            for (size_t i = 0; i < s.size(); ++i)
                (*ch)[i] = (float) buffer[kPad + i];
        }
    }

    /** Analog prototype of the peaking filter: H(s) = (s^2 + s A/Q + 1) / (s^2 + s / (A Q) + 1), A = 10^(G/40). */
    double analogBell (double f, double f0, double gainDb, double q)
    {
        const double a = std::pow (10.0, gainDb / 40.0);
        const std::complex<double> s (0.0, f / f0);
        return std::abs ((s * s + s * (a / q) + 1.0) / (s * s + s / (a * q) + 1.0));
    }

    /** Low-pass anchor of ITU-R BS.1534-3: flat below 0.94 fc, raised-cosine transition, nothing above 1.06 fc. */
    double anchorLowPass (double f, double fc)
    {
        if (f <= 0.94 * fc)
            return 1.0;
        if (f >= 1.06 * fc)
            return 0.0;
        return 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (f - 0.94 * fc) / (0.12 * fc));
    }

    double integratedLufs (const Stereo& s, double fs)
    {
        dsp::LoudnessMeter meter;
        meter.prepare (fs, 2);
        const float* ch[2] = { s.l.data(), s.r.data() };
        meter.process (ch, 2, (int) s.size());
        return meter.integratedLufs();
    }

    double peakOf (const Stereo& s)
    {
        float peak = 0.0f;
        for (size_t i = 0; i < s.size(); ++i)
            peak = std::max ({ peak, std::abs (s.l[i]), std::abs (s.r[i]) });
        return peak;
    }

    void scale (Stereo& s, double gain)
    {
        for (size_t i = 0; i < s.size(); ++i)
        {
            s.l[i] = (float) (s.l[i] * gain);
            s.r[i] = (float) (s.r[i] * gain);
        }
    }

    bool writeWav (const juce::File& file, const Stereo& s, double fs)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        if (! static_cast<juce::FileOutputStream&> (*stream).openedOk())
            return false;
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (fs).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr)
            return false;
        const float* ch[2] = { s.l.data(), s.r.data() };
        return writer->writeFromFloatArrays (ch, 2, (int) s.size());
    }

    struct Rendered
    {
        juce::String id, file, label;
        bool anchor = false;
        Stereo audio;
        double lufs = -120.0;
        int latency = 0;
    };

    /** One plug-in render: neutral setup, mode, extra settings, the bell; latency removed. */
    bool renderPlugin (const juce::var& recipe, const juce::var& mode, const juce::var& extra, const juce::var& bell, double fs,
                       const Stereo& in, Rendered& out, juce::String& error)
    {
        auto plugin = load (recipe["path"].toString(), recipe["type"].toString(), fs, kBlock, error);
        if (plugin == nullptr)
            return false;
        auto& p = *plugin;
        prepare (p, fs, kBlock);
        juce::Array<juce::var> log;
        applySettings (p, recipe["setup"], log);
        applySettings (p, mode["set"], log);
        applySettings (p, extra, log);
        double f0 = (double) bell["hz"];
        if (! setBell (p, recipe, f0, (double) bell["gainDb"], log))
        {
            error = "the recipe cannot place a bell at " + juce::String (f0) + " Hz";
            return false;
        }
        settle (p, kBlock, fs, 2.0); // smoothing, background designs, and silence through the whole latency
        out.latency = p.getLatencySamples();
        const size_t n = in.size();
        std::vector<float> l = in.l, r = in.r, ol, orr;
        l.resize (n + (size_t) out.latency, 0.0f);
        r.resize (n + (size_t) out.latency, 0.0f);
        process (p, kBlock, l, r, ol, orr);
        out.audio.l.assign (ol.begin() + out.latency, ol.begin() + out.latency + (std::ptrdiff_t) n);
        out.audio.r.assign (orr.begin() + out.latency, orr.begin() + out.latency + (std::ptrdiff_t) n);
        out.label = recipe["label"].toString() + ", " + mode["label"].toString();
        if (std::abs (f0 - (double) bell["hz"]) > 1.0e-6)
            out.label << " (fader at " << juce::String (f0, 1) << " Hz)";
        p.releaseResources();
        return true;
    }

    juce::var findMode (const juce::var& recipe, const juce::String& id)
    {
        if (auto* modes = recipe["modes"].getArray())
            for (const auto& m : *modes)
                if (m["id"].toString() == id)
                    return m;
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", "default");
        o->setProperty ("label", "default");
        return juce::var (o);
    }
} // namespace

int renderStimuli (const juce::String& configPath, const juce::String& outDirPath)
{
    const juce::File configFile (configPath);
    const auto config = juce::JSON::parse (configFile.loadFileAsString());
    if (! config.isObject())
    {
        std::printf ("cannot read %s\n", configPath.toRawUTF8());
        return 1;
    }
    const auto base = configFile.getParentDirectory();
    const juce::File outDir (outDirPath);
    outDir.createDirectory();
    const auto type = config["type"].toString();
    if (type != "abx" && type != "mushra")
    {
        std::printf ("\"type\" must be \"abx\" or \"mushra\"\n");
        return 1;
    }

    // Source excerpt (or 8 s of stereo pink noise), faded in and out so every render starts and ends in silence.
    Stereo source;
    double fs = config.hasProperty ("sampleRate") ? (double) config["sampleRate"] : 48000.0;
    const double seconds = config.hasProperty ("seconds") ? (double) config["seconds"] : 8.0;
    const auto sourceFile = resolve (base, config["source"].toString());
    juce::String error;
    if (sourceFile != juce::File())
    {
        if (! readSource (sourceFile, (double) config["offsetSeconds"], seconds, source, fs, error))
        {
            std::printf ("%s\n", error.toRawUTF8());
            return 1;
        }
    }
    else
    {
        const int n = (int) (seconds * fs);
        source.l = Signals::pink (n, 101u, 0.1);
        source.r = Signals::pink (n, 102u, 0.1);
    }
    fadeEdges (source, fs);

    const auto bell = config["bell"];
    const double f0 = (double) bell["hz"], gainDb = (double) bell["gainDb"], q = bell.hasProperty ("q") ? (double) bell["q"] : 1.0;
    std::vector<Rendered> renders;

    // Ideal reference: the analog bell applied with zero phase.
    {
        Rendered ideal;
        ideal.id = "reference";
        ideal.label = "Ideal zero-phase analog bell " + juce::String (f0, 0) + " Hz, " + juce::String (gainDb, 1) + " dB, Q " + juce::String (q, 2);
        ideal.audio = source;
        zeroPhase (ideal.audio, fs, [&] (double f) { return analogBell (f, f0, gainDb, q); });
        renders.push_back (std::move (ideal));
    }
    if (auto* stimuli = config["stimuli"].getArray())
        for (const auto& s : *stimuli)
        {
            Rendered r;
            r.id = s["id"].toString();
            const auto recipe = juce::JSON::parse (resolve (base, s["recipe"].toString()).loadFileAsString());
            if (! recipe.isObject() || r.id.isEmpty())
            {
                std::printf ("stimulus %s: missing id or unreadable recipe\n", r.id.toRawUTF8());
                return 1;
            }
            std::printf ("rendering %s ...\n", r.id.toRawUTF8());
            if (! renderPlugin (recipe, findMode (recipe, s["mode"].toString()), s["set"], bell, fs, source, r, error))
            {
                std::printf ("  %s: %s\n", r.id.toRawUTF8(), error.toRawUTF8());
                return 1;
            }
            renders.push_back (std::move (r));
        }
    if (type == "mushra")
        if (auto* anchors = config["anchors"].getArray())
            for (const auto& a : *anchors)
            {
                Rendered r;
                const double fc = (double) a;
                r.id = "lp" + juce::String (juce::roundToInt (fc));
                r.label = "Low-pass anchor " + juce::String (fc, 0) + " Hz (ITU-R BS.1534-3)";
                r.anchor = true;
                r.audio = renders.front().audio;
                zeroPhase (r.audio, fs, [fc] (double f) { return anchorLowPass (f, fc); });
                renders.push_back (std::move (r));
            }

    // One integrated loudness for every file; lowered together if any peak would pass -1 dBFS.
    const double target = config.hasProperty ("targetLufs") ? (double) config["targetLufs"] : -23.0;
    double worstPeakDb = -200.0;
    for (auto& r : renders)
    {
        r.lufs = integratedLufs (r.audio, fs);
        const double g = std::pow (10.0, (target - r.lufs) / 20.0);
        worstPeakDb = std::max (worstPeakDb, 20.0 * std::log10 (std::max (peakOf (r.audio) * g, 1.0e-12)));
    }
    const double trim = std::min (0.0, kPeakCeilingDb - worstPeakDb);
    const double finalLufs = target + trim;
    for (auto& r : renders)
    {
        scale (r.audio, std::pow (10.0, (finalLufs - r.lufs) / 20.0));
        r.file = r.id + ".wav";
        if (! writeWav (outDir.getChildFile (r.file), r.audio, fs))
        {
            std::printf ("cannot write %s\n", r.file.toRawUTF8());
            return 1;
        }
    }

    // Manifest for Tools/ListeningTest.
    auto* m = new juce::DynamicObject();
    m->setProperty ("title", config["title"]);
    m->setProperty ("type", type);
    m->setProperty ("loudness", "BS.1770 integrated " + juce::String (finalLufs, 1) + " LUFS (zygote_eq_bench render)");
    juce::Array<juce::var> trials;
    auto byId = [&] (const juce::String& id) -> const Rendered* {
        for (const auto& r : renders)
            if (r.id == id)
                return &r;
        return nullptr;
    };
    if (type == "abx")
    {
        if (auto* pairs = config["abx"].getArray())
            for (const auto& pair : *pairs)
            {
                const auto* a = byId (pair[0].toString());
                const auto* b = byId (pair[1].toString());
                if (a == nullptr || b == nullptr)
                {
                    std::printf ("abx pair %s / %s: unknown id\n", pair[0].toString().toRawUTF8(), pair[1].toString().toRawUTF8());
                    return 1;
                }
                auto* t = new juce::DynamicObject();
                t->setProperty ("name", a->id + " vs " + b->id);
                t->setProperty ("a", a->file);
                t->setProperty ("b", b->file);
                t->setProperty ("repetitions", config.hasProperty ("repetitions") ? config["repetitions"] : juce::var (16));
                trials.add (juce::var (t));
            }
    }
    else
    {
        auto* t = new juce::DynamicObject();
        t->setProperty ("name", config["title"]);
        t->setProperty ("reference", renders.front().file);
        juce::Array<juce::var> stimuli;
        for (size_t i = 1; i < renders.size(); ++i)
        {
            auto* s = new juce::DynamicObject();
            s->setProperty ("id", renders[i].id);
            s->setProperty ("file", renders[i].file);
            s->setProperty ("anchor", renders[i].anchor);
            stimuli.add (juce::var (s));
        }
        t->setProperty ("stimuli", stimuli);
        trials.add (juce::var (t));
    }
    m->setProperty ("trials", trials);
    outDir.getChildFile ("manifest.json").replaceWithText (juce::JSON::toString (juce::var (m), false));

    std::printf ("\n%-16s %-70s %9s %8s %8s\n", "id", "what", "LUFS in", "gain dB", "latency");
    for (const auto& r : renders)
        std::printf ("%-16s %-70s %9.2f %8.2f %8d\n", r.id.toRawUTF8(), r.label.substring (0, 70).toRawUTF8(), r.lufs, finalLufs - r.lufs,
                     r.latency);
    std::printf ("\nevery file at %.2f LUFS integrated (%s), %d Hz, 24 bit -> %s\n", finalLufs,
                 trim < 0.0 ? "lowered to keep the peaks under -1 dBFS" : "target", (int) fs, outDir.getFullPathName().toRawUTF8());
    return 0;
}

} // namespace zygote::eq::bench
