#pragma once

#include "DSP/Analysis/LiveSpectrum.h"
#include "PluginProcessor/PluginProcessor.h"
#include "Render/Frame.h"
#include "UI/GraphState.h"

#include <memory>
#include <mutex>
#include <vector>

namespace zygote::eq::ui
{
/** A value on a spring: arrives fast, may swing a little. */
struct Spring
{
    float x = 0.0f, v = 0.0f;
    /** True while it moves. hertz: speed; damping 1: no overshoot. */
    bool step (float target, double dt, float hertz, float damping) noexcept
    {
        const float w = 6.2831853f * hertz;
        for (double left = std::min (dt, 0.1); left > 0.0; left -= 0.004)
        {
            const auto h = (float) std::min (left, 0.004);
            v += h * (w * w * (target - x) - 2.0f * damping * w * v);
            x += h * v;
        }
        if (std::abs (target - x) < 1.0e-3f && std::abs (v) < 1.0e-2f)
        {
            x = target;
            v = 0.0f;
            return false;
        }
        return true;
    }
};

/** The moving picture of the equalizer (docs/GRAPH_EQ.md). One call of frame() per screen refresh, on the
    thread that draws: it reads the parameters and the meters directly (atomics), so the picture never waits for
    the message thread, and glides everything that changed towards its new place.

    The curve is not an illustration: it is computed from the filters that play (EqDesign for the zero-latency
    cascades, the measured taps for the linear and natural phase FIRs) plus what the dynamic bands do at this
    moment. When nothing moves, what is drawn is exactly the response of the audio path. */
class GraphScene
{
    static constexpr int kHeatBins = 72; // of 1.5 dB, up from -108 dBFS

public:
    explicit GraphScene (ZygoteEqProcessor& processor);

    /** now: seconds, monotonic. */
    void frame (double now, const GraphState& state, render::Frame& out, float scale);
    /** Something still moved in the last picture: the next one will differ. */
    [[nodiscard]] bool isMoving() const noexcept { return moving; }
    /** Something changed since the last picture (parameters, audio): cheap, called while the picture rests. */
    [[nodiscard]] bool hasNews() noexcept;

    /** The curve as last drawn (tests, tools): dB at a frequency for a placement, linear between the drawn points. */
    [[nodiscard]] double drawnCurveDb (double frequency, dsp::StereoMode placement = dsp::StereoMode::Stereo) const noexcept;
    /** The same for the group delay (GraphOptions::phaseView 2), milliseconds. */
    [[nodiscard]] double drawnDelayMs (double frequency) const noexcept { return onLine (delayMs, frequency); }
    /** The spectrum of the output as last shown, for the message thread (peaks to grab). */
    void copySpectrum (std::vector<float>& frequencies, std::vector<float>& db) const;

private:
    struct BandView
    {
        bool present = false, dying = false; // present: drawn (also while it disappears)
        dsp::BandSettings shown;             // gliding values
        dsp::BandSettings before;            // the shape it had before the last change of structure
        float morph = 1.0f;                  // 0: before .. 1: shown
        float life = 0.0f;                   // 0 absent .. 1 there
        float hover = 0.0f, select = 0.0f, active = 1.0f, focus = 0.0f, handles = 0.0f;
        Spring size;
        float liveDb = 0.0f, actionDb = 0.0f; // what the whole band does now; the largest change it makes, spectral bands included
        float levelDb = -120.0f, thresholdDb = -120.0f; // gliding, for the zone
        std::array<float, kHeatBins> heat {};           // how long the level has stayed at each height, over some seconds
        double bornAt = -10.0;
        std::vector<float> db, delta, reach; // static curve, what the dynamics add now, the curve at full range
        bool dynamic = false;
    };
    /** The last seconds of a dynamic band, for its read-out: three numbers every 25 ms. */
    struct Trace
    {
        static constexpr int kPoints = 180;
        std::array<float, kPoints> level, start, action;
        Trace()
        {
            level.fill (-120.0f);
            start.fill (-120.0f);
            action.fill (0.0f);
        }
    };
    struct Spark
    {
        float x, y, vx, vy, age, life, size;
        render::Rgba colour;
    };
    struct Wave
    {
        float x, y, age, size;
        render::Rgba colour;
    };

    void readAudio (double now, double dt, const GraphState& s);
    void glide (double now, double dt, const GraphState& s);
    void computeCurves();
    void computeSamples (bool fir);
    void computeCorrection (bool fir);
    void drawBackground (double dt, const GraphState& s);
    void drawGrid (const GraphState& s);
    void drawSpectrum (const GraphState& s);
    void drawBands (const GraphState& s);
    void drawTotal (const GraphState& s);
    void drawPhase (const GraphState& s);
    void drawDelay();
    /** Value of a drawn line (one number per point of hz) at a frequency. */
    [[nodiscard]] double onLine (const std::vector<float>& line, double frequency) const noexcept;
    void drawNodes (double now, const GraphState& s);
    void drawHandles (const GraphState& s);
    void drawZone (int band, float alpha, const GraphState& s);
    void drawSpectralZone (int band, float alpha, const GraphState& s);
    void drawTrace (juce::Rectangle<float> box, int band, float alpha);
    void readBells();
    void drawSound (const GraphState& s);
    void drawOffer (double now, double dt, const GraphState& s); // GraphSceneAdvice.cpp
    void drawGhost (double now, const GraphState& s);
    void drawMarks (double now, const GraphState& s);
    void drawSketch (const GraphState& s);
    void drawHud (double dt, const GraphState& s);
    void drawWheel (double now, double dt, const GraphState& s);
    void drawMeters (double now, double dt, const GraphState& s);
    void drawPiano (const GraphState& s);
    void drawTexts (double now, double dt, const GraphState& s);
    void drawHelp (double dt, const GraphState& s);
    void drawEffects (double dt);

