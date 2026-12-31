#include "UI/GraphView.h"

#include "UI/Theme.h"
#include "Utilities/PreciseSleep.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::ui
{
namespace
{
    constexpr float kNotch = 60.0f / 256.0f; // one step of a mouse wheel in JUCE's units
    std::atomic<int> numGpuViews { 0 };

    class ValueField final : public juce::TextEditor
    {
    public:
        ValueField()
        {
            setFont (font (15.0f, true));
            setJustification (juce::Justification::centred);
            setIndents (6, 3);
            setColour (backgroundColourId, juce::Colour (0xf0141821));
            setColour (textColourId, juce::Colours::white);
            setColour (outlineColourId, juce::Colours::white.withAlpha (0.35f));
            setColour (focusedOutlineColourId, colours::accent);
            setColour (highlightColourId, colours::accent.withAlpha (0.45f));
            setColour (highlightedTextColourId, juce::Colours::white);
            setSelectAllWhenFocused (true);
        }
    };
} // namespace

GraphView::GraphView (ZygoteEqProcessor& p) : processor (p), mouse (p), scene (p)
{
    setWantsKeyboardFocus (true);
    setTitle ("Equalizer graph");
    setDescription ("Every band is a point on the graph. Press H for the gestures.");
    picture1 = std::make_shared<Picture> (1.0f);
    mouse.measure = [this] (render::Font f, const juce::String& t) { return picture1->atlas.width (f, t); };
    mouse.spectrum = [this] (std::vector<float>& hz, std::vector<float>& db) { scene.copySpectrum (hz, db); };
    mouse.onChange = [this] { publish(); };
    mouse.onType = [this] (juce::Rectangle<float> box, juce::String t, std::function<void (juce::String)> done) { openField (box, t, std::move (done)); };
    startTimerHz (60);
}

GraphView::~GraphView()
{
    stopTimer();
    cancelPendingUpdate();
    stop();
    mouse.onChange = nullptr;
}

void GraphView::setBars (int top, int bottom)
{
    topBar = top;
    bottomBar = bottom;
    resized();
}

void GraphView::start (juce::Component& rootToUse, Graphics wanted)
{
    stop();
    root = &rootToUse;
    failed = false;
    if (wanted == Graphics::Gpu)
    {
        context.setRenderer (this);
        context.setPreferredVersion (juce::OpenGLVersion { 3, 2 });
        context.setPreferredProfile (juce::OpenGLProfile::core);
        context.setComponentPaintingEnabled (true);
        context.setContinuousRepainting (true);
        juce::OpenGLPixelFormat format (8, 8, 0, 0);
        context.setPixelFormat (format);
        context.attachTo (*root);
        attached = gpu = true;
        graphicsInfo.clear();
        ticksWithoutContext = 0;
        ++numGpuViews;
        sleeping = false;
        resting = false;
        return;
    }
    gpu = false;
    graphicsInfo = "processor";
    cpuRun = true;
    useSpareProcessors();
    cpuThread = std::thread ([this] { runCpu(); });
}

void GraphView::stop()
{
    if (attached)
    {
        context.detach();
        attached = false;
        --numGpuViews;
    }
    gpu = false;
    stopCpu();
}

juce::String GraphView::getGraphicsInfo() const
{
    return graphicsInfo;
}

void GraphView::grabNext (std::function<void (juce::Image)> receiver)
{
    const std::lock_guard<std::mutex> guard (grabLock);
    grabber = std::move (receiver);
}

// ---- the thread that draws ----------------------------------------------------------------------

void GraphView::newOpenGLContextCreated()
{
    juce::gl::loadFunctions();
    swapInterval = -1;
    localVersion = ~0u;
    if (const auto* name = reinterpret_cast<const char*> (juce::gl::glGetString (juce::gl::GL_RENDERER)))
    {
        const std::lock_guard<std::mutex> guard (stateLock);
        cardName = juce::String (juce::CharPointer_UTF8 (name));
    }
    if (! renderer.create())
    {
        failed = true;
        triggerAsyncUpdate();
    }
}

void GraphView::openGLContextClosing()
{
    renderer.destroy();
}

void GraphView::countFrame (double now)
{
    ++rateCount;
    if (now - rateFrom >= 1.0)
    {
        shownRate = rateCount / (now - rateFrom);
        rateFrom = now;
        rateCount = 0;
    }
}

void GraphView::renderOpenGL()
{
    if (failed || ! renderer.isReady())
        return;
    // One editor waits for the monitor by itself; with several open every wait would add up, so none does and the
    // limit below paces them.
    const int interval = numGpuViews.load() > 1 ? 0 : 1;
    if (interval != swapInterval)
    {
        swapInterval = interval;
        context.setSwapInterval (interval);
    }
    double now = seconds();
    if (local.mouseInside || local.mouseDown || lastHand == 0.0)
        lastHand = now;
    // With the hand elsewhere for a while, every second refresh of a fast monitor (100 Hz and more) is enough for the
    // spectrum and leaves the processor to the music.
    const bool calm = now - lastHand > 4.0 && fastRate > 98.0;
    if (! calm && shownRate.load() > 1.0 && now - lastHand < 3.0)
        fastRate = shownRate.load();
    // A hidden window does not wait for the monitor: never more than about 360 pictures a second.
    const double least = calm ? 1.55 / fastRate : 1.0 / 360.0;
    if (const double wait = lastFrame + least - now; wait > 0.0 && wait <= least)
    {
        preciseSleep (wait);
        now = seconds();
    }
    lastFrame = now;

    std::shared_ptr<Picture> p;
    {
        const std::lock_guard<std::mutex> guard (stateLock);
        if (shared.version != localVersion)
        {
            local = shared;
            localVersion = shared.version;
            still = 0;
        }
        p = picture1;
    }
    const auto scale = (float) context.getRenderingScale();
    if (std::abs (scale - p->atlas.builtFor()) > 0.004f && std::abs (scale - wantedScale.load()) > 0.004f)
    {
        wantedScale = scale;
        triggerAsyncUpdate(); // new fonts for this display
    }
    int view[4] {};
    juce::gl::glGetIntegerv (juce::gl::GL_VIEWPORT, view);
    if (view[2] <= 0 || view[3] <= 0 || local.width < 10.0f)
        return;
    {
        const std::lock_guard<std::mutex> guard (sceneLock);
        scene.frame (now, local, p->frame, scale);
        still = scene.isMoving() ? 0 : still + 1;
    }
    grab (view[2], view[3], scale, p->frame);
    renderer.render (context.getFrameBufferID(), view[2], view[3], (float) view[2] / scale, (float) view[3] / scale, p->frame);
    frameMs = frameMs.load() + 0.05 * (1000.0 * (seconds() - now) - frameMs.load());
    resting = still > 40;
    countFrame (now);
}

void GraphView::grab (int w, int h, float scale, const render::Frame& frame)
{
    std::function<void (juce::Image)> receiver;
    {
        const std::lock_guard<std::mutex> guard (grabLock);
        receiver = std::exchange (grabber, nullptr);
    }
    if (! receiver)
        return;
    // The same picture once more, into a buffer of its own: what is on a window or on the screen is never read.
    using namespace juce::gl;
    GLuint texture = 0, buffer = 0;
    glGenTextures (1, &texture);
    glGenFramebuffers (1, &buffer);
    glBindTexture (GL_TEXTURE_2D, texture);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glBindFramebuffer (GL_FRAMEBUFFER, buffer);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    renderer.render (buffer, w, h, (float) w / scale, (float) h / scale, frame);
    glBindFramebuffer (GL_FRAMEBUFFER, buffer);
    std::vector<std::uint8_t> bytes ((std::size_t) (w * h * 4));
    glReadPixels (0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    glBindFramebuffer (GL_FRAMEBUFFER, context.getFrameBufferID());
    glDeleteFramebuffers (1, &buffer);
    glDeleteTextures (1, &texture);
    juce::Image image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
    {
        juce::Image::BitmapData bits (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto* c = bytes.data() + 4 * ((h - 1 - y) * w + x);
                bits.setPixelColour (x, y, juce::Colour (c[0], c[1], c[2]));
            }
    }
    receiver (image);
}

void GraphView::runCpu()
{
    while (cpuRun)
    {
        const double now = seconds();
        std::shared_ptr<Picture> p;
        {
            const std::lock_guard<std::mutex> guard (stateLock);
            if (shared.version != localVersion)
            {
                local = shared;
                localVersion = shared.version;
                still = 0;
            }
            p = picture1;
        }
        if (local.width > 10.0f && still < 3)
        {
            const float scale = p->atlas.builtFor();
            {
                const std::lock_guard<std::mutex> guard (sceneLock);
                scene.frame (now, local, p->frame, scale);
                still = scene.isMoving() ? 0 : still + 1;
            }
            juce::Image image (juce::Image::RGB, juce::jmax (1, juce::roundToInt (local.width * scale)), juce::jmax (1, juce::roundToInt (local.height * scale)), false, juce::SoftwareImageType());
            software.render (image, scale, p->frame);
            {
                const std::lock_guard<std::mutex> guard (imageLock);
                cpuImage = image;
            }
            countFrame (now);
            triggerAsyncUpdate();
        }
        resting = still >= 3;
        const double left = now + 0.033 - seconds();
        std::this_thread::sleep_for (std::chrono::duration<double> (juce::jlimit (0.004, 0.033, left)));
    }
}

void GraphView::stopCpu()
{
    cpuRun = false;
    if (cpuThread.joinable())
        cpuThread.join();
}

void GraphView::useSpareProcessors()
{
    software.setThreads (juce::jlimit (1, 6, juce::SystemStats::getNumPhysicalCpus() - 1));
}

void GraphView::drawNow (int frames, float scale)
{
    useSpareProcessors();
    useScale (scale);
    mouse.tick();
    publish();
    const std::lock_guard<std::mutex> guard (sceneLock);
    double now = lastFrame > 0.0 ? lastFrame : 1.0;
    for (int i = 0; i < frames; ++i)
        scene.frame (now += 1.0 / 60.0, mouse.state(), picture1->frame, scale);
    lastFrame = now;
    juce::Image image (juce::Image::RGB, juce::roundToInt ((float) getWidth() * scale), juce::roundToInt ((float) getHeight() * scale), false, juce::SoftwareImageType());
    software.render (image, scale, picture1->frame);
    const std::lock_guard<std::mutex> lock (imageLock);
    cpuImage = image;
    gpu = false;
}

// ---- message thread -----------------------------------------------------------------------------

void GraphView::publish()
{
    {
        const std::lock_guard<std::mutex> guard (stateLock);
        shared = mouse.state();
    }
    published = mouse.state().version;
    wake();
}

void GraphView::wake()
{
    resting = false;
    if (sleeping && attached)
    {
        sleeping = false;
        context.setContinuousRepainting (true);
    }
}

void GraphView::useScale (float scale)
{
    if (std::abs (scale - picture1->atlas.builtFor()) < 0.004f)
        return;
    auto next = std::make_shared<Picture> (scale);
    const std::lock_guard<std::mutex> guard (stateLock);
    picture1 = std::move (next);
}

void GraphView::handleAsyncUpdate()
{
    if (failed)
    {
        failed = false;
        if (attached && root != nullptr)
        {
            // This card cannot draw it: the processor does.
            auto* r = root;
            const auto reason = renderer.getError();
            start (*r, Graphics::Cpu);
            graphicsInfo = "processor (" + reason + ")";
            r->repaint();
            if (onFallback)
                onFallback();
        }
        return;
    }
    if (gpu)
    {
        useScale (wantedScale.load());
        publish();
        return;
    }
    if (cpuRun)
    {
        if (auto* peer = getPeer())
            useScale (juce::jmin (1.25f, (float) (peer->getPlatformScaleFactor() * getApproximateScaleFactorForComponent (this)))); // not more pixels than it can draw smoothly
        repaint();
    }
}

void GraphView::timerCallback()
{
    mouse.tick();
    if (onTick)
        onTick();
    if (published != mouse.state().version)
        publish();
    if (attached && graphicsInfo.isEmpty())
    {
        {
            const std::lock_guard<std::mutex> guard (stateLock);
            graphicsInfo = cardName;
        }
        if (graphicsInfo.isEmpty() && root != nullptr && root->isShowing() && context.getRawContext() == nullptr && ++ticksWithoutContext > 120)
        {
            // Two seconds on the screen without a context (remote desktop, no driver): the processor draws.
            failed = true;
            triggerAsyncUpdate();
            return;
        }
    }
    if (resting)
    {
        bool news = false;
        if (sceneLock.try_lock())
        {
            news = scene.hasNews();
            sceneLock.unlock();
        }
        if (news)
        {
            {
                const std::lock_guard<std::mutex> guard (stateLock);
                shared.version ^= 0x80000000u; // wakes a thread that counts still pictures; no state has this bit, so the next one is new too
            }
            wake();
        }
        else if (! sleeping && attached)
        {
            sleeping = true;
            context.setContinuousRepainting (false);
        }
    }
    const auto c = juce::MouseCursor (mouse.cursor());
    if (! (c == getMouseCursor()))
        setMouseCursor (c);
}

void GraphView::paint (juce::Graphics& g)
{
    if (gpu)
        return; // the graphics card has drawn it already
    const std::lock_guard<std::mutex> guard (imageLock);
    if (cpuImage.isValid())
        g.drawImage (cpuImage, getLocalBounds().toFloat());
    else
        g.fillAll (colours::background);
}

void GraphView::resized()
{
    if (getWidth() > 0 && getHeight() > 0)
        mouse.setLayout ((float) getWidth(), (float) getHeight(), (float) topBar, (float) bottomBar);
}

GraphInteraction::Mods GraphView::modsOf (const juce::MouseEvent& e) noexcept
{
    GraphInteraction::Mods m;
    m.shift = e.mods.isShiftDown();
    m.ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
    m.alt = e.mods.isAltDown();
    m.left = e.mods.isLeftButtonDown();
    m.right = e.mods.isRightButtonDown();
    m.middle = e.mods.isMiddleButtonDown();
    return m;
}

void GraphView::mouseMove (const juce::MouseEvent& e)
{
    mouse.mouseMove ({ e.position.x, e.position.y }, modsOf (e));
    setMouseCursor (juce::MouseCursor (mouse.cursor()));
}

void GraphView::mouseExit (const juce::MouseEvent&)
{
    mouse.mouseExit();
}

void GraphView::mouseDown (const juce::MouseEvent& e)
{
    closeField (true);
    if (e.getNumberOfClicks() > 1 && (mouse.state().offer.duel || mouse.isUsedUp ({ e.position.x, e.position.y })))
        return; // a double-click is one answer
    if (! hasKeyboardFocus (true) && isShowing())
        grabKeyboardFocus();
    mouse.mouseDown ({ e.position.x, e.position.y }, modsOf (e));
}

void GraphView::mouseDrag (const juce::MouseEvent& e)
{
    mouse.mouseDrag ({ e.position.x, e.position.y }, modsOf (e));
    setMouseCursor (juce::MouseCursor (mouse.cursor()));
}

void GraphView::mouseUp (const juce::MouseEvent& e)
{
    mouse.mouseUp ({ e.position.x, e.position.y }, modsOf (e));
}

void GraphView::mouseDoubleClick (const juce::MouseEvent& e)
{
    mouse.mouseDoubleClick ({ e.position.x, e.position.y }, modsOf (e));
}

void GraphView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // Some systems turn a wheel with Shift held into a sideways one.
    const float d = std::abs (w.deltaY) >= std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    mouse.mouseWheel ({ e.position.x, e.position.y }, (w.isReversed ? -d : d) / kNotch, modsOf (e));
}

void GraphView::openField (juce::Rectangle<float> box, const juce::String& text, std::function<void (juce::String)> done)
{
    closeField (false);
    field = std::make_unique<ValueField>();
    fieldDone = std::move (done);
    addAndMakeVisible (*field);
    auto b = box.expanded (1.0f, 2.0f).toNearestInt();
    b.setX (juce::jlimit (4, juce::jmax (4, getWidth() - b.getWidth() - 4), b.getX()));
    b.setY (juce::jlimit (4, juce::jmax (4, getHeight() - b.getHeight() - 4), b.getY()));
    field->setBounds (b);
    field->setText (text, juce::dontSendNotification);
    field->onReturnKey = [this] { closeField (true); };
    field->onEscapeKey = [this] { closeField (false); };
    field->onFocusLost = [this] { closeField (true); };
    if (isShowing())
        field->grabKeyboardFocus();
    field->selectAll();
}

void GraphView::closeField (bool accept)
{
    if (field == nullptr)
        return;
    const auto text = field->getText();
    auto done = std::move (fieldDone);
    // The field may be calling: it goes when this message has been handled.
    auto old = std::shared_ptr<juce::TextEditor> (std::move (field));
    old->onReturnKey = old->onEscapeKey = old->onFocusLost = nullptr;
    old->setVisible (false);
    juce::MessageManager::callAsync ([old] {});
    if (accept && done && text.isNotEmpty())
        done (text);
    if (isShowing())
        grabKeyboardFocus();
}

} // namespace zygote::eq::ui
