#include "Parameters/ParameterLayout.h"

#include "DSP/ZPBA/EqDesign.h"

namespace zygote::eq::params
{
namespace
{
    int layoutPrefix (dsp::LayoutId l)
    {
        return l == dsp::LayoutId::Octave10 ? 10 : (l == dsp::LayoutId::TwoThirds15 ? 15 : 31);
    }

    juce::String formatHz (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    }

    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        juce::NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (std::sqrt (lo * hi));
        return r;
    }

    using Attr = juce::AudioParameterFloatAttributes;
} // namespace

juce::String bandId (dsp::LayoutId layout, int band)
{
    return "g" + juce::String (layoutPrefix (layout)) + "_" + juce::String (band + 1).paddedLeft ('0', 2);
}

juce::String dynamicRangeId (dsp::LayoutId layout, int band)
{
    return "d" + juce::String (layoutPrefix (layout)) + "_" + juce::String (band + 1).paddedLeft ('0', 2);
}

juce::String routeId (dsp::LayoutId layout, int band)
{
    return "r" + juce::String (layoutPrefix (layout)) + "_" + juce::String (band + 1).paddedLeft ('0', 2);
}

const juce::StringArray& characterChoices()
{
    static const juce::StringArray c { "Clean", "Subtle", "Warm", "Tape" };
    return c;
}

const juce::StringArray& routeChoices()
{
    static const juce::StringArray c { "Global", "Stereo", "Mid", "Side", "Left", "Right" };
    return c;
}

bool isDynamicParameter (const juce::String& pid)
{
    return pid.startsWith ("dyn") || (pid.length() == 6 && pid[0] == 'd' && juce::CharacterFunctions::isDigit (pid[1]) && pid[3] == '_');
}

juce::String bandName (dsp::LayoutId layout, int band)
{
    const auto& l = dsp::bandLayout (layout);
    juce::String label (l.label[(std::size_t) band]);
    label = label.endsWithChar ('k') ? label.dropLastCharacters (1) + " kHz" : label + " Hz";
    return juce::String (layoutPrefix (layout)) + "-band " + label;
}

const juce::StringArray& layoutChoices()
{
    static const juce::StringArray c { "10 Bands", "15 Bands", "31 Bands" };
    return c;
}

const juce::StringArray& modeChoices()
{
    static const juce::StringArray c { "Classic", "Precision", "Musical", "Perceptual" };
    return c;
}

const juce::StringArray& stereoChoices()
{
    static const juce::StringArray c { "Stereo", "Mid", "Side", "Left", "Right" };
    return c;
}

const juce::StringArray& phaseChoices()
{
    static const juce::StringArray c { "Minimum Phase", "Linear Phase", "Natural Phase" };
    return c;
}

const juce::StringArray& qualityChoices()
{
    static const juce::StringArray c { "Standard", "High", "Max", "Ultra", "Low", "Lower", "Lowest" };
    return c;
}

const juce::StringArray& sourceChoices()
{
    static const juce::StringArray c { "Internal", "Sidechain" };
    return c;
}

const juce::StringArray& gainCompChoices()
{
    static const juce::StringArray c { "Off", "Curve", "Program" };
    return c;
}

juce::String adaptiveId (int band, const char* field)
{
    return "a" + juce::String (band + 1) + "_" + field;
}

bool isGlobalParameter (const juce::String& pid)
{
    return pid == id::bypass || pid == id::phase || pid == id::linQuality || pid == id::gainComp || pid == id::gainCompWeight;
}

const juce::StringArray& slopeChoices()
{
    static const juce::StringArray c = [] {
        juce::StringArray s;
        for (int v : kSlopes)
            s.add (juce::String (v) + " dB/oct");
        return s;
    }();
    return c;
}

StableChoiceParameter::StableChoiceParameter (const juce::ParameterID& pid, const juce::String& name, const juce::StringArray& c,
                                              std::vector<float> pos, int def)
    : juce::AudioParameterChoice (pid, name, c, def),
      positions (std::move (pos)),
      stable ([this] {
          const float last = (float) (positions.size() - 1);
          juce::NormalisableRange<float> r { 0.0f, last,
                                             [this] (float, float, float v) {
                                                 int best = 0;
                                                 for (int i = 1; i < (int) positions.size(); ++i)
                                                     if (std::abs (positions[(size_t) i] - v) < std::abs (positions[(size_t) best] - v))
                                                         best = i;
                                                 return (float) best;
                                             },
                                             [this] (float, float, float v) { return positionOf (juce::roundToInt (v)); },
                                             [] (float start, float end, float v) { return (float) juce::roundToInt (juce::jlimit (start, end, v)); } };
          r.interval = 1.0f;
          return r;
      }()),
      defaultIndex (def)
{
    jassert ((int) positions.size() == c.size());
}

