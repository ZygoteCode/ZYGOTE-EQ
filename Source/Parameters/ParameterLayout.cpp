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
    static const juce::StringArray c { "Classic", "Precision", "Musical" };
    return c;
}

const juce::StringArray& stereoChoices()
{
    static const juce::StringArray c { "Stereo", "Mid", "Side", "Left", "Right" };
    return c;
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
    for (int l = 0; l < dsp::kNumLayouts; ++l)
    {
        const auto lid = static_cast<dsp::LayoutId> (l);
        for (int b = 0; b < dsp::bandLayout (lid).numBands; ++b)
            gains[(std::size_t) l][(std::size_t) b] = raw (s, bandId (lid, b));
    }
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
    for (int l = 0; l < dsp::kNumLayouts; ++l)
        for (int b = 0; b < dsp::bandLayout (static_cast<dsp::LayoutId> (l)).numBands; ++b)
            p.gains[(std::size_t) l][(std::size_t) b] = gains[(std::size_t) l][(std::size_t) b]->load (relaxed);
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
