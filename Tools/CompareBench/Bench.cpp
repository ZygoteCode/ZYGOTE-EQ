#include "Bench.h"

#include <cmath>
#include <random>

namespace zygote::eq::bench
{
std::unique_ptr<Plugin> load (const juce::String& path, const juce::String& name, double fs, int block, juce::String& error)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, path);
    const juce::PluginDescription* chosen = nullptr;
    for (auto* t : types)
        if (name.isEmpty() || t->name.equalsIgnoreCase (name))
        {
            chosen = t;
            break;
        }
    if (chosen == nullptr)
    {
        error = types.isEmpty() ? "no plug-in type in " + path : "type '" + name + "' not found in " + path;
        return {};
    }
    return format.createInstanceFromDescription (*chosen, fs, block, error);
}

void prepare (Plugin& p, double fs, int block)
{
    auto layout = p.getBusesLayout();
    for (int i = 0; i < layout.inputBuses.size(); ++i)
        layout.inputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    for (int i = 0; i < layout.outputBuses.size(); ++i)
        layout.outputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    if (! p.setBusesLayout (layout))
    {
        // Some plug-ins do not accept disabled auxiliary buses: keep their layout, main stereo if possible.
        auto fallback = p.getBusesLayout();
        if (fallback.inputBuses.size() > 0)
            fallback.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        if (fallback.outputBuses.size() > 0)
            fallback.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        p.setBusesLayout (fallback);
    }
    p.setRateAndBufferSizeDetails (fs, block);
    p.prepareToPlay (fs, block);
}

void process (Plugin& p, int block, const std::vector<float>& inL, const std::vector<float>& inR, std::vector<float>& outL,
              std::vector<float>& outR)
{
    const int channels = juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (channels, block);
    juce::MidiBuffer midi;
    const int n = (int) inL.size();
    outL.assign ((size_t) n, 0.0f);
    outR.assign ((size_t) n, 0.0f);
    for (int at = 0; at < n; at += block)
    {
        const int len = juce::jmin (block, n - at);
        buffer.setSize (channels, len, false, false, true);
        buffer.clear();
        buffer.copyFrom (0, 0, inL.data() + at, len);
        buffer.copyFrom (1, 0, inR.data() + at, len);
        midi.clear();
        p.processBlock (buffer, midi);
        std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + len, outL.begin() + at);
        std::copy (buffer.getReadPointer (1), buffer.getReadPointer (1) + len, outR.begin() + at);
    }
}

void settle (Plugin& p, int block, double fs, double seconds)
{
    // Some plug-ins pass parameter changes from their controller to their processor through messages on
    // the message thread: let it run between slices of audio.
    const int slices = juce::jmax (1, (int) std::ceil (seconds / 0.1));
    for (int s = 0; s < slices; ++s)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        std::vector<float> zeros ((size_t) (fs * seconds / slices), 0.0f), l, r;
        process (p, block, zeros, zeros, l, r);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
}

juce::AudioProcessorParameter* findParameter (Plugin& p, const juce::String& name)
{
    for (auto* prm : p.getParameters())
        if (prm->getName (256).trim().equalsIgnoreCase (name.trim()))
            return prm;
    return nullptr;
}

bool parseNumber (const juce::String& text, double& value)
{
    auto t = text.trim().toLowerCase();
    if (t.startsWith ("+"))
        t = t.substring (1);
    // Some plug-ins format with the system locale: a decimal comma ("100,00") when there is no point.
    if (t.containsChar (',') && ! t.containsChar ('.'))
        t = t.replaceCharacter (',', '.');
    const auto number = t.initialSectionContainingOnly ("-0123456789.");
    if (number.isEmpty() || number == "-" || number == ".")
        return false;
    value = number.getDoubleValue();
    const auto rest = t.substring (number.length()).trim();
    if (rest.startsWith ("k"))
        value *= 1000.0;
    else if (rest.startsWith ("m") && ! rest.startsWith ("ms"))
        value *= 1.0e6;
    return std::isfinite (value);
}

