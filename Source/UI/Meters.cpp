#include "UI/Meters.h"

namespace zygote::eq::ui
{
namespace
{
    constexpr float kMinDb = -60.0f, kMaxDb = 6.0f;
    constexpr float kFallDbPerSecond = 24.0f, kHoldSeconds = 1.5f;
} // namespace

LevelMeter::LevelMeter (const juce::String& t) : title (t)
{
    setTitle (t);
    setDescription ("Peak and RMS level meter in dBFS");
    setInterceptsMouseClicks (false, false);
}

void LevelMeter::push (float left, float right, float rmsDb, int numChannels, float dt)
{
    channels = juce::jlimit (1, 2, numChannels);
    for (int c = 0; c < 2; ++c)
    {
        const float target = gainToDb (c == 0 ? left : right);
        float& d = display[(std::size_t) c];
        d = (target > d) ? target : juce::jmax (target, d - kFallDbPerSecond * dt);
        float& h = hold[(std::size_t) c];
        float& ht = holdTimer[(std::size_t) c];
        if (d >= h)
        {
            h = d;
            ht = kHoldSeconds;
        }
        else if ((ht -= dt) <= 0.0f)
        {
            h = juce::jmax (d, h - kFallDbPerSecond * dt);
        }
    }
    rms = (rmsDb > rms) ? rmsDb : juce::jmax (rmsDb, rms - kFallDbPerSecond * dt);
    repaint();
}

float LevelMeter::dbToY (float db, juce::Rectangle<float> r) const
{
    return juce::jmap (juce::jlimit (kMinDb, kMaxDb, db), kMinDb, kMaxDb, r.getBottom(), r.getY());
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::textSecondary);
    g.setFont (font (12.0f, true));
    g.drawText (title, r.removeFromTop (16.0f), juce::Justification::centred);

    const float peakHeld = juce::jmax (hold[0], channels > 1 ? hold[1] : -120.0f);
    g.setFont (font (11.0f));
    g.setColour (peakHeld > 0.0f ? colours::meterHigh : colours::textPrimary);
    g.drawText (peakHeld > -100.0f ? juce::String (peakHeld, 1) : juce::String ("-inf"), r.removeFromBottom (14.0f),
                juce::Justification::centred);

    auto scale = r.removeFromLeft (22.0f);
    auto bars = r.reduced (2.0f, 4.0f);
    drawPanel (g, bars.expanded (2.0f, 4.0f), 4.0f);

    g.setFont (font (10.0f));
    for (float t : { 6.0f, 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f, -60.0f })
    {
        const float y = dbToY (t, bars);
        g.setColour (colours::panelEdge);
        g.drawHorizontalLine ((int) y, bars.getX(), bars.getRight());
        g.setColour (colours::textMuted);
        g.drawText (juce::String ((int) t), scale.withY (y - 6.0f).withHeight (12.0f), juce::Justification::centredRight);
    }

    const float gap = 3.0f;
    const float w = (bars.getWidth() - gap * (float) (channels - 1)) / (float) channels;
    for (int c = 0; c < channels; ++c)
    {
        auto bar = juce::Rectangle<float> (bars.getX() + (float) c * (w + gap), bars.getY(), w, bars.getHeight());
        const float y = dbToY (display[(std::size_t) c], bar);
        juce::ColourGradient grad (colours::meterHigh, bar.getX(), dbToY (0.0f, bar), colours::meterLow, bar.getX(), bar.getBottom(), false);
        grad.addColour (0.25, colours::meterMid);
        g.setGradientFill (grad);
        g.fillRect (bar.withTop (y));
        g.setColour (colours::textPrimary.withAlpha (0.8f));
        g.fillRect (bar.withY (dbToY (hold[(std::size_t) c], bar) - 1.0f).withHeight (2.0f));
    }
    // RMS: a thin accent tick across both bars.
    g.setColour (colours::accent);
    g.fillRect (bars.withY (dbToY (rms, bars) - 1.0f).withHeight (2.0f));
}

juce::String LevelMeter::readout() const
{
    const float peak = channels > 1 ? juce::jmax (display[0], display[1]) : display[0];
    return title + " level: peak " + (peak <= -119.0f ? juce::String ("silent") : juce::String (peak, 1) + " dBFS") + ", RMS "
           + (rms <= -119.0f ? juce::String ("silent") : juce::String (rms, 1) + " dBFS");
}

} // namespace zygote::eq::ui
