#include "PluginProcessor/AdviceService.h"

#include "PluginProcessor/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <latch>

namespace zygote::eq
{
namespace
{
    constexpr double kRemembered = dsp::Advisor::kLongestSeconds;
    constexpr int kRing = 1 << 17;              // samples on their way from the audio thread
    constexpr int kPiece = 512;                 // samples judged at once: sound or pause
    constexpr float kSilence = 1.0e-4f;         // -80 dBFS
    constexpr double kLongestPause = 0.5;       // seconds of a pause that are kept
    constexpr double kForgetAfter = 60.0;       // seconds with the editor closed: what was heard before is another matter
    constexpr const char* kExtension = ".json";

    juce::String fileNameFor (const juce::String& name) { return juce::File::createLegalFileName (name.trim()).trimCharactersAtStart (". ").substring (0, 60).trim(); }
    double seconds() { return 1.0e-3 * juce::Time::getMillisecondCounterHiRes(); }

    /** All of it or nothing: a disk that is full, or a file somebody holds, leaves the old one as it was. */
    bool write (const juce::File& file, const juce::var& content)
    {
        if (! file.getParentDirectory().createDirectory().wasOk())
            return false;
        juce::TemporaryFile fresh (file, juce::TemporaryFile::useHiddenFile);
        {
            juce::FileOutputStream out (fresh.getFile());
            if (! out.openedOk() || ! out.writeText (juce::JSON::toString (content), false, false, nullptr))
                return false;
            out.flush();
            if (out.getStatus().failed())
                return false;
        }
        return fresh.overwriteTargetFileWithTemporary();
    }
} // namespace

class AdviceService::Worker final : public juce::Thread
{
public:
    explicit Worker (std::function<void()> w) : juce::Thread ("ZYGOTE EQ advice"), work (std::move (w)) {}
    void run() override { work(); }

private:
    std::function<void()> work;
};

AdviceService::AdviceService (ZygoteEqProcessor& p) : owner (p) {}

AdviceService::~AdviceService()
{
    cancel();
}

// ---- the last seconds ---------------------------------------------------------------------------

void AdviceService::setOpen (bool isOpen)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (isOpen && ! ready.load())
        allocate(); // the first time: before that nothing is remembered and nothing costs memory
    else if (isOpen && ! open.load() && seconds() - closedAt > kForgetAfter)
        forgetHeard();
    if (! isOpen)
        closedAt = seconds();
    open.store (isOpen);
}

void AdviceService::prepare (double sampleRate)
{
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    {
        const std::lock_guard<std::mutex> guard (heardLock);
        if (rate == fs)
            return; // hosts prepare on every start of the transport: what was heard stays
        fs = rate;
        writeAt = stored = 0;
    }
    if (ready.load())
        allocate();
}

void AdviceService::allocate()
{
    // The audio thread leaves the rings alone while `ready` is false; it is true again only when they are whole.
    ready.store (false);
    {
        const std::lock_guard<std::mutex> guard (heardLock);
        ringLeft.prepare (kRing);
        ringRight.prepare (kRing);
        const auto size = (std::size_t) (kRemembered * fs);
        left.assign (size, 0.0f);
        right.assign (size, 0.0f);
        scratchLeft.assign (kPiece, 0.0f);
        scratchRight.assign (kPiece, 0.0f);
        writeAt = stored = 0;
        quiet = 0;
    }
    ready.store (true, std::memory_order_release);
}

void AdviceService::push (const float* l, const float* r, int samples) noexcept
{
    if (! open.load (std::memory_order_relaxed) || ! ready.load (std::memory_order_acquire))
        return;
    // Both sides or none: a full ring drops the same samples of both.
    const int room = kRing - std::max (ringLeft.available(), ringRight.available());
    const int n = std::min (samples, room);
    ringLeft.push (l, n);
    ringRight.push (r != nullptr ? r : l, n);
}

void AdviceService::drain()
{
    if (! ready.load())
        return;
    const std::lock_guard<std::mutex> guard (heardLock);
    if (left.empty())
        return;
    while (std::min (ringLeft.available(), ringRight.available()) >= kPiece)
    {
        ringLeft.pop (scratchLeft.data(), kPiece);
        ringRight.pop (scratchRight.data(), kPiece);
        float peak = 0.0f;
        for (int i = 0; i < kPiece; ++i)
            peak = std::max ({ peak, std::abs (scratchLeft[(std::size_t) i]), std::abs (scratchRight[(std::size_t) i]) });
        const int longest = (int) (kLongestPause * fs);
        quiet = peak < kSilence ? std::min (quiet, longest) + kPiece : 0;
        if (quiet > longest)
            continue; // the transport stopped, or a long pause: it would push the music out
        for (int i = 0; i < kPiece; ++i)
        {
            left[writeAt] = scratchLeft[(std::size_t) i];
            right[writeAt] = scratchRight[(std::size_t) i];
            writeAt = writeAt + 1 == left.size() ? 0 : writeAt + 1;
        }
        stored = std::min (stored + (std::size_t) kPiece, left.size());
        ++pieces;
    }
}

