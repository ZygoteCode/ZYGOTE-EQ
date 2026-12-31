#include "Parameters/ParameterLayout.h"

#include "DSP/Dynamics/GainLaw.h"
#include "Parameters/ValueText.h"

#include <cmath>

namespace zygote::eq::params
{
namespace
{
    constexpr const char* kFieldIds[] { "used", "on",    "freq", "gain", "q",       "shape", "slope",
                                        "place", "range", "detect", "thresh", "attack", "release", "side",
                                        "classic", "auto", "speed", "ratio", "offset", "free", "dlow", "dhigh", "spectral" };
    static_assert (std::size (kFieldIds) == (std::size_t) kNumFields);

    /** Exactly logarithmic: equal steps of the normalised value are equal intervals. */
    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi, [] (float a, float b, float v) { return a * std::pow (b / a, v); },
                 [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
                 [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
    }

    using Attr = juce::AudioParameterFloatAttributes;

    float index (const std::atomic<float>* a) noexcept { return a->load (std::memory_order_relaxed); }

    template <typename Enum>
    Enum choice (const std::atomic<float>* a, int count) noexcept
    {
        return static_cast<Enum> (std::clamp ((int) std::lround (index (a)), 0, count - 1));
    }
} // namespace

juce::String bandId (int band, Field field)
{
    return "b" + juce::String (band + 1).paddedLeft ('0', 2) + "_" + kFieldIds[static_cast<int> (field)];
}

bool parseBandId (const juce::String& pid, int& band, Field& field)
{
    if (pid.length() < 5 || pid[0] != 'b' || pid[3] != '_' || ! juce::CharacterFunctions::isDigit (pid[1]) || ! juce::CharacterFunctions::isDigit (pid[2]))
        return false;
    band = pid.substring (1, 3).getIntValue() - 1;
    const auto name = pid.substring (4);
    for (int f = 0; f < kNumFields; ++f)
        if (name == kFieldIds[f])
        {
            field = static_cast<Field> (f);
            return band >= 0 && band < dsp::kNumBands;
        }
    return false;
}

const juce::StringArray& shapeChoices()
{
    static const juce::StringArray c = [] {
        juce::StringArray s;
        for (int i = 0; i < dsp::kNumBandShapes; ++i)
            s.add (dsp::bandShapeName (static_cast<dsp::BandShape> (i)));
        return s;
    }();
    return c;
}

const juce::StringArray& slopeChoices()
{
    static const juce::StringArray c = [] {
        juce::StringArray s;
        for (int v = 6; v <= dsp::kMaxSlope; v += 6)
            s.add (juce::String (v) + " dB/oct");
        return s;
    }();
    return c;
}

const juce::StringArray& placementChoices()
{
    static const juce::StringArray c { "Stereo", "Mid", "Side", "Left", "Right" };
    return c;
}

const juce::StringArray& detectionChoices()
{
    static const juce::StringArray c { "Auto", "Relative", "Fixed" };
    return c;
}

const juce::StringArray& spectralChoices()
{
    static const juce::StringArray c { "Off", "1/3 Octave", "1/6 Octave", "1/12 Octave" };
    return c;
}

const juce::StringArray& modelChoices()
{
    static const juce::StringArray c { "Sum", "Proportional Q", "Exact" };
    return c;
}

const juce::StringArray& characterChoices()
{
    static const juce::StringArray c { "Clean", "Subtle", "Warm", "Tape" };
    return c;
}

const juce::StringArray& phaseChoices()
{
    static const juce::StringArray c { "Zero Latency", "Linear Phase", "Natural Phase" };
    return c;
}

const juce::StringArray& qualityChoices()
{
    static const juce::StringArray c { "Standard", "High", "Max", "Ultra", "Low", "Lower", "Lowest" };
    return c;
}

const juce::StringArray& gainCompChoices()
{
    static const juce::StringArray c { "Off", "Curve", "Program" };
    return c;
}

bool isGlobalParameter (const juce::String& pid)
{
    return pid == id::bypass || pid == id::phase || pid == id::linQuality || pid == id::gainComp || pid == id::gainCompWeight;
}

const std::vector<int>& qualityDisplayOrder()
{
    static const std::vector<int> order { 6, 5, 4, 0, 1, 2, 3 }; // Lowest, Lower, Low, Standard, High, Max, Ultra
    return order;
}

//==================================================================================================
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

float StableChoiceParameter::positionOf (int i) const noexcept
{
    return positions[(size_t) std::clamp (i, 0, (int) positions.size() - 1)];
}

//==================================================================================================
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.reserve ((size_t) (dsp::kNumBands * kNumFields + 16));
    auto db = Attr().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return text::decibels (v, 2); }).withValueFromStringFunction ([] (const juce::String& s) {
        return (float) text::parseNumber (s, 0.0);
    });
    auto hz = Attr().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return text::hertz (v); }).withValueFromStringFunction ([] (const juce::String& s) {
        return (float) text::parseHertz (s);
    });
    auto ms = Attr().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return text::milliseconds (v); });
    auto percent = Attr().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    auto quality = Attr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); });
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Bool = juce::AudioParameterBool;
    using Range = juce::NormalisableRange<float>;
    constexpr int v = 6;

    p.push_back (std::make_unique<Bool> (juce::ParameterID { id::bypass, 1 }, "Bypass", false));
    p.push_back (std::make_unique<Float> (juce::ParameterID { id::outputGain, 1 }, "Output Gain", Range (-24.0f, 24.0f), 0.0f, db));
    p.push_back (std::make_unique<Float> (juce::ParameterID { id::inputGain, 1 }, "Input Gain", Range (-24.0f, 24.0f), 0.0f, db));
    p.push_back (std::make_unique<Float> (juce::ParameterID { id::scale, 1 }, "Curve Scale", Range (0.0f, 2.0f), 1.0f, percent));
    p.push_back (std::make_unique<Choice> (juce::ParameterID { id::model, v }, "Gain Model", modelChoices(), 0));
    p.push_back (std::make_unique<StableChoiceParameter> (juce::ParameterID { id::phase, 2 }, "Phase Mode", phaseChoices(), std::vector<float> { 0.0f, 1.0f, 0.5f }, 0));
    p.push_back (std::make_unique<StableChoiceParameter> (juce::ParameterID { id::linQuality, 2 }, "FIR Length", qualityChoices(),
                                                          std::vector<float> { 0.0f, 2.0f / 6.0f, 4.0f / 6.0f, 1.0f, 1.0f / 6.0f, 3.0f / 6.0f, 5.0f / 6.0f }, 1));
    p.push_back (std::make_unique<Choice> (juce::ParameterID { id::gainComp, 2 }, "Gain Compensation", gainCompChoices(), 0));
    p.push_back (std::make_unique<Choice> (juce::ParameterID { id::gainCompWeight, 2 }, "Gain Compensation Weighting", juce::StringArray { "RMS", "Loudness" }, 1));
    p.push_back (std::make_unique<Choice> (juce::ParameterID { id::character, 5 }, "Character", characterChoices(), 0));
    p.push_back (std::make_unique<Float> (juce::ParameterID { id::drive, 5 }, "Character Drive", Range (0.0f, 24.0f), 0.0f, db));

    const dsp::BandSettings d;
    const auto gain = (float) dsp::kMaxBandGainDb;
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        const auto name = "Band " + juce::String (b + 1) + " ";
        auto pid = [b] (Field f) { return juce::ParameterID { bandId (b, f), v }; };
        p.push_back (std::make_unique<Bool> (pid (Field::Used), name + "Used", false));
        p.push_back (std::make_unique<Bool> (pid (Field::On), name + "On", true));
        p.push_back (std::make_unique<Float> (pid (Field::Frequency), name + "Frequency", logRange ((float) dsp::kMinBandHz, (float) dsp::kMaxBandHz), (float) d.frequency, hz));
        p.push_back (std::make_unique<Float> (pid (Field::Gain), name + "Gain", Range (-gain, gain), 0.0f, db));
        p.push_back (std::make_unique<Float> (pid (Field::Q), name + "Q", logRange ((float) dsp::kMinBandQ, (float) dsp::kMaxBandQ), (float) d.q, quality));
        p.push_back (std::make_unique<Choice> (pid (Field::Shape), name + "Shape", shapeChoices(), 0));
        p.push_back (std::make_unique<Choice> (pid (Field::Slope), name + "Slope", slopeChoices(), d.slope / 6 - 1));
        p.push_back (std::make_unique<Choice> (pid (Field::Placement), name + "Placement", placementChoices(), 0));
        p.push_back (std::make_unique<Float> (pid (Field::Range), name + "Dynamic Range", Range (-gain, gain), 0.0f, db));
        p.push_back (std::make_unique<Choice> (pid (Field::Detection), name + "Detection", detectionChoices(), 0));
        p.push_back (std::make_unique<Float> (pid (Field::Threshold), name + "Threshold", Range (-90.0f, 24.0f), (float) d.thresholdDb, db));
        p.push_back (std::make_unique<Float> (pid (Field::Attack), name + "Attack", logRange (0.5f, 200.0f), (float) d.attackMs, ms));
        p.push_back (std::make_unique<Float> (pid (Field::Release), name + "Release", logRange (5.0f, 3000.0f), (float) d.releaseMs, ms));
        p.push_back (std::make_unique<Bool> (pid (Field::Sidechain), name + "Sidechain", d.sidechain));
    }
    auto ratio = Attr().withStringFromValueFunction ([] (float value, int) { return text::ratio (value); }).withValueFromStringFunction ([] (const juce::String& s) {
        return (float) text::parseRatio (s, 0.75);
    });
    auto times = Attr().withLabel ("x").withStringFromValueFunction ([] (float value, int) { return "x " + juce::String (value, value < 0.995f ? 2 : 1); });
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        const auto name = "Band " + juce::String (b + 1) + " ";
        auto pid = [b] (Field f) { return juce::ParameterID { bandId (b, f), 7 }; };
        p.push_back (std::make_unique<Bool> (pid (Field::Classic), name + "Dynamics as in 0.7", false));
        p.push_back (std::make_unique<Bool> (pid (Field::AutoTime), name + "Automatic Times", d.autoTime));
        p.push_back (std::make_unique<Float> (pid (Field::Speed), name + "Speed", logRange (0.125f, 8.0f), (float) d.speed, times));
        p.push_back (std::make_unique<Float> (pid (Field::Steepness), name + "Ratio", logRange ((float) dsp::dynamics::kMinSlope, (float) dsp::dynamics::kMaxSlope), (float) d.steepness, ratio));
        p.push_back (std::make_unique<Float> (pid (Field::Offset), name + "Automatic Threshold Offset", Range (-24.0f, 24.0f), 0.0f, db));
        p.push_back (std::make_unique<Bool> (pid (Field::FreeDetection), name + "Free Detection", false));
        p.push_back (std::make_unique<Float> (pid (Field::DetectLow), name + "Detection From", logRange ((float) dsp::kMinBandHz, (float) dsp::kMaxBandHz), (float) d.detectLowHz, hz));
        p.push_back (std::make_unique<Float> (pid (Field::DetectHigh), name + "Detection To", logRange ((float) dsp::kMinBandHz, (float) dsp::kMaxBandHz), (float) d.detectHighHz, hz));
        p.push_back (std::make_unique<Choice> (pid (Field::Spectral), name + "Spectral", spectralChoices(), 0));
    }
    return { p.begin(), p.end() };
}

