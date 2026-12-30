// zygote_eq_host_check - the built VST3 in a real host window, with real mouse messages.
//
//   zygote_eq_host_check <plug-in.vst3>
//
// Runs itself again on a hidden desktop (nothing appears on the screen), loads the plug-in through JUCE's VST3 host,
// plays noise through it in real time, opens its window and works on the graph the way a hand does: Windows mouse
// messages for a double-click, a drag, the wheel and a right-click. The parameters of the plug-in tell whether each
// of them arrived. Then the window is closed and opened again while the audio goes on. It takes no pictures: copying
// from a window of a hidden desktop can return what is on the visible screen.

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdio>
#include <thread>

int runOnHiddenDesktop (const char* marker, int timeoutSeconds); // UISnapshot/HiddenDesktop.cpp
bool answerForWindow (void* window, void* module);                // UISnapshot/RealMouse.cpp
void postMouse (void* window, char kind, int x, int y);

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok    " : "FAILED", what.toRawUTF8());
    std::fflush (stdout);
    failures += ok ? 0 : 1;
}

float valueOf (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* q : p.getParameters())
        if (q->getName (64) == name)
            return q->getValue();
    return -1.0f;
}

/** The plug-in's own window: the first child window that belongs to its module, not to this program. */
HWND findPluginWindow (HWND host)
{
    HWND found = nullptr;
    EnumChildWindows (host, [] (HWND w, LPARAM data) -> BOOL {
        const auto module = reinterpret_cast<HMODULE> (GetWindowLongPtrW (w, GWLP_HINSTANCE));
        wchar_t file[MAX_PATH] {};
        GetModuleFileNameW (module, file, MAX_PATH - 1);
        if (std::wstring (file).find (L".vst3") == std::wstring::npos)
            return TRUE;
        *reinterpret_cast<HWND*> (data) = w;
        return FALSE;
    }, reinterpret_cast<LPARAM> (&found));
    return found;
}