double AdviceService::secondsHeard() const
{
    const std::lock_guard<std::mutex> guard (heardLock);
    return (double) stored / fs;
}

void AdviceService::forgetHeard()
{
    const std::lock_guard<std::mutex> guard (heardLock);
    writeAt = stored = 0;
}

// ---- jobs ---------------------------------------------------------------------------------------

bool AdviceService::start (Job job, std::function<Result()> work)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (running() == Job::Look && job != Job::Look)
        cancel();
    if (running() != Job::None)
        return false;
    if (worker != nullptr)
        worker->stopThread (-1);
    if (pool == nullptr)
        pool = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions()
                                                       .withThreadName ("ZYGOTE EQ advice")
                                                       .withNumberOfThreads (juce::jlimit (1, 3, juce::SystemStats::getNumPhysicalCpus() - 2))
                                                       .withDesiredThreadPriority (juce::Thread::Priority::normal));
    {
        const std::lock_guard<std::mutex> guard (resultLock);
        result.reset();
    }
    stop.store (false);
    done.store (0.0f);
    current.store (static_cast<int> (job));
    worker = std::make_unique<Worker> ([this, w = std::move (work)] {
        auto r = w();
        if (! stop.load())
        {
            const std::lock_guard<std::mutex> guard (resultLock);
            result = std::move (r);
        }
        current.store (0);
    });
    // Somebody waits for the answer, for a second or two: at a low priority it would starve on a busy computer. The audio
    // threads of the host stand far above.
    worker->startThread (juce::Thread::Priority::normal);
    return true;
}

void AdviceService::cancel()
{
    stop.store (true);
    if (worker != nullptr)
        worker->stopThread (-1); // ends within one trial, about a quarter of a second
    current.store (0);
    const std::lock_guard<std::mutex> guard (resultLock);
    result.reset();
}

void AdviceService::wait()
{
    if (worker != nullptr)
        worker->waitForThreadToExit (-1);
}

std::optional<AdviceService::Result> AdviceService::take()
{
    if (running() != Job::None)
        return {};
    const std::lock_guard<std::mutex> guard (resultLock);
    return std::exchange (result, std::nullopt);
}

void AdviceService::each (int count, const std::function<void (int)>& job)
{
    const int helpers = std::min (count, pool->getNumThreads());
    std::atomic<int> next { 0 };
    std::latch finished (helpers);
    for (int k = 0; k < helpers; ++k)
        pool->addJob ([&] {
            const juce::ScopedNoDenormals noDenormals;
            for (int i; (i = next.fetch_add (1)) < count;)
                job (i);
            finished.count_down();
        });
    finished.wait();
}

AdviceService::Result AdviceService::ask (Job job, const dsp::Signature* signature)
{
    Result r;
    r.job = job;
    std::vector<float> l, rr;
    double rate = 48000.0;
    {
        const std::lock_guard<std::mutex> guard (heardLock);
        rate = fs;
        l.reserve (stored);
        rr.reserve (stored);
        for (std::size_t i = 0; i < stored; ++i)
        {
            const auto k = (writeAt + left.size() - stored + i) % left.size();
            l.push_back (left[k]);
            rr.push_back (right[k]);
        }
    }
    dsp::Advisor::Request q;
    q.left = l.data();
    q.right = rr.data();
    q.samples = (int) l.size();
    q.sampleRate = rate;
    q.current = owner.getBandModel().read();
    q.signature = signature;
    q.colourOnly = job == Job::Match || job == Job::Listen;
    q.lookOnly = job == Job::Look;
    q.parallel = [this] (int n, const std::function<void (int)>& work) { each (n, work); };
    q.progress = &done;
    q.stop = &stop;
    r.advice = dsp::Advisor::run (q);
    return r;
}

bool AdviceService::advise()
{
    drain();
    return secondsHeard() >= dsp::Advisor::kShortestSeconds && start (Job::Advise, [this] { return ask (Job::Advise, nullptr); });
}

bool AdviceService::match (const juce::String& name)
{
    drain();
    auto signature = load (name);
    if (signature.empty() || secondsHeard() < dsp::Advisor::kShortestSeconds)
        return false;
    return start (Job::Match, [this, name, s = std::move (signature)] {
        auto r = ask (Job::Match, &s);
        r.name = name;
        return r;
    });
}

