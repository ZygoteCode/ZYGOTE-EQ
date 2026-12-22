#pragma once

#include "DSP/Analysis/SpectrumAnalyzer.h"
#include "UI/Theme.h"

#include <functional>
#include <vector>

namespace zygote::eq::ui
{
/** Frequency response display (docs/ARCHITECTURE.md section 6).

    Draws, on a logarithmic frequency axis (20 Hz - 20 kHz) and a calibrated gain axis:
      - the analyser spectra (pre: filled, post: line) on their own dBFS scale (right axis);
      - the response of each band (thin), the target curve of the sliders (dashed), the actual
        response of the complete DSP chain (bold) and, optionally, target minus result;
      - one marker per band at its centre frequency and slider value (drag vertically to edit).
    Every curve is computed by the editor from the same EqDesign the audio path uses: nothing here
    is interpolated graphics. */
class ResponseDisplay final : public juce::Component
{
public:
    struct Curves
    {
        std::vector<float> freqs, target, actual, difference;
        std::vector<std::vector<float>> bands;
        std::vector<float> centres, sliderDb;
        std::vector<bool> selected;
        bool passFilters = false;
        // 0.6.0: phase (the latency removed) and group delay (the latency included) of what plays.
        std::vector<float> phaseDeg, groupDelayMs;
    };

    /** Live layers: adaptive bands (their current curves, from the measured gains), resonance
        candidates, problem regions and the auditioned band. */
    struct Overlays
    {
        struct Adaptive
        {
            float frequencyHz = 1000.0f, gainDb = 0.0f;
            bool enabled = false;
            std::vector<float> db; // current response of the band at the display frequencies
        };
        std::vector<Adaptive> adaptive;
        std::vector<float> adaptiveTotalDb; // what the adaptive bands and dynamic faders do now, added to the actual response
        std::vector<std::pair<float, float>> resonances; // frequency, confidence
        std::vector<std::pair<float, float>> problemRegions; // low, high (Hz)
        bool auditioning = false;
        float auditionHz = 1000.0f, auditionQ = 4.0f;
        juce::String listenLabel; // adaptive band listening, shown at the top
        struct StabilityPeak
        {
            float frequencyHz = 1000.0f, levelDb = 0.0f, excessDb = 0.0f;
        };
        std::vector<StabilityPeak> stabilityPeaks; // realised curve above the target between bands
    };

    struct Options
    {
        bool showPre = true, showPost = true, showBands = true, showDifference = false, peakHold = false;
        bool showPhase = false, showGroupDelay = false; // 0.6.0
        float rangeDb = 12.0f;
        float tiltDbPerOctave = 4.5f;
        float smoothingOctaves = 1.0f / 6.0f;
    };

    ResponseDisplay();

    void setCurves (Curves c);
    void setSpectra (const dsp::SpectrumAnalyzer* pre, const dsp::SpectrumAnalyzer* post);
    void setOptions (const Options& o);
    void setOverlays (Overlays o);
    [[nodiscard]] const std::vector<float>& displayFrequencies() const noexcept { return curves.freqs; }
    [[nodiscard]] const Options& getOptions() const noexcept { return options; }

    void paint (juce::Graphics&) override;
    /** Screen readers: an image whose description is the curve summary set by the editor. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::image);
    }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    std::function<void (int band)> onBandGestureBegin;
    std::function<void (int band, float gainDb)> onBandValue;
    std::function<void (int band)> onBandGestureEnd;
    /** Right-click away from the band markers: the frequency under the mouse (spectrum actions). */
    std::function<void (float frequencyHz)> onSpectrumMenu;

    /** A stored analyser curve (dB at hz, as the analyser reads them), drawn dashed; empty: none. */
    void setSnapshot (std::vector<float> hz, std::vector<float> db, const juce::String& label);
    /** The sidechain's spectrum (null: hidden). */
    void setSidechainSpectrum (const dsp::SpectrumAnalyzer* sc) { sidechain = sc; repaint(); }
    /** Another instance's output spectrum (1/6-octave bands) and its name; where it reaches this
        instance's output (within 3 dB or above), the region is shaded as masked. Empty: none. */
    void setMasking (std::vector<float> hz, std::vector<float> db, const juce::String& name);
    /** Masked regions found at the last paint: low and high edge (Hz) and how far the other is above. */
    struct MaskedRegion
    {
        float lowHz = 0.0f, highHz = 0.0f, excessDb = 0.0f;
    };
    [[nodiscard]] std::vector<MaskedRegion> maskedRegions() const;

    /** Alt + drag: audition the input around the frequency under the mouse (on = false stops). */
    std::function<void (bool on, float frequencyHz)> onAudition;

    /** Draw mode (or Ctrl + drag): dragging across the display sets every band the path crosses to
        the gain under the path (one gesture per band, so the whole stroke is one undo step). */
    void setDrawMode (bool on);
    [[nodiscard]] bool isDrawMode() const noexcept { return drawMode; }

private:
    juce::Rectangle<float> plot() const;
    float xFor (float hz) const;
    float hzFor (float x) const;
    float yFor (float db) const;
    float dbFor (float y) const;
    float ySpectrum (float dbfs) const;
    int bandNear (juce::Point<float> p) const;
    juce::Path curvePath (const std::vector<float>& db) const;
    void drawStroke (juce::Point<float> from, juce::Point<float> to);
    void drawSpectrum (juce::Graphics&, const dsp::SpectrumAnalyzer& a, bool filled, juce::Colour c) const;

    Curves curves;
    Options options;
    Overlays overlays;
    bool auditionDrag = false, drawMode = false, drawing = false;
    juce::Point<float> lastDraw;
    std::vector<int> drawnBands;
    const dsp::SpectrumAnalyzer* pre = nullptr;
    const dsp::SpectrumAnalyzer* post = nullptr;
    const dsp::SpectrumAnalyzer* sidechain = nullptr;
    std::vector<float> snapHz, snapDb, maskHz, maskDb;
    juce::String snapLabel, maskName;
    int dragBand = -1, hoverBand = -1;
    float dragStartDb = 0.0f, dragStartY = 0.0f;
    juce::Point<float> hover { -1.0f, -1.0f };
};

} // namespace zygote::eq::ui
