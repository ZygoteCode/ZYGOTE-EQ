#include "UI/AdaptivePanel.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::eq::ui
{
AdaptivePanel::AdaptivePanel (juce::AudioProcessorValueTreeState& state)
{
    namespace a = params::adaptive;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& band = bands[(size_t) b];
        auto id = [b] (const char* field) { return params::adaptiveId (b, field); };
        band.on = std::make_unique<Toggle> (state, id (a::on), "BAND " + juce::String (b + 1),
                                            "Enable this adaptive band: it acts only while its condition holds.");
        band.freq = std::make_unique<Knob> (state, id (a::freq), "Freq", colours::adaptive, "Centre frequency of the band.");
        band.q = std::make_unique<Knob> (state, id (a::q), "Q", colours::adaptive, "Bandwidth of the band (higher Q = narrower).");
        band.thresh = std::make_unique<Knob> (state, id (a::thresh), "Thresh", colours::adaptive,
                                              "Relative: dB above the spectral neighbourhood (pink noise reads about 0 dB). "
                                              "Absolute: band level in dBFS. LEARN sets it from the material.");
        band.range = std::make_unique<Knob> (state, id (a::range), "Range", colours::adaptive, "Largest cut or boost the band may apply.");
        band.attack = std::make_unique<Knob> (state, id (a::attack), "Attack", colours::adaptive,
                                              "How fast the band acts (never faster than its own filter allows).");
        band.release = std::make_unique<Knob> (state, id (a::release), "Release", colours::adaptive, "How fast the band returns to 0 dB.");
        band.sens = std::make_unique<Knob> (state, id (a::sens), "Sens", colours::adaptive,
                                            "Sensitivity: the knee is 6 dB divided by this value (higher = more abrupt).");
        band.dir = std::make_unique<ChoiceBox> (state, id (a::dir), "", "Cut above the threshold, or boost below it.");
        band.detect = std::make_unique<ChoiceBox> (state, id (a::detect), "",
                                                   "Relative: compares the band with its neighbourhood (independent of the input gain). "
                                                   "Absolute: compares the band level with the threshold in dBFS.");
        band.stereo = std::make_unique<ChoiceBox> (state, id (a::stereo), "",
                                                   "Channels the band detects from and acts on: both (linked), the mid or side signal, or "
                                                   "one channel only.");
        band.focus = std::make_unique<ChoiceBox> (state, id (a::focus), "",
                                                  "Relative detection. Focused: the detector listens at twice the band's Q and compares "
                                                  "with neighbours at least an octave away, so a resonance stands out about twice as "
                                                  "clearly. Wide: the detector of versions up to 0.4.0.");
        band.learn.setTooltip ("Learn the threshold from the material: play a typical passage for 8 s with the band on; "
                               "the threshold goes where the band acts on the loudest 10 % (cut) or the quietest 10 % (boost).");
        band.learn.setClickingTogglesState (true);
        band.learn.onClick = [this, b] {
            if (onLearn)
                onLearn (b, bands[(size_t) b].learn.getToggleState());
        };
        band.source = std::make_unique<ChoiceBox> (state, id (a::source), "",
                                                   "Detector source: the band's own input, or the sidechain input (routed by the stereo "
                                                   "setting; with no sidechain connected the band does not act).");
        band.delta.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xce\x94")));
        band.listen.setTooltip ("Listen to what this band's detector hears (its band of the input or sidechain).");
        band.delta.setTooltip ("Listen to what this band changes (output minus input of the band): only the cut or boost.");
        for (auto* button : { &band.listen, &band.delta })
        {
            button->setClickingTogglesState (true);
            const bool isDelta = button == &band.delta;
            button->onClick = [this, b, button, isDelta] {
                if (onListen)
                    onListen (b, isDelta, button->getToggleState());
            };
        }
        for (juce::Component* c : std::initializer_list<juce::Component*> { band.on.get(), band.freq.get(), band.q.get(), band.thresh.get(),
                                                                             band.range.get(), band.attack.get(), band.release.get(),
                                                                             band.sens.get(), band.dir.get(), band.detect.get(),
                                                                             band.focus.get(), band.stereo.get(), band.source.get(),
                                                                             &band.listen, &band.delta, &band.learn })
            addAndMakeVisible (c);
    }
}

void AdaptivePanel::setLive (const std::array<float, dsp::kNumAdaptiveBands>& gainDb, const std::array<float, dsp::kNumAdaptiveBands>& levelDb,
                             const std::array<bool, dsp::kNumAdaptiveBands>& on, const std::array<bool, dsp::kNumAdaptiveBands>& relative,
                             const std::array<bool, dsp::kNumAdaptiveBands>& usesSidechain, bool sidechainPresent)
{
    gain = gainDb;
    level = levelDb;
    enabled = on;
    relativeMode = relative;
    sidechainUse = usesSidechain;
    sidechainConnected = sidechainPresent;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& band = bands[(size_t) b];
        band.learn.setEnabled (enabled[(size_t) b] || band.learn.getToggleState());
        band.focus->setEnabled (relativeMode[(size_t) b]);
        repaint (band.meter);
    }
}