float StableChoiceParameter::positionOf (int index) const noexcept
{
    return positions[(size_t) std::clamp (index, 0, (int) positions.size() - 1)];
}

const std::vector<int>& qualityDisplayOrder()
{
    static const std::vector<int> order { 6, 5, 4, 0, 1, 2, 3 }; // Lowest, Lower, Low, Standard, High, Max, Ultra
    return order;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    auto dbAttr = Attr().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; });
    auto pctAttr = Attr().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    auto hzAttr = Attr().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return formatHz (v); });

    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::layout, 1 }, "Layout", layoutChoices(), 2));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::mode, 1 }, "Band Mode", modeChoices(), 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::scale, 1 }, "Curve Scale",
                                                              juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 1.0f, pctAttr));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::width, 1 }, "Musical Width",
                                                              juce::NormalisableRange<float> (0.5f, 2.0f, 0.01f), 1.0f, pctAttr));

    for (int l = 0; l < dsp::kNumLayouts; ++l)
    {
        const auto layout = static_cast<dsp::LayoutId> (l);
        for (int b = 0; b < dsp::bandLayout (layout).numBands; ++b)
            p.push_back (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { bandId (layout, b), 1 }, bandName (layout, b),
                juce::NormalisableRange<float> ((float) -dsp::kMaxSliderDb, (float) dsp::kMaxSliderDb, 0.1f), 0.0f, dbAttr));
    }

    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id::hpOn, 1 }, "High-Pass On", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::hpFreq, 1 }, "High-Pass Frequency",
                                                              logRange (10.0f, 1000.0f), 30.0f, hzAttr));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::hpSlope, 1 }, "High-Pass Slope", slopeChoices(), 1));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id::lpOn, 1 }, "Low-Pass On", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::lpFreq, 1 }, "Low-Pass Frequency",
                                                              logRange (1000.0f, 22000.0f), 18000.0f, hzAttr));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::lpSlope, 1 }, "Low-Pass Slope", slopeChoices(), 1));

    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::inputGain, 1 }, "Input Gain",
                                                              juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dbAttr));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::outputGain, 1 }, "Output Gain",
                                                              juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dbAttr));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::stereo, 1 }, "Stereo Mode", stereoChoices(), 0));
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id::bypass, 1 }, "Bypass", false));

    // v2 (0.2.0): phase engine, gain compensation, adaptive bands.
    // 0.6.0: Natural Phase and three shorter qualities appended; the older choices keep their normalised values
    // (Minimum 0, Linear 1; Standard 0, High 1/3, Max 2/3, Ultra 1) so recorded automation keeps its meaning.
    p.push_back (std::make_unique<StableChoiceParameter> (juce::ParameterID { id::phase, 2 }, "Phase Mode", phaseChoices(),
                                                          std::vector<float> { 0.0f, 1.0f, 0.5f }, 0));
    p.push_back (std::make_unique<StableChoiceParameter> (juce::ParameterID { id::linQuality, 2 }, "Linear Phase Quality", qualityChoices(),
                                                          std::vector<float> { 0.0f, 2.0f / 6.0f, 4.0f / 6.0f, 1.0f, 1.0f / 6.0f, 3.0f / 6.0f, 5.0f / 6.0f }, 1));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::gainComp, 2 }, "Gain Compensation", gainCompChoices(), 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::gainCompWeight, 2 }, "Gain Compensation Weighting",
                                                               juce::StringArray { "RMS", "Loudness" }, 1));
    auto msAttr = Attr().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return v < 10.0f ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms"; });
    auto qAttr = Attr().withStringFromValueFunction ([] (float v, int) { return "Q " + juce::String (v, 2); });
    auto xAttr = Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + "x"; });
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        const juce::String n = "Adaptive " + juce::String (b + 1) + " ";
        p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { adaptiveId (b, adaptive::on), 2 }, n + "On", false));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::freq), 2 }, n + "Frequency",
                                                                  logRange (20.0f, 20000.0f), (float) kAdaptiveDefaultHz[(size_t) b], hzAttr));
        auto qRange = logRange (0.5f, 20.0f);
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::q), 2 }, n + "Q", qRange, 4.0f, qAttr));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::thresh), 2 }, n + "Threshold",
                                                                  juce::NormalisableRange<float> (-60.0f, 24.0f, 0.1f), 3.0f, dbAttr));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::range), 2 }, n + "Range",
                                                                  juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f, dbAttr));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { adaptiveId (b, adaptive::dir), 2 }, n + "Direction",
                                                                   juce::StringArray { "Cut", "Boost" }, 0));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { adaptiveId (b, adaptive::detect), 2 }, n + "Detection",
                                                                   juce::StringArray { "Relative", "Absolute" }, 0));
        auto attackRange = logRange (0.5f, 100.0f);
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::attack), 2 }, n + "Attack",
                                                                  attackRange, 5.0f, msAttr));
        auto releaseRange = logRange (10.0f, 2000.0f);
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::release), 2 }, n + "Release",
                                                                  releaseRange, 120.0f, msAttr));
        auto sensRange = logRange (0.25f, 4.0f);
        p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { adaptiveId (b, adaptive::sens), 2 }, n + "Sensitivity",
                                                                  sensRange, 1.0f, xAttr));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { adaptiveId (b, adaptive::stereo), 3 }, n + "Stereo",
                                                                   stereoChoices(), 0));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { adaptiveId (b, adaptive::source), 3 }, n + "Detector Source",
                                                                   sourceChoices(), 0));
    }
    // v4 (0.5.0), appended so the index of every earlier parameter stays the same for hosts that use it.
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        const juce::String n = "Adaptive " + juce::String (b + 1) + " ";
        // New instances detect focused; sessions and presets from before 0.5.0 load as Wide (migration).
        p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { adaptiveId (b, adaptive::focus), 4 }, n + "Detector Focus",
                                                                   juce::StringArray { "Wide", "Focused" }, 1));
    }
    // v4 (0.5.0): dynamic faders, off by default; ranges per fader and layout, 0 dB = static fader.
    p.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id::dynOn, 4 }, "Dynamics", false));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::dynDetect, 4 }, "Dynamics Detection",
                                                               juce::StringArray { "Relative", "Temporal", "Absolute" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::dynThresh, 4 }, "Dynamics Threshold",
                                                              juce::NormalisableRange<float> (-60.0f, 24.0f, 0.1f), 3.0f, dbAttr));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::dynAttack, 4 }, "Dynamics Attack",
                                                              logRange (0.5f, 100.0f), 10.0f, msAttr));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::dynRelease, 4 }, "Dynamics Release",
                                                              logRange (10.0f, 2000.0f), 150.0f, msAttr));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::dynSens, 4 }, "Dynamics Sensitivity",
                                                              logRange (0.25f, 4.0f), 1.0f, xAttr));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::dynSource, 4 }, "Dynamics Detector Source",
                                                               sourceChoices(), 0));
    for (int l = 0; l < dsp::kNumLayouts; ++l)
    {
        const auto layout = static_cast<dsp::LayoutId> (l);
        for (int b = 0; b < dsp::bandLayout (layout).numBands; ++b)
            p.push_back (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { dynamicRangeId (layout, b), 4 }, bandName (layout, b) + " Dynamic Range",
                juce::NormalisableRange<float> ((float) -dsp::kMaxSliderDb, (float) dsp::kMaxSliderDb, 0.1f), 0.0f, dbAttr));
    }
    // v4 (0.5.0): stereo placement per fader; Global follows the stereo mode (the behaviour before 0.5.0).
    for (int l = 0; l < dsp::kNumLayouts; ++l)
    {
        const auto layout = static_cast<dsp::LayoutId> (l);
        for (int b = 0; b < dsp::bandLayout (layout).numBands; ++b)
            p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { routeId (layout, b), 4 },
                                                                       bandName (layout, b) + " Placement", routeChoices(), 0));
    }
    // v5 (0.6.0): character, analog-style saturation after the curve (Clean: untouched).
    p.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id::character, 5 }, "Character", characterChoices(), 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id::drive, 5 }, "Character Drive",
                                                              juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f, dbAttr));
    return { p.begin(), p.end() };
}

