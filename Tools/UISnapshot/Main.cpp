// zygote_eq_ui_snapshot - renders the plugin editor off-screen to a PNG after processing a
// synthetic signal (pink noise, a fixed resonance and a few tones), so the interface can be reviewed
// without a host.
//
//   zygote_eq_ui_snapshot <out.png> [width height] [layout 10|15|31] [mode classic|precision|musical|perceptual]
//                         [page graphic|adaptive|analysis|match] [phase minimum|linear] [extra none|listen|draw]
//
// page match: the first half of the run captures a reference (the test signal with less low end and
// more top), the second half the programme (the test signal itself).

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include "DSP/Filters/BiquadDesign.h"

#include <cmath>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: zygote_eq_ui_snapshot <out.png> [width height] [layout] [mode] [page] [phase]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : 1280;
    const int height = argc >= 4 ? std::atoi (argv[3]) : 860;
    const juce::String layoutArg = argc >= 5 ? argv[4] : "31";
    const juce::String modeArg = argc >= 6 ? argv[5] : "precision";
    const juce::String pageArg = argc >= 7 ? argv[6] : "graphic";
    const juce::String phaseArg = argc >= 8 ? argv[7] : "minimum";
    const juce::String extraArg = argc >= 9 ? argv[8] : "none";

    juce::ScopedJuceInitialiser_GUI juceInit;
    zygote::eq::ZygoteEqProcessor processor;
    auto& state = processor.getValueTreeState();
    const int layoutIndex = layoutArg == "10" ? 0 : (layoutArg == "15" ? 1 : 2);
    const int modeIndex = modeArg == "classic" ? 0 : (modeArg == "musical" ? 2 : (modeArg == "perceptual" ? 3 : 1));
    auto set = [&state] (const juce::String& id, float value) {
        if (auto* p = state.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    set (zygote::eq::params::id::layout, (float) layoutIndex);
    set (zygote::eq::params::id::mode, (float) modeIndex);
    set (zygote::eq::params::id::hpOn, 1.0f);
    set (zygote::eq::params::id::hpFreq, 35.0f);
    if (phaseArg == "linear")
        set (zygote::eq::params::id::phase, 1.0f);
    // A vocal-style curve: low cut, a little body, less mud, presence and air.
    const auto layout = static_cast<zygote::eq::dsp::LayoutId> (layoutIndex);
    const auto& bl = zygote::eq::dsp::bandLayout (layout);
    for (int b = 0; b < bl.numBands; ++b)
    {
        const double f = bl.centreHz[(size_t) b];
        const double lf = std::log2 (f);
        double g = 2.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (160.0)) / 0.5, 2.0))
                   - 3.5 * std::exp (-0.5 * std::pow ((lf - std::log2 (350.0)) / 0.45, 2.0))
                   + 4.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (3500.0)) / 0.6, 2.0))
                   + 3.0 * std::exp (-0.5 * std::pow ((lf - std::log2 (12000.0)) / 0.5, 2.0));
        set (zygote::eq::params::bandId (layout, b), (float) (std::round (g * 10.0) / 10.0));
    }
    namespace a = zygote::eq::params::adaptive;
    if (pageArg == "adaptive" || pageArg == "analysis")
    {
        // Two adaptive bands: one on the resonance of the test signal, one de-essing band.
        set (zygote::eq::params::adaptiveId (0, a::on), 1.0f);
        set (zygote::eq::params::adaptiveId (0, a::freq), 2500.0f);
        set (zygote::eq::params::adaptiveId (0, a::q), 6.0f);
        set (zygote::eq::params::adaptiveId (0, a::thresh), 3.0f);
        set (zygote::eq::params::adaptiveId (0, a::range), 9.0f);
        set (zygote::eq::params::adaptiveId (1, a::on), 1.0f);
        set (zygote::eq::params::adaptiveId (1, a::freq), 7000.0f);
        set (zygote::eq::params::adaptiveId (1, a::q), 2.0f);
        set (zygote::eq::params::adaptiveId (1, a::stereo), 1.0f); // mid
        processor.setAnalysisEnabled (true, true);
    }

    const double fs = 48000.0;
    const int block = 480;
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.prepareToPlay (fs, block);
    std::unique_ptr<juce::AudioProcessorEditor> editorBase (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<zygote::eq::ZygoteEqEditor*> (editorBase.get());
    if (editor == nullptr)
        return 1;
    editor->setSize (width, height);
    editor->showPage (pageArg == "adaptive" ? 1 : (pageArg == "analysis" ? 2 : (pageArg == "match" ? 3 : 0)));
    if (extraArg == "listen")
        processor.setAdaptiveListen (0, true);
    zygote::eq::dsp::Biquad refLow, refHigh;
    refLow.setCoefficients (zygote::eq::dsp::design::lowShelfBilinear (120.0, 0.7071, -3.0, fs));
    refHigh.setCoefficients (zygote::eq::dsp::design::highShelfBilinear (5000.0, 0.7071, 4.0, fs));
    const bool match = pageArg == "match";

    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (42);
    zygote::eq::dsp::Biquad resonance;
    resonance.setCoefficients (zygote::eq::dsp::design::peakingMatched (2500.0, 8.0, 10.0, fs));
    double b0 = 0, b1 = 0, b2 = 0, ph1 = 0, ph2 = 0;
    const int blocks = pageArg == "graphic" ? 300 : 1500; // 3 s, or 15 s for the analysis to settle
    for (int blk = 0; blk < blocks; ++blk)
    {
        const bool reference = match && blk < blocks / 2;
        if (match && (blk == 0 || blk == blocks / 2))
            processor.setMatchCapture (reference, false, ! reference);
        for (int i = 0; i < block; ++i)
        {
            // Paul Kellet's economy pink-noise filter on white noise, through a fixed resonance, plus two tones.
            const double white = rng.nextFloat() * 2.0 - 1.0;
            b0 = 0.99765 * b0 + white * 0.0990460;
            b1 = 0.96300 * b1 + white * 0.2965164;
            b2 = 0.57000 * b2 + white * 1.0526913;
            double v = resonance.process (0.12 * (b0 + b1 + b2 + white * 0.1848));
            ph1 += 2.0 * juce::MathConstants<double>::pi * 220.0 / fs;
            ph2 += 2.0 * juce::MathConstants<double>::pi * 2600.0 / fs;
            v += 0.05 * std::sin (ph1) + 0.02 * std::sin (ph2);
            if (reference)
                v = refHigh.process (refLow.process (v));
            buffer.setSample (0, i, (float) v);
            buffer.setSample (1, i, (float) v);
        }
        if (blk % 10 == 0)
            processor.runServiceOnce();
        processor.processBlock (buffer, midi);
        if (blk % 3 == 0)
            editor->refreshFromProcessor();
    }
    processor.setMatchCapture (false, false, false);
    processor.runServiceOnce();
    if (extraArg == "draw")
        editor->setDrawMode (true);
    for (int i = 0; i < 16; ++i) // lets the editor fetch the analysis results
        editor->refreshFromProcessor();

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
        return 1;
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    editorBase.reset();
    return 0;
}