bool AdviceService::listen()
{
    drain();
    static const dsp::Signature none;
    return secondsHeard() >= dsp::Advisor::kShortestSeconds && start (Job::Listen, [this] { return ask (Job::Listen, &none); });
}

bool AdviceService::look()
{
    return secondsHeard() >= dsp::Advisor::kShortestSeconds && start (Job::Look, [this] { return ask (Job::Look, nullptr); });
}

bool AdviceService::readTrack (const juce::File& file, dsp::Signature::Track& track)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> audio (formats.createReaderFor (file));
    if (audio == nullptr || audio->lengthInSamples <= 0 || audio->sampleRate < 8000.0)
        return false;
    constexpr int kPieces = 9;
    constexpr double kPieceSeconds = 10.0;
    const auto length = audio->lengthInSamples;
    const int piece = (int) std::min<juce::int64> (length, (juce::int64) (kPieceSeconds * audio->sampleRate));
    const int parts = (int) juce::jlimit<juce::int64> (1, kPieces, length / std::max (1, piece));
    const bool stereo = audio->numChannels > 1;
    juce::AudioBuffer<float> buffer (stereo ? 2 : 1, piece);
    dsp::AverageLevels levels (audio->sampleRate);
    for (int i = 0; i < parts && ! stop.load(); ++i)
    {
        // Spread over the whole track: verses, choruses, whatever there is.
        const auto at = parts > 1 ? (length - piece) * i / (parts - 1) : 0;
        if (! audio->read (&buffer, 0, piece, at, true, stereo))
            break;
        levels.add (buffer.getReadPointer (0), stereo ? buffer.getReadPointer (1) : nullptr, piece);
    }
    if (levels.seconds() < 3.0)
        return false;
    track.name = file.getFileNameWithoutExtension().toStdString();
    track.seconds = (double) length / audio->sampleRate;
    track.level = levels.levels();
    return true;
}

bool AdviceService::learn (const juce::String& name, const juce::StringArray& files)
{
    if (fileNameFor (name).isEmpty() || files.isEmpty())
        return false;
    return start (Job::Learn, [this, name = fileNameFor (name), files] {
        Result r;
        r.job = Job::Learn;
        r.name = name;
        std::vector<dsp::Signature::Track> tracks ((std::size_t) files.size());
        std::vector<char> read ((std::size_t) files.size(), 0);
        std::atomic<int> finished { 0 };
        each (files.size(), [&] (int i) {
            if (! stop.load())
                read[(std::size_t) i] = readTrack (juce::File (files[i]), tracks[(std::size_t) i]) ? 1 : 0;
            done.store ((float) ++finished / (float) files.size());
        });
        if (stop.load())
            return r;
        auto signature = load (name); // now, not before the files were read: another instance may have learnt meanwhile
        if (signature.empty() && exists (name))
        {
            r.unreadable = true; // there is something, and it must not be written over
            return r;
        }
        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            if (read[i] == 0)
            {
                ++r.failed;
                continue;
            }
            // The same track again takes its own place; another one with the same name (every "Master.wav") does not.
            std::erase_if (signature.tracks, [&] (const auto& t) { return t.name == tracks[i].name && std::abs (t.seconds - tracks[i].seconds) < 0.2; });
            signature.tracks.push_back (tracks[i]);
            ++r.tracks;
        }
        if (r.tracks > 0 && ! save (name, signature))
        {
            r.failed += r.tracks;
            r.tracks = 0;
        }
        return r;
    });
}

// ---- the user's folder --------------------------------------------------------------------------

juce::File AdviceService::folder()
{
    return presets::PresetManager::getRootDirectory().getChildFile ("Signatures");
}

juce::StringArray AdviceService::signatures()
{
    juce::StringArray names;
    for (const auto& f : folder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension))
        if (! f.getFileName().startsWithChar ('.')) // half written, by somebody who was interrupted
            names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool AdviceService::exists (const juce::String& name)
{
    return folder().getChildFile (fileNameFor (name) + kExtension).exists();
}

dsp::Signature AdviceService::load (const juce::String& name)
{
    dsp::Signature s;
    const auto v = juce::JSON::parse (folder().getChildFile (fileNameFor (name) + kExtension).loadFileAsString());
    if (v.getProperty ("schema", {}).toString() != "zygote-eq-signature")
        return s;
    if (const auto* tracks = v.getProperty ("tracks", {}).getArray())
        for (const auto& t : *tracks)
        {
            const auto* level = t.getProperty ("level", {}).getArray();
            if (level == nullptr || level->size() != dsp::Signature::B)
                continue;
            dsp::Signature::Track track;
            track.name = t.getProperty ("name", {}).toString().toStdString();
            track.seconds = t.getProperty ("seconds", 0.0);
            for (int b = 0; b < dsp::Signature::B; ++b)
            {
                const double x = (*level)[b];
                track.level[(std::size_t) b] = std::isfinite (x) ? juce::jlimit (-120.0, 120.0, x) : -120.0;
            }
            s.tracks.push_back (track);
        }
    return s;
}