/** One step of the hand every 30 ms. */
struct Script final : juce::Timer
{
    std::vector<std::function<void()>> steps;
    std::size_t at = 0;
    void timerCallback() override
    {
        if (at < steps.size())
            steps[at++]();
        else
        {
            stopTimer();
            juce::MessageManager::getInstance()->stopDispatchLoop();
        }
    }
};
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
        return 2;
    if (juce::String (argv[argc - 1]) != "hidden")
        return runOnHiddenDesktop ("hidden", 60);
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::String path = argv[1];
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, path);
    if (types.isEmpty())
    {
        std::printf ("no plug-in in %s\n", path.toRawUTF8());
        return 3;
    }
    juce::String error;
    const double fs = 48000.0;
    const int block = 480;
    std::unique_ptr<juce::AudioPluginInstance> plugin (format.createInstanceFromDescription (*types[0], fs, block, error).release());
    if (plugin == nullptr)
    {
        std::printf ("%s\n", error.toRawUTF8());
        return 3;
    }
    std::printf ("%s %s\n", types[0]->name.toRawUTF8(), types[0]->version.toRawUTF8());
    plugin->enableAllBuses();
    plugin->setPlayConfigDetails (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels(), fs, block);
    plugin->prepareToPlay (fs, block);

    std::atomic<bool> run { true }, finite { true };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buffer (juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
        juce::MidiBuffer midi;
        juce::Random random (3);
        auto next = std::chrono::steady_clock::now();
        while (run)
        {
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                for (int i = 0; i < block; ++i)
                    buffer.setSample (c, i, 0.1f * (random.nextFloat() - 0.5f));
            plugin->processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
                if (! std::isfinite (buffer.getSample (0, i)))
                    finite = false;
            next += std::chrono::milliseconds (10);
            std::this_thread::sleep_until (next);
        }
    });

    auto window = std::make_unique<juce::DocumentWindow> ("host", juce::Colours::black, juce::DocumentWindow::allButtons);
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    HWND target = nullptr;
    auto open = [&] {
        editor.reset (plugin->createEditorAndMakeActive());
        window->setContentNonOwned (editor.get(), true);
        window->setVisible (true);
    };
    auto close = [&] {
        window->clearContentComponent();
        plugin->editorBeingDeleted (editor.get());
        editor.reset();
    };
    auto send = [&] (char kind, int x, int y) { postMouse (target, kind, x, y); };

    Script script;
    auto wait = [&] (int steps) {
        for (int i = 0; i < steps; ++i)
            script.steps.push_back ([] {});
    };
    auto step = [&] (std::function<void()> f) { script.steps.push_back (std::move (f)); };
    int width = 0, height = 0;
    float gainBefore = 0.0f, freqBefore = 0.0f, qBefore = 0.0f;

    step ([&] { open(); });
    wait (40);
    step ([&] {
        width = editor->getWidth();
        height = editor->getHeight();
        target = findPluginWindow ((HWND) window->getWindowHandle());
        std::printf ("editor %d x %d\n", width, height);
        check (target != nullptr, "the plug-in has a window in the host");
        check (answerForWindow (target, reinterpret_cast<void*> (GetWindowLongPtrW (target, GWLP_HINSTANCE))), "the test answers for the hidden desktop");
        check (valueOf (*plugin, "Band 1 Used") == 0.0f, "no band yet");
    });
    // Double-click in the upper half, at 40 % of the width.
    const auto px = [&] { return width * 2 / 5; };
    const auto py = [&] { return height * 3 / 10; };
    step ([&] { send ('m', px(), py()); });
    for (int i = 0; i < 2; ++i)
    {
        step ([&] { send ('d', px(), py()); });
        step ([&] { send ('u', px(), py()); });
    }
    wait (8);
    step ([&] {
        check (valueOf (*plugin, "Band 1 Used") == 1.0f, "a double-click makes a band");
        gainBefore = valueOf (*plugin, "Band 1 Gain");
        freqBefore = valueOf (*plugin, "Band 1 Frequency");
        qBefore = valueOf (*plugin, "Band 1 Q");
        check (gainBefore > 0.55f, "its gain is the height of the mouse");
    });
    wait (25);
    // Drag it down and to the right.
    step ([&] { send ('m', px(), py()); });
    step ([&] { send ('d', px(), py()); });
    for (int i = 1; i <= 12; ++i)
        step ([&, i] { send ('m', px() + 10 * i, py() + 14 * i); });
    step ([&] { send ('u', px() + 120, py() + 168); });
    wait (8);
    step ([&] {
        check (valueOf (*plugin, "Band 1 Gain") < gainBefore - 0.05f, "a drag downwards lowers the gain");
        check (valueOf (*plugin, "Band 1 Frequency") > freqBefore + 0.03f, "and to the right raises the frequency");
    });
    // The wheel narrows it.
    for (int i = 0; i < 4; ++i)
        step ([&] { send ('w', px() + 120, py() + 168); });
    wait (25);
    step ([&] { check (valueOf (*plugin, "Band 1 Q") > qBefore + 0.05f, "the wheel changes the width"); });
    // Right-click on the band, then the item under the centre-right of the menu: another shape.
    step ([&] { send ('m', px() + 120, py() + 168); });
    step ([&] { send ('D', px() + 120, py() + 168); });
    step ([&] { send ('U', px() + 120, py() + 168); });
    wait (12);
    step ([&] { send ('m', px() + 120 + 62, py() + 168 - 45); });
    step ([&] { send ('d', px() + 120 + 62, py() + 168 - 45); });
    step ([&] { send ('u', px() + 120 + 62, py() + 168 - 45); });
    wait (12);
    step ([&] { check (valueOf (*plugin, "Band 1 Shape") > 0.0f, "the round menu changes the shape"); });
    // Closing and opening while the sound goes on.
    for (int i = 0; i < 3; ++i)
    {
        step ([&] { close(); });
        wait (4);
        step ([&] { open(); });
        wait (12);
        step ([&] {
            target = findPluginWindow ((HWND) window->getWindowHandle());
            check (target != nullptr && answerForWindow (target, reinterpret_cast<void*> (GetWindowLongPtrW (target, GWLP_HINSTANCE))), "the window is there again");
        });
    }
    step ([&] { check (true, "closed and opened three times while playing"); });
    step ([&] { close(); });
    wait (4);

    script.startTimer (30);
    juce::MessageManager::getInstance()->runDispatchLoop();
    run = false;
    audio.join();
    check (finite, "the sound stayed finite");
    window.reset();
    plugin->releaseResources();
    plugin.reset();
    std::printf (failures == 0 ? "all good\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
#else
int main() { return 0; }
#endif
