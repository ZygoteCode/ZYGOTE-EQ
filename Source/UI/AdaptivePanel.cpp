#include "UI/AdaptivePanel.h"

#include "Parameters/ParameterLayout.h"

namespace zygote::eq::ui
{
namespace
{
    const juce::Colour kAdaptive { 0xff4fd1c5 };
}

AdaptivePanel::AdaptivePanel (juce::AudioProcessorValueTreeState& state)
{
    namespace a = params::adaptive;
    for (int b = 0; b < dsp::kNumAdaptiveBands; ++b)
    {
        auto& band = bands[(size_t) b];
        auto id = [b] (const char* field) { return params::adaptiveId (b, field); };
        band.on = std::make_unique<Toggle> (state, id (a::on), "BAND " + juce::String (b + 1),
                                            "Enable this adaptive band: it acts only while its condition holds.");
        band.freq = std::make_unique<Knob> (state, id (a::freq), "Freq", kAdaptive, "Centre frequency of the band.");
        band.q = std::make_unique<Knob> (state, id (a::q), "Q", kAdaptive, "Bandwidth of the band (higher Q = narrower).");
        band.thresh = std::make_unique<Knob> (state, id (a::thresh), "Thresh", kAdaptive,
                                              "Relative: dB above the spectral neighbourhood (half an octave either side). "
                                              "Absolute: band level in dBFS.");
        band.range = std::make_unique<Knob> (state, id (a::range), "Range", kAdaptive, "Largest cut or boost the band may apply.");
        band.attack = std::make_unique<Knob> (state, id (a::attack), "Attack", kAdaptive,
                                              "How fast the band acts (never faster than its own filter allows).");
        band.release = std::make_unique<Knob> (state, id (a::release), "Release", kAdaptive, "How fast the band returns to 0 dB.");
        band.sens = std::make_unique<Knob> (state, id (a::sens), "Sens", kAdaptive,
                                            "Sensitivity: the knee is 6 dB divided by this value (higher = more abrupt).");
        band.dir = std::make_unique<ChoiceBox> (state, id (a::dir), "", "Cut above the threshold, or boost below it.");
        band.detect = std::make_unique<ChoiceBox> (state, id (a::detect), "",
                                                   "Relative: compares the band with its neighbourhood (independent of the input gain). "
                                                   "Absolute: compares the band level with the threshold in dBFS.");
        for (juce::Component* c : std::initializer_list<juce::Component*> { band.on.get(), band.freq.get(), band.q.get(), band.thresh.get(),
                                                                             band.range.get(), band.attack.get(), band.release.get(),
                                                                             band.sens.get(), band.dir.get(), band.detect.get() })
            addAndMakeVisible (c);
    }
}

void AdaptivePanel::setLive (const std::array<float, dsp::kNumAdaptiveBands>& gainDb, const std::array<float, dsp::kNumAdaptiveBands>& levelDb,
                             const std::array<bool, dsp::kNumAdaptiveBands>& on, const std::array<bool, dsp::kNumAdaptiveBands>& relative)
{
    gain = gainDb;
    level = levelDb;
    enabled = on;
    relativeMode = relative;
    for (const auto& b : bands)
        repaint (b.meter);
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
        g.setColour (enabled[(size_t) b] ? kAdaptive : c::textMuted);
        g.fillRect (juce::Rectangle<float> (juce::jmin (mid, x), m.getY() + 2.0f, std::abs (x - mid), m.getHeight() - 4.0f));
        g.setColour (c::panelEdge);
        g.drawVerticalLine ((int) mid, m.getY(), m.getBottom());
        g.setColour (c::textSecondary);
        g.setFont (font (11.0f));
        const juce::String text = juce::String (gain[(size_t) b], 1) + " dB   |   detector "
                                  + juce::String (level[(size_t) b], 1) + (relativeMode[(size_t) b] ? " dB rel." : " dBFS");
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
        band.on->setBounds (a.removeFromTop (22));
        band.meter = a.removeFromTop (10).reduced (2, 0);
        a.removeFromTop (16); // read-out under the bar
        auto boxes = a.removeFromBottom (24);
        band.dir->setBounds (boxes.removeFromLeft (boxes.getWidth() / 2).reduced (2, 1));
        band.detect->setBounds (boxes.reduced (2, 1));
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