//==================================================================================================
double fieldValue (const dsp::BandSettings& b, Field field) noexcept
{
    switch (field)
    {
        case Field::Used:      return b.used ? 1.0 : 0.0;
        case Field::On:        return b.on ? 1.0 : 0.0;
        case Field::Frequency: return b.frequency;
        case Field::Gain:      return b.gainDb;
        case Field::Q:         return b.q;
        case Field::Shape:     return static_cast<int> (b.shape);
        case Field::Slope:     return b.slope / 6 - 1;
        case Field::Placement: return static_cast<int> (b.placement);
        case Field::Range:     return b.rangeDb;
        case Field::Detection: return static_cast<int> (b.detection);
        case Field::Threshold: return b.thresholdDb;
        case Field::Attack:    return b.attackMs;
        case Field::Release:   return b.releaseMs;
        case Field::Sidechain: return b.sidechain ? 1.0 : 0.0;
        case Field::Classic:   return b.classic ? 1.0 : 0.0;
        case Field::AutoTime:  return b.autoTime ? 1.0 : 0.0;
        case Field::Speed:     return b.speed;
        case Field::Steepness: return b.steepness;
        case Field::Offset:    return b.offsetDb;
        case Field::FreeDetection: return b.freeDetection ? 1.0 : 0.0;
        case Field::DetectLow: return b.detectLowHz;
        case Field::DetectHigh: return b.detectHighHz;
        case Field::Spectral:  return static_cast<int> (b.spectral);
        case Field::Count:     break;
    }
    return 0.0;
}