    [[nodiscard]] double pointDb (const BandView& v) const noexcept; // height of the point
    [[nodiscard]] render::Pt nodeAt (int band) const noexcept;
    [[nodiscard]] float curveY (float db) const noexcept; // clamped just outside the plane
    [[nodiscard]] float edgeFade (float y) const noexcept; // a curve that leaves the plane fades
    [[nodiscard]] render::Rgba colourAt (double frequency) const noexcept { return frequencyColour (frequency, colourBlind); }
    /** The points of x, y between first and last that a line needs to stay within tolerance pixels of all of them. */
    static void thin (const std::vector<float>& x, const std::vector<float>& y, int first, int last, float tolerance, float longest, std::vector<int>& kept);
    void burst (render::Pt at, render::Rgba colour);
    /** value -> target; true while it moves. */
    bool ease (float& value, float target, double dt, double tau) noexcept;

    ZygoteEqProcessor& processor;
    params::ParameterReader reader;
    render::Frame* out = nullptr;

    double lastNow = 0.0, startedAt = -1.0, sampleRate = 48000.0;
    float reveal = 0.0f; // the opening
    bool moving = true, colourBlind = false, motion = true, blind = false;

    GraphPlane plane; // gliding view
    bool planeKnown = false;
    std::array<BandView, (std::size_t) dsp::kNumBands> bands;
    dsp::EqParameters live, shownParameters, settings; // what is heard, what is drawn on its way there, what the parameters say
    dsp::DesignFollower design;
    bool curvesDirty = true;
    // The bells of the spectral bands, as they play now, by placement.
    std::shared_ptr<const dsp::SpectralGrid> grid;
    std::array<std::array<float, dsp::SpectralGrid::kMaxChannels>, (std::size_t) dsp::kNumStereoModes> bells {};
    std::array<bool, (std::size_t) dsp::kNumStereoModes> ringing {};
    std::array<float, dsp::SpectralGrid::kMaxChannels> rowLevel {}, rowStart {}; // of the spectral band under the hand
    int rowBand = -1;
    std::vector<Trace> traces { (std::size_t) dsp::kNumBands };
    int traceAt = 0;
    double traceTime = 0.0;

    // Sample points of the curves: every two pixels, more where the curve bends, and exactly on every band.
    std::vector<float> xs;
    std::vector<double> hz, halfSine; // frequency and sin^2 (w / 2) of every point
    std::array<std::vector<float>, (std::size_t) dsp::kNumStereoModes> placed, placedLive; // static, and with the dynamics
    std::array<bool, (std::size_t) dsp::kNumStereoModes> placedUsed {};
    std::unique_ptr<dsp::LinearPhaseEngine::Realised> realised;
    std::uint32_t realisedVersion = 0;
    std::array<std::vector<std::pair<double, float>>, (std::size_t) dsp::kNumStereoModes> correction; // (log f, dB): FIR minus its design
    bool correctionValid = false;
    float firShare = 0.0f; // 1: the drawn curve is the measured FIR
    bool dynamicNow = false;

    // Spectra: every two pixels.
    dsp::LiveSpectrum pre, post, side;
    std::vector<float> spectrumHz, spectrumOctave, fifo; // octaves from 1 kHz, for the tilt
    std::vector<render::Rgba> spectrumColour;
    GraphPlane spectrumPlane;
    bool spectrumSafe = false;
    bool heardAudio = false;
    mutable std::mutex spectrumLock;
    std::vector<float> sharedHz, sharedDb;
    double sharedAt = -1.0;

    // Meters: input left and right, output left and right.
    std::array<float, 4> meterDb { -120.0f, -120.0f, -120.0f, -120.0f }, meterHold { -120.0f, -120.0f, -120.0f, -120.0f };
    std::array<double, 4> meterHoldAt {};
    float peakDb = -120.0f, loudness = -120.0f, bypassShade = 0.0f, listenShade = 0.0f, meterAlpha = 0.0f, inputHover = 0.0f, outputHover = 0.0f;
    std::vector<float> keptHz, keptDb; // a spectrum kept to compare
    int spectrumKeeps = 0;
    std::vector<float> delayMs;
    int meterResets = 0;

    std::array<float, 6> aurora {};
    int hudBand = -1;
    GraphOffer shownOffer; // the last one, to fade it out
    float offerAlpha = 0.0f, soundShift = -1000.0f;
    float hudAlpha = 0.0f, helpAlpha = 0.0f, noticeAlpha = 0.0f, mouseLight = 0.0f, ghostAlpha = 0.0f, previewAlpha = 0.0f, flagAlpha = 0.0f;
    Spring wheelOpen;
    render::Pt light { -1000.0f, -1000.0f };
    // The last read-out, menu, ghost and notice, to fade them out.
    juce::Rectangle<float> hudBox;
    std::vector<HudItem> hudItems;
    std::vector<WheelItem> wheelItems;
    std::vector<float> wheelHover, markHover;
    render::Pt wheelAt;
    juce::String wheelTitle, wheelDetail, noticeText;
    dsp::BandSettings ghostBand;
    render::Rgba hudColour;

    std::vector<Spark> sparks;
    std::vector<Wave> waves;
    juce::Random random { 20261230 };

    std::vector<double> power;
    std::vector<int> keep;
    std::vector<render::Pt> pts, pts2;
    std::vector<render::Rgba> tints, tints2;
    std::vector<float> ys, heights;
};

/** A small picture of a shape (menu, read-out). */
void drawShapeIcon (render::DrawList& list, dsp::BandShape shape, float cx, float cy, float w, float h, float thickness, render::Rgba c);

} // namespace zygote::eq::ui