bool AdviceService::save (const juce::String& name, const dsp::Signature& s)
{
    const auto file = fileNameFor (name);
    if (file.isEmpty())
        return false;
    juce::Array<juce::var> tracks;
    for (const auto& t : s.tracks)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", juce::String (t.name));
        o->setProperty ("seconds", std::round (10.0 * t.seconds) / 10.0);
        juce::Array<juce::var> level;
        for (const double l : t.level)
            level.add (std::round (100.0 * l) / 100.0);
        o->setProperty ("level", level);
        tracks.add (juce::var (o));
    }
    auto* o = new juce::DynamicObject();
    o->setProperty ("schema", "zygote-eq-signature");
    o->setProperty ("version", 1);
    o->setProperty ("bands", "sixth octaves from 20 Hz, dB, 0: average from 250 Hz to 4 kHz");
    o->setProperty ("tracks", tracks);
    return write (folder().getChildFile (file + kExtension), juce::var (o));
}

bool AdviceService::remove (const juce::String& name, bool forGood)
{
    const auto file = folder().getChildFile (fileNameFor (name) + kExtension);
    return (! forGood && file.moveToTrash()) || file.deleteFile();
}

std::optional<dsp::Duel::Taste> AdviceService::loadTaste()
{
    const auto v = juce::JSON::parse (presets::PresetManager::getRootDirectory().getChildFile ("taste.json").loadFileAsString());
    const auto* t = v.getProperty ("taste", {}).getArray();
    const auto* p = v.getProperty ("uncertainty", {}).getArray();
    constexpr int n = dsp::Duel::kDirections;
    if (t == nullptr || p == nullptr || t->size() != n || p->size() != n * n)
        return {};
    dsp::Duel::Taste taste;
    taste.answers = juce::jlimit (1, 1000000, (int) v.getProperty ("answers", 1));
    for (int i = 0; i < n; ++i)
    {
        const double x = (*t)[i];
        if (! std::isfinite (x))
            return {};
        taste.t[(std::size_t) i] = juce::jlimit (-8.0, 8.0, x);
        for (int j = 0; j < n; ++j)
        {
            const double a = (*p)[i * n + j], b = (*p)[j * n + i];
            if (! std::isfinite (a) || ! std::isfinite (b))
                return {};
            taste.p[(std::size_t) i][(std::size_t) j] = i == j ? juce::jlimit (0.05, 20.0, a) : juce::jlimit (-10.0, 10.0, 0.5 * (a + b));
        }
    }
    // Numbers that are fine one by one and impossible together (no covariance has a negative direction) would break the next duel.
    auto c = taste.p;
    for (std::size_t j = 0; j < (std::size_t) n; ++j)
    {
        for (std::size_t k = 0; k < j; ++k)
            c[j][j] -= c[j][k] * c[j][k];
        if (! (c[j][j] > 1.0e-4))
            return {};
        c[j][j] = std::sqrt (c[j][j]);
        for (std::size_t i = j + 1; i < (std::size_t) n; ++i)
        {
            for (std::size_t k = 0; k < j; ++k)
                c[i][j] -= c[i][k] * c[j][k];
            c[i][j] /= c[j][j];
        }
    }
    return taste;
}

void AdviceService::saveTaste (const dsp::Duel::Taste& taste)
{
    juce::Array<juce::var> t, p;
    for (int i = 0; i < dsp::Duel::kDirections; ++i)
    {
        t.add (taste.t[(std::size_t) i]);
        for (int j = 0; j < dsp::Duel::kDirections; ++j)
            p.add (taste.p[(std::size_t) i][(std::size_t) j]);
    }
    auto* o = new juce::DynamicObject();
    o->setProperty ("schema", "zygote-eq-taste");
    o->setProperty ("version", 1);
    o->setProperty ("directions", "tilt, bass, body, presence, air (dB)");
    o->setProperty ("answers", taste.answers);
    o->setProperty ("taste", t);
    o->setProperty ("uncertainty", p);
    write (presets::PresetManager::getRootDirectory().getChildFile ("taste.json"), juce::var (o));
}

void AdviceService::forgetTaste()
{
    presets::PresetManager::getRootDirectory().getChildFile ("taste.json").deleteFile();
}

} // namespace zygote::eq