bool setParameter (Plugin& p, const juce::String& name, const juce::var& value, juce::String& report)
{
    auto* prm = findParameter (p, name);
    if (prm == nullptr)
    {
        report = "parameter '" + name + "' not found";
        return false;
    }
    if (value.isString())
    {
        // A choice or a switch given by its label.
        const int steps = prm->getNumSteps();
        if (steps > 1 && steps <= 4096)
            for (int i = 0; i < steps; ++i)
            {
                const float v = (float) i / (float) (steps - 1);
                if (prm->getText (v, 256).trim().equalsIgnoreCase (value.toString().trim()))
                {
                    prm->setValueNotifyingHost (v);
                    report = name + " = " + prm->getText (v, 256);
                    return true;
                }
            }
    }
    double target = 0.0;
    if (value.isString() ? ! parseNumber (value.toString(), target) : false)
    {
        report = "cannot parse '" + value.toString() + "' for " + name;
        return false;
    }
    if (! value.isString())
        target = (double) value;
    // Bisection on the displayed value, in whichever direction it grows.
    double lo = 0.0, hi = 1.0, atLo = 0.0, atHi = 0.0;
    // Ends that read as text ("-INF dB", "Off") are moved inwards until they read as numbers.
    for (int k = 0; k < 6 && ! parseNumber (prm->getText ((float) lo, 256), atLo); ++k)
        lo = lo == 0.0 ? 0.001 : lo * 4.0;
    for (int k = 0; k < 6 && ! parseNumber (prm->getText ((float) hi, 256), atHi); ++k)
        hi = 1.0 - (1.0 - hi == 0.0 ? 0.001 : (1.0 - hi) * 4.0);
    if (! parseNumber (prm->getText ((float) lo, 256), atLo) || ! parseNumber (prm->getText ((float) hi, 256), atHi))
    {
        // Text that is not a number (for example "Off" at one end): plain proportional mapping.
        report = "non-numeric display for " + name;
        return false;
    }
    const bool rising = atHi >= atLo;
    for (int it = 0; it < 48; ++it)
    {
        const double mid = 0.5 * (lo + hi);
        double v = 0.0;
        if (! parseNumber (prm->getText ((float) mid, 256), v))
            break;
        if ((v < target) == rising)
            lo = mid;
        else
            hi = mid;
    }
    // Choose the end whose displayed value is closer.
    double vLo = 0.0, vHi = 0.0;
    parseNumber (prm->getText ((float) lo, 256), vLo);
    parseNumber (prm->getText ((float) hi, 256), vHi);
    const float chosen = (float) (std::abs (vLo - target) <= std::abs (vHi - target) ? lo : hi);
    prm->setValueNotifyingHost (chosen);
    report = name + " = " + prm->getText (chosen, 256) + " (asked " + juce::String (target) + ")";
    return true;
}

juce::var inventory (Plugin& p)
{
    juce::Array<juce::var> list;
    for (auto* prm : p.getParameters())
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", prm->getName (256));
        o->setProperty ("label", prm->getLabel());
        o->setProperty ("steps", prm->getNumSteps());
        o->setProperty ("discrete", prm->isDiscrete());
        o->setProperty ("boolean", prm->isBoolean());
        o->setProperty ("automatable", prm->isAutomatable());
        o->setProperty ("default", prm->getText (prm->getDefaultValue(), 256));
        juce::Array<juce::var> values;
        const int steps = prm->getNumSteps();
        if (steps > 1 && steps <= 64)
            for (int i = 0; i < steps; ++i)
                values.add (prm->getText ((float) i / (float) (steps - 1), 256));
        else
            for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                values.add (prm->getText (v, 256));
        o->setProperty ("values", values);
        list.add (juce::var (o));
    }
    return list;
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

bool setBell (Plugin& p, const juce::var& recipe, double& f0, double gainDb, juce::Array<juce::var>& log)
{
    juce::String report;
    const auto family = recipe["family"].toString();
    if (family == "parametric")
    {
        const auto bell = recipe["bell"];
        applySettings (p, bell["set"], log);
        bool ok = setParameter (p, bell["freq"].toString(), f0, report);
        log.add (report);
        ok = setParameter (p, bell["gain"].toString(), gainDb, report) && ok;
        log.add (report);
        return ok;
    }
    if (family == "graphic")
    {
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
        return setParameter (p, faders[best]["param"].toString(), gainDb, report);
    }
    return false;
}

std::vector<float> impulseResponse (Plugin& p, int block, int length, bool rightChannel)
{
    std::vector<float> in ((size_t) length, 0.0f), zero ((size_t) length, 0.0f), l, r;
    in[0] = 1.0f;
    p.reset();
    if (rightChannel)
        process (p, block, zero, in, l, r);
    else
        process (p, block, in, zero, l, r);
    return rightChannel ? r : l;
}

std::complex<double> responseAt (const std::vector<float>& ir, double f, double fs)
{
    // Recursive phasor: exact for any frequency (no bin rounding).
    const std::complex<double> step = std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f / fs);
    std::complex<double> w (1.0, 0.0), acc;
    for (size_t n = 0; n < ir.size(); ++n)
    {
        acc += (double) ir[n] * w;
        w *= step;
        if ((n & 1023) == 1023)
            w /= std::abs (w); // keep the phasor on the unit circle
    }
    return acc;
}

double responseDb (const std::vector<float>& ir, double f, double fs)
{
    return 20.0 * std::log10 (std::max (std::abs (responseAt (ir, f, fs)), 1.0e-15));
}

int peakIndex (const std::vector<float>& ir)
{
    int best = 0;
    for (size_t i = 1; i < ir.size(); ++i)
        if (std::abs (ir[i]) > std::abs (ir[(size_t) best]))
            best = (int) i;
    return best;
}

std::vector<float> Signals::pink (int n, unsigned seed, double scale)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> u (-1.0, 1.0);
    std::vector<float> v ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0;
    for (auto& x : v)
    {
        const double w = u (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        x = (float) (scale * (b0 + b1 + b2 + w * 0.1848));
    }
    return v;
}

std::vector<float> Signals::sine (int n, double f, double fs, double amplitude)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = (float) (amplitude * std::sin (2.0 * juce::MathConstants<double>::pi * f * (double) i / fs));
    return v;
}

} // namespace zygote::eq::bench
