#include "Parameters/LegacyState.h"

#include <cmath>

namespace zygote::eq::params
{
namespace
{
    const juce::StringArray kLayouts { "10 Bands", "15 Bands", "31 Bands" }, kModes { "Classic", "Precision", "Musical", "Perceptual" },
        kStereo { "Stereo", "Mid", "Side", "Left", "Right" }, kRoutes { "Global", "Stereo", "Mid", "Side", "Left", "Right" },
        kSlopes { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "42 dB/oct", "48 dB/oct" }, kDirections { "Cut", "Boost" },
        kDetections { "Relative", "Absolute" }, kSources { "Internal", "Sidechain" }, kFocus { "Wide", "Focused" },
        kDynamicDetections { "Relative", "Temporal", "Absolute" }, kCharacters { "Clean", "Subtle", "Warm", "Tape" };

    double number (const juce::var& v, double fallback, const juce::StringArray* names = nullptr)
    {
        if (v.isVoid() || v.isUndefined())
            return fallback;
        if (v.isString() && names != nullptr)
        {
            // Presets name the choice, sessions store its index (as text, once it has been through XML).
            const auto text = v.toString().trim();
            if (const int i = names->indexOf (text, true); i >= 0)
                return (double) i;
            return text.isNotEmpty() && text.containsOnly ("0123456789.+-eE") && std::isfinite (text.getDoubleValue()) ? text.getDoubleValue() : fallback;
        }
        const double x = v.isBool() ? ((bool) v ? 1.0 : 0.0) : (double) v;
        return std::isfinite (x) ? x : fallback;
    }

    int index (const juce::var& v, int fallback, const juce::StringArray& names)
    {
        return juce::jlimit (0, names.size() - 1, juce::roundToInt (number (v, (double) fallback, &names)));
    }