//==================================================================================================
std::atomic<float>* ParameterReader::raw (juce::AudioProcessorValueTreeState& s, const juce::String& pid)
{
    auto* r = s.getRawParameterValue (pid);
    jassert (r != nullptr);
    return r;
}

ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& s)
{
    layout = raw (s, id::layout);
    mode = raw (s, id::mode);
    width = raw (s, id::width);
    scale = raw (s, id::scale);
    hpOn = raw (s, id::hpOn);
    hpFreq = raw (s, id::hpFreq);
    hpSlope = raw (s, id::hpSlope);
    lpOn = raw (s, id::lpOn);
    lpFreq = raw (s, id::lpFreq);
    lpSlope = raw (s, id::lpSlope);
    inputGain = raw (s, id::inputGain);
    outputGain = raw (s, id::outputGain);
    stereo = raw (s, id::stereo);
    bypass = raw (s, id::bypass);
    phase = raw (s, id::phase);
    linQuality = raw (s, id::linQuality);
    gainComp = raw (s, id::gainComp);
    gainCompWeight = raw (s, id::gainCompWeight);
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& a = adaptive[(size_t) b];
        a.on = raw (s, adaptiveId (b, adaptive::on));
        a.freq = raw (s, adaptiveId (b, adaptive::freq));
        a.q = raw (s, adaptiveId (b, adaptive::q));
        a.thresh = raw (s, adaptiveId (b, adaptive::thresh));
        a.range = raw (s, adaptiveId (b, adaptive::range));
        a.dir = raw (s, adaptiveId (b, adaptive::dir));
        a.detect = raw (s, adaptiveId (b, adaptive::detect));
        a.attack = raw (s, adaptiveId (b, adaptive::attack));
        a.release = raw (s, adaptiveId (b, adaptive::release));
        a.sens = raw (s, adaptiveId (b, adaptive::sens));
        a.stereo = raw (s, adaptiveId (b, adaptive::stereo));
        a.source = raw (s, adaptiveId (b, adaptive::source));
        a.focus = raw (s, adaptiveId (b, adaptive::focus));
    }
    for (int l = 0; l < dsp::kNumLayouts; ++l)
    {
        const auto lid = static_cast<dsp::LayoutId> (l);
        for (int b = 0; b < dsp::bandLayout (lid).numBands; ++b)
        {
            gains[(std::size_t) l][(std::size_t) b] = raw (s, bandId (lid, b));
            dynRanges[(std::size_t) l][(std::size_t) b] = raw (s, dynamicRangeId (lid, b));
            routes[(std::size_t) l][(std::size_t) b] = raw (s, routeId (lid, b));
        }
    }
    dynOn = raw (s, id::dynOn);
    dynDetect = raw (s, id::dynDetect);
    dynThresh = raw (s, id::dynThresh);
    dynAttack = raw (s, id::dynAttack);
    dynRelease = raw (s, id::dynRelease);
    dynSens = raw (s, id::dynSens);
    dynSource = raw (s, id::dynSource);
    character = raw (s, id::character);
    drive = raw (s, id::drive);
}