void setFieldValue (dsp::BandSettings& b, Field field, double value) noexcept
{
    const int i = (int) std::lround (value);
    switch (field)
    {
        case Field::Used:      b.used = value >= 0.5; break;
        case Field::On:        b.on = value >= 0.5; break;
        case Field::Frequency: b.frequency = value; break;
        case Field::Gain:      b.gainDb = value; break;
        case Field::Q:         b.q = value; break;
        case Field::Shape:     b.shape = static_cast<dsp::BandShape> (std::clamp (i, 0, dsp::kNumBandShapes - 1)); break;
        case Field::Slope:     b.slope = 6 * (std::clamp (i, 0, dsp::kMaxSlope / 6 - 1) + 1); break;
        case Field::Placement: b.placement = static_cast<dsp::StereoMode> (std::clamp (i, 0, dsp::kNumStereoModes - 1)); break;
        case Field::Range:     b.rangeDb = value; break;
        case Field::Detection: b.detection = static_cast<dsp::BandDetection> (std::clamp (i, 0, dsp::kNumBandDetections - 1)); break;
        case Field::Threshold: b.thresholdDb = value; break;
        case Field::Attack:    b.attackMs = value; break;
        case Field::Release:   b.releaseMs = value; break;
        case Field::Sidechain: b.sidechain = value >= 0.5; break;
        case Field::Classic:   b.classic = value >= 0.5; break;
        case Field::AutoTime:  b.autoTime = value >= 0.5; break;
        case Field::Speed:     b.speed = value; break;
        case Field::Steepness: b.steepness = value; break;
        case Field::Offset:    b.offsetDb = value; break;
        case Field::FreeDetection: b.freeDetection = value >= 0.5; break;
        case Field::DetectLow: b.detectLowHz = value; break;
        case Field::DetectHigh: b.detectHighHz = value; break;
        case Field::Spectral:  b.spectral = static_cast<dsp::BandSpectral> (std::clamp (i, 0, dsp::kNumBandSpectrals - 1)); break;
        case Field::Count:     break;
    }
}

ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& s)
{
    auto raw = [&s] (const juce::String& pid) {
        auto* r = s.getRawParameterValue (pid);
        jassert (r != nullptr);
        return r;
    };
    bypass = raw (id::bypass);
    model = raw (id::model);
    scale = raw (id::scale);
    inputGain = raw (id::inputGain);
    outputGain = raw (id::outputGain);
    phase = raw (id::phase);
    linQuality = raw (id::linQuality);
    gainComp = raw (id::gainComp);
    gainCompWeight = raw (id::gainCompWeight);
    character = raw (id::character);
    drive = raw (id::drive);
    for (int b = 0; b < dsp::kNumBands; ++b)
        for (int f = 0; f < kNumFields; ++f)
            bands[(size_t) b][(size_t) f] = raw (bandId (b, static_cast<Field> (f)));
}

