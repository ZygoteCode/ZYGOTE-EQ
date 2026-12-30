#pragma once

#include "Render/GlRenderer.h"
#include "Render/SoftwareRenderer.h"
#include "UI/GraphInteraction.h"
#include "UI/GraphScene.h"

#include <juce_opengl/juce_opengl.h>

#include <memory>
#include <mutex>
#include <thread>

namespace zygote::eq::ui
{
/** The graph on the screen: takes the mouse and the keys, hands them to GraphInteraction and shows GraphScene.

    The picture is drawn by the graphics card on JUCE's OpenGL thread, once per refresh of the monitor and
    without waiting for the message thread; the few ordinary components (bars, text fields, browser) are laid
    over it. While nothing moves (no audio, no mouse) drawing stops. Without a usable OpenGL 3.2 the same picture
    is made by the processor on a thread of its own, about 25 times a second. */
class GraphView final : public juce::Component, private juce::OpenGLRenderer, private juce::Timer, private juce::AsyncUpdater
{
public:
    enum class Graphics
    {
        Gpu,
        Cpu
    };

    explicit GraphView (ZygoteEqProcessor& processor);
    ~GraphView() override;

    [[nodiscard]] GraphInteraction& interaction() noexcept { return mouse; }
    [[nodiscard]] GraphScene& picture() noexcept { return scene; }
    /** Height of the bars above and below the graph. */
    void setBars (int top, int bottom);

    /** Starts drawing on root (the editor) and everything inside it. Call once root is on the desktop. */
    void start (juce::Component& root, Graphics wanted);
    void stop();
    [[nodiscard]] bool isUsingGpu() const noexcept { return gpu; }
    [[nodiscard]] juce::String getGraphicsInfo() const;
    /** Pictures per second over the last second (0 while the picture rests). */
    [[nodiscard]] double framesPerSecond() const noexcept { return resting.load() ? 0.0 : shownRate.load(); }

    /** Milliseconds of processor time one picture takes on the thread that draws. */
    [[nodiscard]] double millisecondsPerFrame() const noexcept { return frameMs.load(); }
    /** Tests, tools: the next picture of the graphics card (without the components over it) goes to receiver, on the
        thread that draws. It is read from a buffer of its own, never from a window. */
    void grabNext (std::function<void (juce::Image)> receiver);

    /** Tests, tools: advances the picture by some frames of 1/60 s and draws the last one with the processor. */
    void drawNow (int frames, float scale);

    /** Called about 60 times a second on the message thread. */
    std::function<void()> onTick;
    /** The graphics card could not be used and the processor took over. */
    std::function<void()> onFallback;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool keyPressed (const juce::KeyPress& key) override { return mouse.keyPressed (key); }
    void modifierKeysChanged (const juce::ModifierKeys&) override {}

private:
    /** The fonts of one display scale and the lists drawn with them. */
    struct Picture
    {
        explicit Picture (float scale) : frame (atlas) { atlas.build (scale); }
        render::Atlas atlas;
        render::Frame frame;
    };

    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    void timerCallback() override;
    void handleAsyncUpdate() override;
    void publish();
    void wake();
    void useScale (float scale);
    void openField (juce::Rectangle<float> box, const juce::String& text, std::function<void (juce::String)> done);
    void closeField (bool accept);
    void runCpu();
    void useSpareProcessors();
    void stopCpu();
    void countFrame (double now);
    void grab (int w, int h, float scale, const render::Frame& frame);
    [[nodiscard]] static GraphInteraction::Mods modsOf (const juce::MouseEvent& e) noexcept;
    [[nodiscard]] static double seconds() noexcept { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    ZygoteEqProcessor& processor;
    GraphInteraction mouse;
    GraphScene scene;
    std::mutex sceneLock; // the scene belongs to the thread that draws; while the picture rests the timer looks for news
    int topBar = 48, bottomBar = 40;

    // Message thread -> thread that draws.
    std::mutex stateLock;
    GraphState shared;
    std::shared_ptr<Picture> picture1;
    std::uint32_t published = 0;

    // Thread that draws.
    GraphState local;
    std::uint32_t localVersion = ~0u;
    render::GlRenderer renderer;
    double lastFrame = 0.0, rateFrom = 0.0, lastHand = 0.0, fastRate = 0.0;
    int rateCount = 0, still = 0;
    std::atomic<double> shownRate { 0.0 }, frameMs { 0.0 };
    std::mutex grabLock;
    std::function<void (juce::Image)> grabber;
    juce::String cardName; // under stateLock
    std::atomic<bool> resting { false }, failed { false };
    std::atomic<float> wantedScale { 1.0f };

    juce::OpenGLContext context;
    juce::Component* root = nullptr;
    bool gpu = false, attached = false, sleeping = false;
    int swapInterval = -1, ticksWithoutContext = 0;
    juce::String graphicsInfo;

    // Processor drawing.
    render::SoftwareRenderer software;
    std::thread cpuThread;
    std::atomic<bool> cpuRun { false };
    std::mutex imageLock;
    juce::Image cpuImage;

    std::unique_ptr<juce::TextEditor> field;
    std::function<void (juce::String)> fieldDone;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphView)
};

} // namespace zygote::eq::ui