dsp::EqParameters ParameterReader::read() const noexcept
{
    constexpr auto relaxed = std::memory_order_relaxed;
    dsp::EqParameters p;
    p.layout = static_cast<dsp::LayoutId> (std::clamp (juce::roundToInt (layout->load (relaxed)), 0, dsp::kNumLayouts - 1));
    p.mode = static_cast<dsp::BandMode> (std::clamp (juce::roundToInt (mode->load (relaxed)), 0, dsp::kNumBandModes - 1));
    p.width = width->load (relaxed);
    p.scale = scale->load (relaxed);
    p.hpOn = hpOn->load (relaxed) >= 0.5f;
    p.hpFreq = hpFreq->load (relaxed);
    p.hpSlope = kSlopes[(std::size_t) std::clamp (juce::roundToInt (hpSlope->load (relaxed)), 0, (int) kSlopes.size() - 1)];
    p.lpOn = lpOn->load (relaxed) >= 0.5f;
    p.lpFreq = lpFreq->load (relaxed);
    p.lpSlope = kSlopes[(std::size_t) std::clamp (juce::roundToInt (lpSlope->load (relaxed)), 0, (int) kSlopes.size() - 1)];
    p.inputGainDb = inputGain->load (relaxed);
    p.outputGainDb = outputGain->load (relaxed);
    p.stereo = static_cast<dsp::StereoMode> (std::clamp (juce::roundToInt (stereo->load (relaxed)), 0, dsp::kNumStereoModes - 1));
    p.bypass = bypass->load (relaxed) >= 0.5f;
    {
        const int ph = juce::roundToInt (phase->load (relaxed));
        p.phase = ph == 1 ? dsp::PhaseMode::Linear : ph == 2 ? dsp::PhaseMode::Natural : dsp::PhaseMode::Minimum;
    }
    p.linearQuality = static_cast<dsp::LinearQuality> (std::clamp (juce::roundToInt (linQuality->load (relaxed)), 0, dsp::kNumLinearQualities - 1));
    p.gainComp = static_cast<dsp::GainCompMode> (std::clamp (juce::roundToInt (gainComp->load (relaxed)), 0, dsp::kNumGainCompModes - 1));
    p.gainCompLoudness = juce::roundToInt (gainCompWeight->load (relaxed)) == 1;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        const auto& a = adaptive[(size_t) b];
        auto& s = p.adaptive[(size_t) b];
        s.enabled = a.on->load (relaxed) >= 0.5f;
        s.frequency = a.freq->load (relaxed);
        s.q = a.q->load (relaxed);
        s.thresholdDb = a.thresh->load (relaxed);
        s.rangeDb = a.range->load (relaxed);
        s.boost = juce::roundToInt (a.dir->load (relaxed)) == 1;
        s.relative = juce::roundToInt (a.detect->load (relaxed)) == 0;
        s.attackMs = a.attack->load (relaxed);
        s.releaseMs = a.release->load (relaxed);
        s.sensitivity = a.sens->load (relaxed);
        s.stereo = static_cast<dsp::StereoMode> (std::clamp (juce::roundToInt (a.stereo->load (relaxed)), 0, dsp::kNumStereoModes - 1));
        s.sidechain = juce::roundToInt (a.source->load (relaxed)) == 1;
        s.focused = juce::roundToInt (a.focus->load (relaxed)) == 1;
    }
    for (int l = 0; l < dsp::kNumLayouts; ++l)
        for (int b = 0; b < dsp::bandLayout (static_cast<dsp::LayoutId> (l)).numBands; ++b)
        {
            p.gains[(std::size_t) l][(std::size_t) b] = gains[(std::size_t) l][(std::size_t) b]->load (relaxed);
            p.dynamicRange[(std::size_t) l][(std::size_t) b] = dynRanges[(std::size_t) l][(std::size_t) b]->load (relaxed);
            p.routes[(std::size_t) l][(std::size_t) b] = static_cast<dsp::FaderRoute> (
                std::clamp (juce::roundToInt (routes[(std::size_t) l][(std::size_t) b]->load (relaxed)), 0, dsp::kNumFaderRoutes - 1));
        }
    auto& d = p.dynamics;
    d.enabled = dynOn->load (relaxed) >= 0.5f;
    d.detection = static_cast<dsp::DynamicDetection> (std::clamp (juce::roundToInt (dynDetect->load (relaxed)), 0, dsp::kNumDynamicDetections - 1));
    d.thresholdDb = dynThresh->load (relaxed);
    d.attackMs = dynAttack->load (relaxed);
    d.releaseMs = dynRelease->load (relaxed);
    d.sensitivity = dynSens->load (relaxed);
    d.sidechain = juce::roundToInt (dynSource->load (relaxed)) == 1;
    p.character = static_cast<dsp::CharacterMode> (std::clamp (juce::roundToInt (character->load (relaxed)), 0, dsp::kNumCharacterModes - 1));
    p.driveDb = (double) drive->load (relaxed);
    return p;
}

//==================================================================================================
void convertCurve (juce::AudioProcessorValueTreeState& state, dsp::LayoutId from, dsp::LayoutId to)
{
    if (from == to)
        return;
    dsp::EqParameters p;
    p.layout = from;
    p.scale = 1.0;
    for (int b = 0; b < dsp::bandLayout (from).numBands; ++b)
        if (auto* v = state.getRawParameterValue (bandId (from, b)))
            p.gains[(std::size_t) from][(std::size_t) b] = v->load();
    const auto& target = dsp::bandLayout (to);
    for (int b = 0; b < target.numBands; ++b)
        if (auto* param = state.getParameter (bandId (to, b)))
        {
            const double value = dsp::targetCurveDb (p, target.centreHz[(std::size_t) b]);
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) value));
            param->endChangeGesture();
        }
}

void resetActiveLayout (juce::AudioProcessorValueTreeState& state)
{
    const auto layout = static_cast<dsp::LayoutId> (juce::roundToInt (state.getRawParameterValue (id::layout)->load()));
    for (int b = 0; b < dsp::bandLayout (layout).numBands; ++b)
        if (auto* param = state.getParameter (bandId (layout, b)))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
            param->endChangeGesture();
        }
}

} // namespace zygote::eq::params