dsp::BandSettings ParameterReader::readBand (int band) const noexcept
{
    dsp::BandSettings s;
    const auto& raw = bands[(size_t) std::clamp (band, 0, dsp::kNumBands - 1)];
    for (int f = 0; f < kNumFields; ++f)
        setFieldValue (s, static_cast<Field> (f), (double) raw[(size_t) f]->load (std::memory_order_relaxed));
    return s;
}

dsp::EqParameters ParameterReader::read() const noexcept
{
    dsp::EqParameters p;
    for (int b = 0; b < dsp::kNumBands; ++b)
        p.bands[(size_t) b] = readBand (b);
    p.bypass = index (bypass) >= 0.5f;
    p.model = choice<dsp::GainModel> (model, dsp::kNumGainModels);
    p.scale = index (scale);
    p.inputGainDb = index (inputGain);
    p.outputGainDb = index (outputGain);
    const int ph = juce::roundToInt (index (phase));
    p.phase = ph == 1 ? dsp::PhaseMode::Linear : ph == 2 ? dsp::PhaseMode::Natural : dsp::PhaseMode::Minimum;
    p.linearQuality = choice<dsp::LinearQuality> (linQuality, dsp::kNumLinearQualities);
    p.gainComp = choice<dsp::GainCompMode> (gainComp, dsp::kNumGainCompModes);
    p.gainCompLoudness = juce::roundToInt (index (gainCompWeight)) == 1;
    p.character = choice<dsp::CharacterMode> (character, dsp::kNumCharacterModes);
    p.driveDb = index (drive);
    return p;
}