    /** The old logarithmic ranges: a power skew that puts sqrt (lo hi) at the middle. */
    double skewed (double lo, double hi, double n)
    {
        const double skew = std::log (0.5) / std::log ((std::sqrt (lo * hi) - lo) / (hi - lo));
        return lo + (hi - lo) * std::exp (std::log (juce::jlimit (1.0e-9, 1.0, n)) / skew);
    }
} // namespace

dsp::legacy::Settings readLegacySettings (const std::function<juce::var (const juce::String&)>& read)
{
    using namespace dsp;
    legacy::Settings s;
    const int layout = index (read ("layout"), 2, kLayouts);
    s.layout = static_cast<legacy::LayoutId> (layout);
    s.mode = static_cast<legacy::BandMode> (index (read ("mode"), 1, kModes));
    s.width = number (read ("width"), 1.0);
    s.scale = number (read ("scale"), 1.0);
    s.hpOn = number (read ("hpOn"), 0.0) >= 0.5;
    s.lpOn = number (read ("lpOn"), 0.0) >= 0.5;
    s.hpFreq = juce::jlimit (10.0, 1000.0, number (read ("hpFreq"), 30.0));
    s.lpFreq = juce::jlimit (1000.0, 22000.0, number (read ("lpFreq"), 18000.0));
    s.hpSlope = 6 * (index (read ("hpSlope"), 1, kSlopes) + 1);
    s.lpSlope = 6 * (index (read ("lpSlope"), 1, kSlopes) + 1);
    s.stereo = static_cast<StereoMode> (index (read ("stereo"), 0, kStereo));
    const char* prefixes[] { "10_", "15_", "31_" };
    for (int b = 0; b < legacy::bandLayout (s.layout).numBands; ++b)
    {
        const auto tail = prefixes[layout] + juce::String (b + 1).paddedLeft ('0', 2);
        s.gains[(size_t) b] = juce::jlimit (-18.0, 18.0, number (read ("g" + tail), 0.0));
        s.dynamicRange[(size_t) b] = juce::jlimit (-18.0, 18.0, number (read ("d" + tail), 0.0));
        const int route = index (read ("r" + tail), 0, kRoutes);
        s.placement[(size_t) b] = route == 0 ? s.stereo : static_cast<StereoMode> (route - 1);
    }
    for (int k = 0; k < 4; ++k)
    {
        const auto a = "a" + juce::String (k + 1) + "_";
        auto& t = s.adaptive[(size_t) k];
        t.enabled = number (read (a + "on"), 0.0) >= 0.5;
        t.frequency = juce::jlimit (20.0, 20000.0, number (read (a + "freq"), 1000.0));
        t.q = juce::jlimit (0.5, 20.0, number (read (a + "q"), 4.0));
        t.thresholdDb = juce::jlimit (-60.0, 24.0, number (read (a + "thresh"), 3.0));
        t.rangeDb = juce::jlimit (0.0, 24.0, number (read (a + "range"), 6.0));
        t.boost = index (read (a + "dir"), 0, kDirections) == 1;
        t.relative = index (read (a + "detect"), 0, kDetections) == 0;
        t.attackMs = juce::jlimit (0.5, 100.0, number (read (a + "attack"), 5.0));
        t.releaseMs = juce::jlimit (10.0, 2000.0, number (read (a + "release"), 120.0));
        t.sensitivity = juce::jlimit (0.25, 4.0, number (read (a + "sens"), 1.0));
        t.stereo = static_cast<StereoMode> (index (read (a + "stereo"), 0, kStereo));
        t.sidechain = index (read (a + "source"), 0, kSources) == 1;
        t.focused = index (read (a + "focus"), 0, kFocus) == 1; // absent before 0.5.0: the wide detector
    }
    s.dynamicsOn = number (read ("dynOn"), 0.0) >= 0.5;
    s.dynamicsDetection = index (read ("dynDetect"), 1, kDynamicDetections);
    s.dynamicsThresholdDb = number (read ("dynThresh"), 3.0);
    s.dynamicsAttackMs = juce::jlimit (0.5, 100.0, number (read ("dynAttack"), 10.0));
    s.dynamicsReleaseMs = juce::jlimit (10.0, 2000.0, number (read ("dynRelease"), 150.0));
    s.dynamicsSidechain = index (read ("dynSource"), 0, kSources) == 1;
    return s;
}

LegacyGlobals readLegacyGlobals (const std::function<juce::var (const juce::String&)>& read)
{
    LegacyGlobals g;
    g.inputGainDb = juce::jlimit (-24.0, 24.0, number (read ("inputGain"), 0.0));
    g.outputGainDb = juce::jlimit (-24.0, 24.0, number (read ("outputGain"), 0.0));
    g.character = index (read ("character"), 0, kCharacters);
    g.driveDb = juce::jlimit (0.0, 24.0, number (read ("drive"), 0.0));
    return g;
}

double legacyFromNormalised (const juce::String& id, double n)
{
    n = juce::jlimit (0.0, 1.0, std::isfinite (n) ? n : 0.0);
    auto linear = [n] (double lo, double hi) { return lo + n * (hi - lo); };
    auto choice = [n] (int count) { return std::round (n * (count - 1)); };
    if (id.length() == 6 && id[3] == '_' && juce::CharacterFunctions::isDigit (id[1]))
        return id[0] == 'r' ? choice (6) : linear (-18.0, 18.0); // g, d: fader and dynamic range
    if (id.length() > 3 && id[0] == 'a' && id[2] == '_')
    {
        const auto f = id.substring (3);
        if (f == "freq")    return skewed (20.0, 20000.0, n);
        if (f == "q")       return skewed (0.5, 20.0, n);
        if (f == "thresh")  return linear (-60.0, 24.0);
        if (f == "range")   return linear (0.0, 24.0);
        if (f == "attack")  return skewed (0.5, 100.0, n);
        if (f == "release") return skewed (10.0, 2000.0, n);
        if (f == "sens")    return skewed (0.25, 4.0, n);
        if (f == "stereo")  return choice (5);
        return choice (2); // on, dir, detect, source, focus
    }
    if (id == "layout") return choice (3);
    if (id == "mode" || id == "character") return choice (4);
    if (id == "scale") return linear (0.0, 2.0);
    if (id == "width") return linear (0.5, 2.0);
    if (id == "hpFreq") return skewed (10.0, 1000.0, n);
    if (id == "lpFreq") return skewed (1000.0, 22000.0, n);
    if (id == "hpSlope" || id == "lpSlope") return choice (8);
    if (id == "stereo") return choice (5);
    if (id == "inputGain" || id == "outputGain") return linear (-24.0, 24.0);
    if (id == "drive") return linear (0.0, 24.0);
    if (id == "dynDetect") return choice (3);
    if (id == "dynThresh") return linear (-60.0, 24.0);
    if (id == "dynAttack") return skewed (0.5, 100.0, n);
    if (id == "dynRelease") return skewed (10.0, 2000.0, n);
    return n; // switches
}

} // namespace zygote::eq::params