void AdaptivePanel::setLearning (int band, float progress)
{
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& button = bands[(size_t) b].learn;
        const bool active = b == band;
        button.setToggleState (active, juce::dontSendNotification);
        button.setButtonText (active ? juce::String (juce::roundToInt (100.0f * progress)) + "%" : juce::String ("LEARN"));
    }
}

void AdaptivePanel::showLearned (int band, double thresholdDb, bool relative)
{
    if (band < 0 || band >= dsp::kNumAdaptiveBands)
        return;
    bands[(size_t) band].learn.setTooltip ("Learned threshold: " + juce::String (thresholdDb, 1) + (relative ? " dB relative" : " dBFS")
                                           + ". Click to learn again.");
}

void AdaptivePanel::setListening (int band, bool delta)
{
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        bands[(size_t) b].listen.setToggleState (b == band && ! delta, juce::dontSendNotification);
        bands[(size_t) b].delta.setToggleState (b == band && delta, juce::dontSendNotification);
    }
}

void AdaptivePanel::paint (juce::Graphics& g)
{
    namespace c = colours;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        const auto& band = bands[(size_t) b];
        drawPanel (g, band.area.toFloat(), 6.0f);
        // Live gain bar: centred at 0 dB, +-24 dB full scale.
        auto m = band.meter.toFloat();
        g.setColour (c::panelRaised);
        g.fillRoundedRectangle (m, 3.0f);
        const float mid = m.getCentreX();
        const float x = mid + juce::jlimit (-1.0f, 1.0f, gain[(size_t) b] / 24.0f) * m.getWidth() * 0.5f;
        g.setColour (enabled[(size_t) b] ? colours::adaptive : c::textMuted);
        g.fillRect (juce::Rectangle<float> (juce::jmin (mid, x), m.getY() + 2.0f, std::abs (x - mid), m.getHeight() - 4.0f));
        g.setColour (c::panelEdge);
        g.drawVerticalLine ((int) mid, m.getY(), m.getBottom());
        g.setFont (font (11.0f));
        const bool missing = sidechainUse[(size_t) b] && ! sidechainConnected;
        g.setColour (missing ? c::meterMid : c::textSecondary);
        const juce::String text = missing ? juce::String ("no sidechain connected: the band does not act")
                                          : juce::String (gain[(size_t) b], 1) + " dB   |   detector " + juce::String (level[(size_t) b], 1)
                                                + (relativeMode[(size_t) b] ? " dB rel." : " dBFS")
                                                + (sidechainUse[(size_t) b] ? "  (SC)" : "");
        g.drawText (text, m.translated (0.0f, m.getHeight() + 1.0f).withHeight (14.0f), juce::Justification::centred);
    }
}

void AdaptivePanel::resized()
{
    auto r = getLocalBounds();
    const int gap = 8;
    const int w = (r.getWidth() - gap * (dsp::kNumAdaptiveBands - 1)) / dsp::kNumAdaptiveBands;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& band = bands[(size_t) b];
        band.area = r.removeFromLeft (w);
        r.removeFromLeft (gap);
        auto a = band.area.reduced (6, 4);
        auto header = a.removeFromTop (22);
        band.delta.setBounds (header.removeFromRight (28).reduced (1, 1));
        band.listen.setBounds (header.removeFromRight (56).reduced (1, 1));
        band.learn.setBounds (header.removeFromRight (52).reduced (1, 1));
        band.on->setBounds (header);
        band.meter = a.removeFromTop (10).reduced (2, 0);
        a.removeFromTop (16); // read-out under the bar
        auto routing = a.removeFromBottom (22);
        band.stereo->setBounds (routing.removeFromLeft (routing.getWidth() / 2).reduced (2, 1));
        band.source->setBounds (routing.reduced (2, 1));
        auto boxes = a.removeFromBottom (22);
        const int third = boxes.getWidth() / 3;
        band.dir->setBounds (boxes.removeFromLeft (third).reduced (2, 1));
        band.detect->setBounds (boxes.removeFromLeft (third).reduced (2, 1));
        band.focus->setBounds (boxes.reduced (2, 1));
        a.removeFromBottom (2);
        const int rowH = a.getHeight() / 2;
        auto row1 = a.removeFromTop (rowH), row2 = a;
        const int kw = row1.getWidth() / 4;
        band.freq->setBounds (row1.removeFromLeft (kw));
        band.q->setBounds (row1.removeFromLeft (kw));
        band.thresh->setBounds (row1.removeFromLeft (kw));
        band.range->setBounds (row1);
        row2.removeFromLeft (kw / 2); // three knobs, centred under four
        band.attack->setBounds (row2.removeFromLeft (kw));
        band.release->setBounds (row2.removeFromLeft (kw));
        band.sens->setBounds (row2.removeFromLeft (kw));
    }
}

} // namespace zygote::eq::ui