//==================================================================================================
BandModel::BandModel (juce::AudioProcessorValueTreeState& s, juce::UndoManager& u) : state (s), undoManager (u), reader (s)
{
    for (int b = 0; b < dsp::kNumBands; ++b)
        for (int f = 0; f < kNumFields; ++f)
        {
            parameters[(size_t) b][(size_t) f] = state.getParameter (bandId (b, static_cast<Field> (f)));
            jassert (parameters[(size_t) b][(size_t) f] != nullptr);
        }
}

int BandModel::numUsed() const noexcept
{
    int n = 0;
    for (int b = 0; b < dsp::kNumBands; ++b)
        n += parameters[(size_t) b][0]->getValue() >= 0.5f ? 1 : 0;
    return n;
}

int BandModel::firstFree() const noexcept
{
    for (int b = 0; b < dsp::kNumBands; ++b)
        if (parameters[(size_t) b][0]->getValue() < 0.5f)
            return b;
    return -1;
}

void BandModel::begin (int band, Field field)
{
    static_assert (kNumFields <= 32);
    auto& open = gestures[(std::size_t) band];
    const auto bit = 1u << static_cast<int> (field);
    if ((open & bit) == 0)
        parameter (band, field)->beginChangeGesture();
    open |= bit;
}

void BandModel::end (int band, Field field)
{
    auto& open = gestures[(std::size_t) band];
    const auto bit = 1u << static_cast<int> (field);
    if ((open & bit) != 0)
        parameter (band, field)->endChangeGesture();
    open &= ~bit;
}

void BandModel::set (int band, Field field, double value)
{
    auto* p = parameter (band, field);
    const auto& r = p->getNormalisableRange();
    const float n = p->convertTo0to1 (juce::jlimit (r.start, r.end, (float) value));
    if (p->getValue() != n)
        p->setValueNotifyingHost (n);
}

void BandModel::change (int band, Field field, double value)
{
    const bool open = (gestures[(std::size_t) band] & (1u << static_cast<int> (field))) != 0;
    begin (band, field);
    set (band, field, value);
    if (! open)
        end (band, field);
}

void BandModel::write (int band, const dsp::BandSettings& s)
{
    // The switch that makes the band appear comes last, the one that hides it first.
    const auto now = get (band);
    if (! s.used && now.used)
        change (band, Field::Used, 0.0);
    for (int f = 1; f < kNumFields; ++f)
    {
        const auto field = static_cast<Field> (f);
        if (fieldValue (now, field) != fieldValue (s, field))
            change (band, field, fieldValue (s, field));
    }
    if (s.used && ! now.used)
        change (band, Field::Used, 1.0);
}

int BandModel::add (const dsp::BandSettings& s)
{
    const int band = firstFree();
    if (band < 0)
        return -1;
    auto b = s;
    b.used = true;
    write (band, b);
    return band;
}

void BandModel::remove (int band)
{
    if (get (band).used)
        change (band, Field::Used, 0.0);
}

void BandModel::replaceAll (const std::vector<dsp::BandSettings>& list)
{
    for (int b = 0; b < dsp::kNumBands; ++b)
    {
        if (b < (int) list.size())
        {
            auto s = list[(size_t) b];
            s.used = true;
            write (b, s);
        }
        else
            remove (b);
    }
}

void BandModel::changeGlobal (const char* pid, double value)
{
    if (auto* p = state.getParameter (pid))
    {
        const auto& r = p->getNormalisableRange();
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, (float) value)));
        p->endChangeGesture();
    }
}

void BandModel::closeUndoStep (const juce::String& name)
{
    // No gesture goes on beyond its step (a preset or another slot chosen while the wheel still turns).
    for (int band = 0; band < dsp::kNumBands; ++band)
        for (int f = 0; gestures[(std::size_t) band] != 0 && f < kNumFields; ++f)
            end (band, static_cast<Field> (f));
    // The value tree follows the parameters on a timer: write them now, so the step holds all of them.
    if (name.isNotEmpty())
        undoManager.setCurrentTransactionName (name);
    (void) state.copyState();
    undoManager.beginNewTransaction();
}

void BandModel::dropUndoStep()
{
    (void) state.copyState();
    undoManager.undoCurrentTransactionOnly();
}

} // namespace zygote::eq::params
