// zygote_eq_bench - comparative measurement bench for VST3 equalizers (docs/COMPARISON.md).
//
//   zygote_eq_bench types <file.vst3>                        plug-in types in a file (WaveShells hold many)
//   zygote_eq_bench inventory <file.vst3> <type|-> <out.json> parameters of one plug-in
//   zygote_eq_bench measure <recipe.json> <out.json>         every measurement of one recipe
//   zygote_eq_bench run <config.json> <outdir>               every recipe in its own process (time limit)
//
// A recipe (JSON) names the plug-in, how to put it in a neutral state, its processing modes, and how
// to set one bell (parametric) or the faders (graphic). The measurements: reported and measured
// latency, null test and THD+N in the neutral state, CPU, the gain reached at the centre of a +12 dB
// bell at 1 / 5 / 10 / 15 / 18 kHz and its shape against the same bell at 1 kHz (definition-free:
// every plug-in is compared with itself), pre-ringing of linear-phase modes, and for graphic
// equalizers the response at every fader against the fader value.

#include "Bench.h"

#include <chrono>
#include <cmath>

using namespace zygote::eq::bench;

namespace
{
constexpr double kFs = 48000.0;
constexpr int kBlock = 256;

juce::var readJson (const juce::String& path)
{
    return juce::JSON::parse (juce::File (path).loadFileAsString());
}

bool writeJson (const juce::var& v, const juce::String& path)
{
    return juce::File (path).replaceWithText (juce::JSON::toString (v, false));
}

void applySettings (Plugin& p, const juce::var& settings, juce::Array<juce::var>& log)
{
    if (auto* o = settings.getDynamicObject())
        for (const auto& prop : o->getProperties())
        {
            juce::String report;
            setParameter (p, prop.name.toString(), prop.value, report);
            log.add (report);
        }
}

double rmsDb (const std::vector<float>& v, size_t from, size_t to)
{
    double s = 0.0;
    for (size_t i = from; i < to && i < v.size(); ++i)
        s += (double) v[i] * v[i];
    return 10.0 * std::log10 (std::max (s / (double) std::max<size_t> (1, to - from), 1.0e-30));
}

/** Null test: output against the input delayed by `delay`, relative to the input (dB). */
double nullTest (Plugin& p, int delay)
{
    const int n = (int) (2.0 * kFs);
    auto l = Signals::pink (n, 11u, 0.08), r = Signals::pink (n, 12u, 0.08);
    std::vector<float> ol, orr;
    p.reset();
    process (p, kBlock, l, r, ol, orr);
    double err = 0.0, ref = 0.0;
    for (int i = n / 2; i < n; ++i)
    {
        if (i - delay < 0)
            continue;
        const double el = ol[(size_t) i] - l[(size_t) (i - delay)], er = orr[(size_t) i] - r[(size_t) (i - delay)];
        err += el * el + er * er;
        ref += (double) l[(size_t) (i - delay)] * l[(size_t) (i - delay)] + (double) r[(size_t) (i - delay)] * r[(size_t) (i - delay)];
    }
    return 10.0 * std::log10 (std::max (err, 1.0e-30) / std::max (ref, 1.0e-30));
}

/** THD+N of a 1 kHz sine at -6 dBFS: residual after a least-squares fit of the tone (and DC). */
double thdN (Plugin& p, int delay)
{
    const int n = (int) (2.5 * kFs);
    auto s = Signals::sine (n, 1000.0, kFs, 0.5);
    std::vector<float> ol, orr;
    p.reset();
    process (p, kBlock, s, s, ol, orr);
    const int from = (int) (1.0 * kFs) + delay, to = juce::jmin (n, from + (int) kFs);
    // Fit a sin + b cos + c by normal equations.
    double ss = 0, sc = 0, s1 = 0, cc = 0, c1 = 0, n1 = 0, ys = 0, yc = 0, y1 = 0;
    for (int i = from; i < to; ++i)
    {
        const double ph = 2.0 * juce::MathConstants<double>::pi * 1000.0 * i / kFs;
        const double si = std::sin (ph), co = std::cos (ph), y = ol[(size_t) i];
        ss += si * si; sc += si * co; s1 += si; cc += co * co; c1 += co; n1 += 1.0;
        ys += y * si; yc += y * co; y1 += y;
    }
    // Solve the 3x3 system with Cramer's rule.
    auto det3 = [] (double a, double b, double c, double d, double e, double f, double g, double h, double k) {
        return a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    };
    const double d = det3 (ss, sc, s1, sc, cc, c1, s1, c1, n1);
    if (std::abs (d) < 1.0e-12)
        return 0.0;
    const double a = det3 (ys, sc, s1, yc, cc, c1, y1, c1, n1) / d;
    const double b = det3 (ss, ys, s1, sc, yc, c1, s1, y1, n1) / d;
    const double c = det3 (ss, sc, ys, sc, cc, yc, s1, c1, y1) / d;
    double res = 0.0, fund = 0.0;
    for (int i = from; i < to; ++i)
    {
        const double ph = 2.0 * juce::MathConstants<double>::pi * 1000.0 * i / kFs;
        const double model = a * std::sin (ph) + b * std::cos (ph);
        const double e = ol[(size_t) i] - model - c;
        res += e * e;
        fund += model * model;
    }
    return 10.0 * std::log10 (std::max (res, 1.0e-30) / std::max (fund, 1.0e-30));
}

/** CPU: share of real time spent in processBlock for 10 s of stereo pink noise (best of 3). */
double cpuPercent (Plugin& p)
{
    const int n = (int) (10.0 * kFs);
    auto l = Signals::pink (n, 21u, 0.08), r = Signals::pink (n, 22u, 0.08);
    const int channels = juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (channels, kBlock);
    juce::MidiBuffer midi;
    double best = 1.0e9;
    for (int run = 0; run < 3; ++run)
    {
        double seconds = 0.0;
        for (int at = 0; at + kBlock <= n; at += kBlock)
        {
            buffer.clear();
            buffer.copyFrom (0, 0, l.data() + at, kBlock);
            buffer.copyFrom (1, 0, r.data() + at, kBlock);
            const auto t0 = std::chrono::steady_clock::now();
            p.processBlock (buffer, midi);
            seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        }
        best = std::min (best, seconds);
    }
    return 100.0 * best / 10.0;
}

struct BellResult
{
    double f0 = 0.0, centreDb = 0.0, shapeErrorDb = 0.0;
    std::vector<double> ratios, db;
};

/** Magnitude (dB) on a log grid of ratios r = f / f0 from 1/2 to 2 (up to 0.49 fs). */
BellResult bellShape (const std::vector<float>& ir, double f0)
{
    BellResult b;
    b.f0 = f0;
    b.centreDb = responseDb (ir, f0, kFs);
    for (int k = -24; k <= 24; ++k)
    {
        const double r = std::pow (2.0, k / 24.0);
        if (f0 * r > 0.49 * kFs)
            break;
        b.ratios.push_back (r);
        b.db.push_back (responseDb (ir, f0 * r, kFs));
    }
    return b;
}

juce::var measureRecipe (const juce::var& recipe)
{
    auto* out = new juce::DynamicObject();
    juce::var result (out);
    juce::Array<juce::var> log, modesOut;
    out->setProperty ("id", recipe["id"]);
    out->setProperty ("label", recipe["label"]);
    juce::String error;
    auto plugin = load (recipe["path"].toString(), recipe["type"].toString(), kFs, kBlock, error);
    if (plugin == nullptr)
    {
        out->setProperty ("error", "load failed: " + error);
        return result;
    }
    auto& p = *plugin;
    out->setProperty ("name", p.getName());
    out->setProperty ("parameters", p.getParameters().size());
    prepare (p, kFs, kBlock);
    applySettings (p, recipe["setup"], log);
    settle (p, kBlock, kFs, 0.3);

    auto modes = recipe["modes"];
    if (! modes.isArray() || modes.size() == 0)
    {
        juce::Array<juce::var> single;
        auto* m = new juce::DynamicObject();
        m->setProperty ("id", "default");
        m->setProperty ("label", "default");
        single.add (juce::var (m));
        modes = single;
    }
    const auto family = recipe["family"].toString();
    for (const auto& mode : *modes.getArray())
    {
        auto* mo = new juce::DynamicObject();
        mo->setProperty ("id", mode["id"]);
        mo->setProperty ("label", mode["label"]);
        applySettings (p, mode["set"], log);
        settle (p, kBlock, kFs, 1.0);
        const bool linear = (bool) mode["linear"];
        const int irLength = linear ? (1 << 18) : (1 << 16);

        // Neutral state: latency, null test, THD+N, CPU.
        const auto flat = impulseResponse (p, kBlock, irLength);
        const int measured = peakIndex (flat);
        mo->setProperty ("latencyReported", p.getLatencySamples());
        mo->setProperty ("latencyMeasured", measured);
        mo->setProperty ("flatPeakDb", 20.0 * std::log10 (std::max (std::abs ((double) flat[(size_t) measured]), 1.0e-15)));
        mo->setProperty ("nullDb", nullTest (p, measured));
        mo->setProperty ("thdnDb", thdN (p, measured));
        mo->setProperty ("cpuFlat", cpuPercent (p));

        // One +12 dB bell at several frequencies (parametric: its own band; graphic: one fader).
        juce::Array<juce::var> bells;
        BellResult reference;
        auto setBell = [&] (double& f0, double gain) -> bool {
            juce::String report;
            if (family == "parametric")
            {
                const auto bell = recipe["bell"];
                applySettings (p, bell["set"], log);
                bool ok = setParameter (p, bell["freq"].toString(), f0, report);
                log.add (report);
                ok = setParameter (p, bell["gain"].toString(), gain, report) && ok;
                log.add (report);
                return ok;
            }
            if (family == "graphic")
            {
                // The fader closest to f0 on a log scale (f0 becomes its exact centre); every other fader at 0 dB.
                const auto faders = recipe["faders"];
                int best = -1;
                double dist = 1.0e9;
                for (int i = 0; i < faders.size(); ++i)
                {
                    const double hz = (double) faders[i]["hz"];
                    setParameter (p, faders[i]["param"].toString(), 0.0, report);
                    if (std::abs (std::log2 (hz / f0)) < dist)
                    {
                        dist = std::abs (std::log2 (hz / f0));
                        best = i;
                    }
                }
                if (best < 0 || dist > 0.2)
                    return false;
                f0 = (double) faders[best]["hz"];
                return setParameter (p, faders[best]["param"].toString(), gain, report);
            }
            return false;
        };
        if (family == "parametric" || family == "graphic")
        {
            const std::vector<double> targets = family == "graphic" ? std::vector<double> { 1000.0, 5000.0, 10000.0, 16000.0, 20000.0 }
                                                                    : std::vector<double> { 1000.0, 5000.0, 10000.0, 16000.0, 18000.0 };
            for (double asked : targets)
            {
                double f0 = asked;
                if (! setBell (f0, 12.0))
                    continue;
                settle (p, kBlock, kFs, 0.5);
                const auto ir = impulseResponse (p, kBlock, irLength);
                auto b = bellShape (ir, f0);
                double shape = 0.0;
                if (asked == 1000.0)
                    reference = b;
                else
                    for (size_t i = 0; i < b.ratios.size() && i < reference.db.size(); ++i)
                        shape = std::max (shape, std::abs (b.db[i] - reference.db[i]));
                auto* bo = new juce::DynamicObject();
                bo->setProperty ("f0", asked);
                bo->setProperty ("centreHz", f0);
                bo->setProperty ("centreDb", b.centreDb);
                bo->setProperty ("shapeErrorDb", shape);
                bo->setProperty ("upperRatio", b.ratios.empty() ? 1.0 : b.ratios.back());
                bells.add (juce::var (bo));
                if (asked == 1000.0)
                    mo->setProperty ("cpuBell", cpuPercent (p));
            }
            double off = 1000.0;
            setBell (off, 0.0);
            settle (p, kBlock, kFs, 0.3);
        }
        mo->setProperty ("bells", bells);

        // CPU with many bands (parametric): "manyBells" names the band parameters with {n}.
        if (family == "parametric" && recipe["manyBells"].isObject())
        {
            const auto mb = recipe["manyBells"];
            const int count = (int) mb["count"];
            auto name = [] (const juce::var& pattern, int n) { return pattern.toString().replace ("{n}", juce::String (n)); };
            for (int n = 1; n <= count; ++n)
            {
                juce::String report;
                if (auto* extra = mb["set"].getDynamicObject())
                    for (const auto& prop : extra->getProperties())
                        setParameter (p, name (prop.name.toString(), n), prop.value, report);
                const double f = 30.0 * std::pow (16000.0 / 30.0, (n - 1) / (double) juce::jmax (1, count - 1));
                setParameter (p, name (mb["freq"], n), f, report);
                setParameter (p, name (mb["gain"], n), (n % 2 != 0) ? 3.0 : -3.0, report);
            }
            settle (p, kBlock, kFs, 1.0);
            mo->setProperty ("cpuMany", cpuPercent (p));
            mo->setProperty ("manyCount", count);
            for (int n = 1; n <= count; ++n)
            {
                juce::String report;
                setParameter (p, name (mb["gain"], n), 0.0, report);
                if (auto* reset = mb["reset"].getDynamicObject())
                    for (const auto& prop : reset->getProperties())
                        setParameter (p, name (prop.name.toString(), n), prop.value, report);
            }
            applySettings (p, recipe["setup"], log); // the reset may have released the measuring band
            applySettings (p, mode["set"], log);
            settle (p, kBlock, kFs, 0.5);
        }

        // Pre-ringing of linear-phase modes: +12 dB bell at 100 Hz.
        double lowBell = 100.0;
        if (linear && (family == "parametric" || family == "graphic") && setBell (lowBell, 12.0))
        {
            settle (p, kBlock, kFs, 1.0);
            const auto ir = impulseResponse (p, kBlock, irLength);
            const int peak = peakIndex (ir);
            double pre = 0.0, total = 0.0;
            int first = peak;
            const double limit = std::abs ((double) ir[(size_t) peak]) * std::pow (10.0, -60.0 / 20.0);
            for (int i = 0; i < (int) ir.size(); ++i)
            {
                const double e = (double) ir[(size_t) i] * ir[(size_t) i];
                total += e;
                if (i < peak - 1)
                    pre += e;
                if (i < first && std::abs ((double) ir[(size_t) i]) > limit)
                    first = i;
            }
            auto* pr = new juce::DynamicObject();
            pr->setProperty ("peakIndex", peak);
            pr->setProperty ("preEnergyDb", 10.0 * std::log10 (std::max (pre, 1.0e-30) / std::max (total, 1.0e-30)));
            pr->setProperty ("preRingMs", 1000.0 * (peak - first) / kFs);
            mo->setProperty ("preRing", juce::var (pr));
            setBell (lowBell, 0.0);
            settle (p, kBlock, kFs, 0.3);
        }

        // Graphic equalizers: response at every fader against the fader value, on four patterns.
        if (family == "graphic")
        {
            const auto faders = recipe["faders"];
            juce::Array<juce::var> patterns;
            for (int pattern = 0; pattern < 4; ++pattern)
            {
                std::vector<double> want ((size_t) faders.size());
                juce::Random rng (77);
                for (int i = 0; i < faders.size(); ++i)
                {
                    const double hz = (double) faders[i]["hz"];
                    const double lf = std::log2 (hz / 20.0);
                    switch (pattern)
                    {
                        case 0: want[(size_t) i] = std::round (60.0 * std::sin (1.1 * lf + 0.4)) / 10.0; break;
                        case 1: want[(size_t) i] = (i % 2 != 0) ? 6.0 : -6.0; break;
                        case 2: want[(size_t) i] = (i % 2 != 0) ? 12.0 : -12.0; break;
                        default: want[(size_t) i] = std::round ((rng.nextDouble() * 24.0 - 12.0) * 10.0) / 10.0; break;
                    }
                    juce::String report;
                    setParameter (p, faders[i]["param"].toString(), want[(size_t) i], report);
                }
                settle (p, kBlock, kFs, 1.0);
                const auto ir = impulseResponse (p, kBlock, irLength);
                double maxErr = 0.0, sum = 0.0;
                int count = 0;
                for (int i = 0; i < faders.size(); ++i)
                {
                    const double hz = (double) faders[i]["hz"];
                    if (hz > 0.45 * kFs)
                        continue;
                    const double e = responseDb (ir, hz, kFs) - want[(size_t) i];
                    maxErr = std::max (maxErr, std::abs (e));
                    sum += e * e;
                    ++count;
                }
                auto* po = new juce::DynamicObject();
                const char* names[] = { "smooth 6 dB", "alternating 6", "alternating 12", "random 12" };
                po->setProperty ("pattern", names[pattern]);
                po->setProperty ("maxCentreErrorDb", maxErr);
                po->setProperty ("rmsCentreErrorDb", std::sqrt (sum / std::max (1, count)));
                if (pattern == 0)
                    po->setProperty ("cpu", cpuPercent (p));
                patterns.add (juce::var (po));
            }
            for (int i = 0; i < faders.size(); ++i)
            {
                juce::String report;
                setParameter (p, faders[i]["param"].toString(), 0.0, report);
            }
            mo->setProperty ("graphic", patterns);
        }
        modesOut.add (juce::var (mo));
    }
    out->setProperty ("modes", modesOut);
    out->setProperty ("log", log);
    p.releaseResources();
    return result;
}

int runAll (const juce::String& configPath, const juce::String& outDir)
{
    const auto config = readJson (configPath);
    const juce::File dir (outDir);
    dir.createDirectory();
    const auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();
    const int timeoutMs = (int) config.getProperty ("timeoutSeconds", 600) * 1000;
    const auto recipes = config["recipes"];
    for (int i = 0; i < recipes.size(); ++i)
    {
        const auto recipeFile = juce::File (configPath).getSiblingFile (recipes[i].toString());
        const auto id = recipeFile.getFileNameWithoutExtension();
        const auto result = dir.getChildFile (id + ".json");
        std::printf ("[%d/%d] %s ... ", i + 1, recipes.size(), id.toRawUTF8());
        std::fflush (stdout);
        juce::ChildProcess child;
        const auto t0 = std::chrono::steady_clock::now();
        if (! child.start (juce::StringArray { self, "measure", recipeFile.getFullPathName(), result.getFullPathName() }))
        {
            std::printf ("could not start\n");
            continue;
        }
        if (! child.waitForProcessToFinish (timeoutMs))
        {
            child.kill();
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", id);
            o->setProperty ("error", "time limit of " + juce::String (timeoutMs / 1000) + " s exceeded");
            writeJson (juce::var (o), result.getFullPathName());
            std::printf ("TIMEOUT\n");
            continue;
        }
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        if (! result.existsAsFile())
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", id);
            o->setProperty ("error", "crashed (exit code " + juce::String ((int) child.getExitCode()) + ")");
            writeJson (juce::var (o), result.getFullPathName());
            std::printf ("CRASH\n");
            continue;
        }
        std::printf ("done in %.0f s\n", seconds);
    }
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::String command = argc > 1 ? argv[1] : "";
    if (command == "types" && argc > 2)
    {
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> types;
        format.findAllTypesForFile (types, argv[2]);
        for (auto* t : types)
            std::printf ("%s\t%s\t%s\n", t->name.toRawUTF8(), t->manufacturerName.toRawUTF8(), t->category.toRawUTF8());
        return 0;
    }
    if (command == "inventory" && argc > 4)
    {
        juce::String error;
        const juce::String type = juce::String (argv[3]) == "-" ? juce::String() : juce::String (argv[3]);
        auto plugin = load (argv[2], type, kFs, kBlock, error);
        if (plugin == nullptr)
        {
            std::printf ("load failed: %s\n", error.toRawUTF8());
            return 1;
        }
        prepare (*plugin, kFs, kBlock);
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", plugin->getName());
        o->setProperty ("latency", plugin->getLatencySamples());
        o->setProperty ("inputs", plugin->getTotalNumInputChannels());
        o->setProperty ("outputs", plugin->getTotalNumOutputChannels());
        o->setProperty ("parameters", inventory (*plugin));
        writeJson (juce::var (o), argv[4]);
        std::printf ("%s: %d parameters, latency %d\n", plugin->getName().toRawUTF8(), plugin->getParameters().size(), plugin->getLatencySamples());
        plugin->releaseResources();
        return 0;
    }
    if (command == "measure" && argc > 3)
        return writeJson (measureRecipe (readJson (argv[2])), argv[3]) ? 0 : 1;
    if (command == "run" && argc > 3)
        return runAll (argv[2], argv[3]);
    std::printf ("usage: zygote_eq_bench types <vst3> | inventory <vst3> <type|-> <out.json> | measure <recipe.json> <out.json>"
                 " | run <config.json> <outdir>\n");
    return 2;
}
