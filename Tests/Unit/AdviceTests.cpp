// The advice: what it hears in a recording, what it proposes, what it learns from finished tracks and from choices.

#include "DSP/Advice/Advisor.h"
#include "DSP/Advice/Duel.h"
#include "DSP/Advice/Signature.h"
#include "DSP/EqProcessor.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <random>
#include <thread>

using namespace zygote::eq::dsp;
using namespace zygote::eq::test;
using Catch::Approx;

namespace
{
constexpr double kRate = 48000.0;

Advice advise (const std::vector<float>& x, const EqParameters& now = {}, int threads = 3)
{
    Advisor::Request q;
    q.left = x.data();
    q.samples = (int) x.size();
    q.sampleRate = kRate;
    q.current = now;
    if (threads > 1)
        q.parallel = [threads] (int n, const std::function<void (int)>& job) {
            std::atomic<int> next { 0 };
            std::vector<std::thread> pool;
            for (int k = 0; k < threads; ++k)
                pool.emplace_back ([&] {
                    for (int i; (i = next++) < n;)
                        job (i);
                });
            for (auto& t : pool)
                t.join();
        };
    return Advisor::run (q);
}
const AdviceItem* find (const Advice& a, AdviceItem::Kind kind)
{
    for (const auto& i : a.items)
        if (i.kind == kind)
            return &i;
    return nullptr;
}
std::string describe (const Advice& a)
{
    std::string s = std::to_string (a.items.size()) + " items:";
    for (const auto& i : a.items)
        s += " [" + std::to_string ((int) i.kind) + " " + std::to_string ((int) i.band.frequency) + " Hz " + std::to_string (i.band.gainDb) + " dB range " + std::to_string (i.band.rangeDb) + "]";
    return s;
}
} // namespace

TEST_CASE ("Level map: a sine reads its level, mid and side are told apart, the map is the same at every rate", "[advice][levels]")
{
    for (const double fs : { 44100.0, 48000.0, 96000.0 })
    {
        LevelListener listener (fs);
        const int n = (int) (2.0 * fs);
        for (const double f : { 55.0, 220.0, 1000.0, 6000.0 })
        {
            const double hz = LevelMap::centreHz (LevelMap::bandOf (f));
            const auto l = sine (n, hz, fs, 0.1);
            auto r = l;
            for (auto& v : r)
                v = -v; // all of it in the side
            const auto same = listener.listen (l.data(), l.data(), n), opposite = listener.listen (l.data(), r.data(), n);
            const int b = LevelMap::bandOf (hz), t = same.frames / 2;
            INFO (hz << " Hz at " << fs);
            CHECK (same.midAt (t)[b] == Approx (-20.0).margin (hz < 100.0 ? 2.5 : 0.8)); // the lowest bands are narrower than the window can tell
            CHECK (same.sideAt (t)[b] < -110.0f);
            CHECK (opposite.sideAt (t)[b] == Approx (same.midAt (t)[b]).margin (0.01));
            CHECK (opposite.midAt (t)[b] < -110.0f);
        }
    }
}

TEST_CASE ("The ear's weights: what is masked does not count, what is heard does", "[advice][levels]")
{
    const int n = 96000;
    auto loud = sine (n, LevelMap::centreHz (34), kRate, 0.3);
    LevelListener listener (kRate);
    const auto alone = listener.listen (loud.data(), nullptr, n);
    const Audibility ear (alone);
    REQUIRE (ear.active().size() > 50);
    CHECK (ear.loudness (50, 34, alone.midAt (50)[34]) > 0.0);
    CHECK (ear.loudness (50, 37, -60.0) == 0.0); // a quiet tone just above a loud one
    CHECK (ear.loudness (50, 52, -30.0) > 0.0);  // two octaves away it is heard
    // Nothing changed: no distance. One dB everywhere: about sqrt (2) - 1. More change: more distance.
    const IdealMap same (alone);
    CHECK (audibleDistance (alone, same, ear) == 0.0);
    auto one = alone, five = alone;
    for (std::size_t i = 0; i < one.mid.size(); ++i)
    {
        one.mid[i] += 1.0f;
        five.mid[i] -= 5.0f;
    }
    CHECK (audibleDistance (one, same, ear) == Approx (0.45).margin (0.08));
    CHECK (audibleDistance (five, same, ear) > 3.0);
}

TEST_CASE ("The adviser needs five seconds, answers the same on one thread or several, and stops when told", "[advice][advisor]")
{
    const auto x = talking (10.0);
    const std::vector<float> few (x.begin(), x.begin() + 48000 * 4);
    CHECK_FALSE (advise (few).enough);
    const std::vector<float> silence (48000 * 10, 0.0f);
    CHECK_FALSE (advise (silence).enough);
    const auto a = advise (x, {}, 1), b = advise (x, {}, 4);
    REQUIRE (a.enough);
    INFO (describe (a) << " / " << describe (b));
    REQUIRE (a.items.size() == b.items.size());
    for (std::size_t i = 0; i < a.items.size(); ++i)
        CHECK (a.items[i].band == b.items[i].band);
    CHECK (a.items.size() <= 2); // a voice without faults
    std::atomic<bool> stop { true };
    Advisor::Request q;
    q.left = x.data();
    q.samples = (int) x.size();
    q.stop = &stop;
    CHECK (Advisor::run (q).items.empty());
}

TEST_CASE ("The adviser finds what does not belong to the recording: rumble and hum", "[advice][advisor]")
{
    auto x = talking (14.0, 3);
    std::mt19937 rng (5);
    std::normal_distribution<double> g;
    double y1 = 0.0, y2 = 0.0;
    auto rumbling = x;
    for (auto& v : rumbling)
    {
        y1 += 0.004 * (g (rng) - y1);
        y2 += 0.004 * (y1 - y2);
        v += (float) (0.6 * y2);
    }
    const auto a = advise (rumbling);
    INFO (describe (a));
    const auto* cut = find (a, AdviceItem::Kind::LowCut);
    REQUIRE (cut != nullptr);
    CHECK (cut->band.shape == BandShape::LowCut);
    CHECK (cut->band.frequency > 30.0);
    CHECK (cut->band.frequency < 110.0); // below the voice
    CHECK (find (advise (x), AdviceItem::Kind::LowCut) == nullptr);
    // The cut is there already: not proposed again.
    EqParameters now;
    now.bands[0] = cut->band;
    CHECK (find (advise (rumbling, now), AdviceItem::Kind::LowCut) == nullptr);

    auto humming = x;
    for (std::size_t i = 0; i < x.size(); ++i)
        humming[i] += (float) (0.0012 * std::sin (kTwoPi * 100.0 * (double) i / kRate) + 0.0010 * std::sin (kTwoPi * 7340.0 * (double) i / kRate));
    const auto h = advise (humming);
    INFO (describe (h));
    int tones = 0;
    for (const auto& i : h.items)
        if (i.kind == AdviceItem::Kind::Tone)
        {
            ++tones;
            CHECK (i.band.shape == BandShape::Notch);
            CHECK ((std::abs (i.band.frequency - 100.0) < 1.0 || std::abs (i.band.frequency - 7340.0) < 3.0));
        }
    CHECK (tones == 2);
}

TEST_CASE ("The adviser holds back what jumps out only when it does", "[advice][advisor]")
{
    // The same voice with S sounds 11 dB louder than an ordinary one: a band that moves, not a cut.
    const auto fine = talking (16.0, 7), hard = talking (16.0, 7, 0.7);
    const auto a = advise (hard);
    INFO (describe (a));
    const auto* s = find (a, AdviceItem::Kind::Surge);
    REQUIRE (s != nullptr);
    CHECK (s->band.frequency > 3000.0);
    CHECK (s->band.rangeDb < -2.0);
    CHECK (s->band.gainDb == 0.0);
    CHECK (s->share < 0.4);
    CHECK (s->solved > 0.25);
    CHECK (a.after < a.before);
    CHECK (find (advise (fine), AdviceItem::Kind::Surge) == nullptr);
    // Played with the advice, the recording is closer to the one with the softer S.
    EqParameters p;
    for (std::size_t i = 0; i < a.items.size(); ++i)
        p.bands[i] = a.items[i].band;
    auto l = hard, r = hard;
    EqProcessor eq;
    eq.setParameters (p);
    eq.prepare (kRate, 512, 2);
    for (int at = 0; at < (int) l.size(); at += 512)
        processStereo (eq, l, r, at, std::min (512, (int) l.size() - at));
    LevelListener listener (kRate);
    const int n = (int) fine.size();
    const auto want = listener.listen (fine.data(), nullptr, n);
    const Audibility ear (want);
    const IdealMap ideal (want);
    CHECK (audibleDistance (listener.listen (l.data(), nullptr, n), ideal, ear) < 0.85 * audibleDistance (listener.listen (hard.data(), nullptr, n), ideal, ear));
}

TEST_CASE ("The adviser holds a hard S back and leaves an ordinary one alone", "[advice][advisor]")
{
    // The same voice throughout; from the middle on its S sounds are 11 dB louder.
    auto x = talking (18.0, 7);
    const auto hard = talking (18.0, 7, 0.7);
    const auto half = (std::ptrdiff_t) (x.size() / 2);
    std::copy (hard.begin() + half, hard.end(), x.begin() + half);
    // Also through a curve that plays already: the threshold is a level before that curve.
    for (const double boost : { 0.0, 6.0 })
    {
        EqParameters p;
        if (boost != 0.0)
            p.bands[0] = band (BandShape::HighShelf, 2500.0, boost, 0.7071);
        const auto a = advise (x, p);
        INFO ("boost " << boost << ", " << describe (a));
        const auto* s = find (a, AdviceItem::Kind::Surge);
        REQUIRE (s != nullptr);
        auto l = x, r = x, l0 = x, r0 = x;
        for (const bool with : { false, true })
        {
            p.bands[1] = with ? s->band : BandSettings {};
            EqProcessor eq;
            eq.setParameters (p);
            eq.prepare (kRate, 512, 2);
            processAll (eq, with ? l : l0, with ? r : r0, 512);
        }
        const auto highs = [&] (const std::vector<float>& v, bool second) {
            LevelListener listener (kRate);
            const auto map = listener.listen (v.data() + (second ? half : 0), nullptr, (int) half, LevelMap::bandOf (4500.0));
            double sum = 0.0;
            for (const float d : map.mid)
                sum += dbToPower (d);
            return powerToDb (sum);
        };
        const double ordinary = highs (l, false) - highs (l0, false), loud = highs (l, true) - highs (l0, true);
        INFO ("ordinary S " << ordinary << " dB, hard S " << loud << " dB");
        CHECK (ordinary > (boost == 0.0 ? -0.5 : -1.5)); // 6 dB up, the ordinary ones are a little too much as well
        CHECK (loud < -3.0);
    }
}

TEST_CASE ("The phase question: gentle curves need no more than zero latency, steep ones say what they delay", "[advice][phase]")
{
    EqParameters p;
    p.bands[0] = band (BandShape::Bell, 300.0, -4.0, 1.0);
    p.bands[1] = band (BandShape::HighShelf, 8000.0, 3.0, 0.7071);
    p.bands[2] = band (BandShape::LowCut, 40.0, 0.0, 0.7071, 24);
    const auto gentle = advisePhase (p, kRate);
    CHECK_FALSE (gentle.heard);
    CHECK (std::abs (gentle.delayMs) < gentle.limitMs);
    EqParameters q;
    q.bands[0] = band (BandShape::Bell, 1000.0, 15.0, 25.0); // rings for longer than the ear forgives
    const auto steep = advisePhase (q, kRate);
    CHECK (steep.heard);
    CHECK (steep.hz == Approx (1000.0).epsilon (0.05));
    CHECK (std::abs (steep.delayMs) > steep.limitMs);
    CHECK_FALSE (advisePhase ({}, kRate).heard);
    // A notch delays only what it has almost removed; a steep cut in the middle of the sound holds back what is next to it.
    EqParameters notches;
    notches.bands[0] = band (BandShape::Notch, 3400.0, 0.0, 30.0);
    notches.bands[1] = band (BandShape::Notch, 50.0, 0.0, 30.0);
    const auto narrow = advisePhase (notches, kRate);
    INFO (narrow.hz << " Hz, " << narrow.delayMs << " ms of " << narrow.limitMs);
    CHECK_FALSE (narrow.heard);
    CHECK (std::abs (narrow.delayMs) < 0.5 * narrow.limitMs);
    EqParameters cut;
    cut.bands[0] = band (BandShape::LowCut, 300.0, 0.0, 0.7071, 96);
    const auto wall = advisePhase (cut, kRate);
    INFO (wall.hz << " Hz, " << wall.delayMs << " ms of " << wall.limitMs);
    CHECK (wall.heard);
    CHECK (wall.hz == Approx (300.0).epsilon (0.25));
}

TEST_CASE ("Signature: the correction goes where the tracks agree, not where they differ, and ignores the volume", "[advice][signature]")
{
    std::mt19937 rng (11);
    std::normal_distribution<double> g;
    Signature s;
    const auto common = [] (int b) { return -0.35 * b + 4.0 * std::exp (-0.5 * std::pow ((b - 38) / 5.0, 2.0)); }; // a lift around 1.7 kHz
    for (int t = 0; t < 8; ++t)
    {
        Signature::Track track;
        const double low = 7.0 * g (rng), whole = 0.8 * g (rng);
        for (int b = 0; b < Signature::B; ++b)
            track.level[(std::size_t) b] = common (b) + whole + (b < 10 ? low : 0.0) + 0.5 * g (rng); // the lowest octaves: every track as it likes
        s.tracks.push_back (track);
    }
    Signature::Levels x {};
    for (int b = 0; b < Signature::B; ++b)
        x[(std::size_t) b] = -30.0 - 0.35 * b - 5.0 * std::exp (-0.5 * std::pow ((b - 26) / 4.0, 2.0)) + (b < 10 ? 6.0 : 0.0); // no lift, a hole around 430 Hz
    const auto c = s.correction (x);
    auto quieter = x;
    for (auto& v : quieter)
        v -= 25.0;
    const auto d = s.correction (quieter);
    for (int b = 0; b < Signature::B; ++b)
        CHECK (d[(std::size_t) b] == Approx (c[(std::size_t) b]).margin (1.0e-6));

    INFO ("lift " << c[38] << ", hole " << c[26] << ", between " << c[32] << ", lows " << c[4]);
    CHECK (c[38] - c[50] > 1.8); // towards the lift they share
    CHECK (c[26] - c[17] > 2.0); // and out of the hole
    CHECK (std::abs (c[4] - c[17]) < 4.0); // the lows differ by 7 dB from track to track: 6 dB are not much

    // Half the amount: half the curve. The sound itself: nothing to do.
    const auto half = s.correction (x, 0.5);
    CHECK (half[38] == Approx (0.5 * c[38]).margin (1.0e-9));
    const auto none = s.correction (s.mean());
    for (int b = 0; b < Signature::B; ++b)
        CHECK (std::abs (none[(std::size_t) b]) < 0.05);
    // One track is enough to start, and it counts for less than eight.
    Signature first;
    first.tracks = { s.tracks[0] };
    CHECK (std::abs (first.correction (x)[38]) < std::abs (c[38]) + 1.0);
    CHECK (first.spread()[30] > 2.0);
    CHECK (Signature().correction (x) == Signature::Levels {});
}

TEST_CASE ("Signature: a sound without highs is not asked to have them", "[advice][signature]")
{
    Signature s;
    Signature::Track t;
    for (int b = 0; b < Signature::B; ++b)
        t.level[(std::size_t) b] = -0.3 * b;
    s.tracks = { t, t, t };
    auto x = t.level;
    for (int b = 48; b < Signature::B; ++b)
        x[(std::size_t) b] = -110.0;
    const auto c = s.correction (x);
    for (int b = 0; b < Signature::B; ++b)
        CHECK (std::abs (c[(std::size_t) b]) < 0.3);
}

TEST_CASE ("Average levels: pieces add up to the whole, silence does not count", "[advice][signature]")
{
    const auto x = talking (12.0, 9);
    AverageLevels whole (kRate), pieces (kRate);
    whole.add (x.data(), nullptr, (int) x.size());
    for (std::size_t at = 0; at < x.size(); at += 48000 * 4)
        pieces.add (x.data() + at, nullptr, 48000 * 4);
    const std::vector<float> silence (48000 * 3, 0.0f);
    pieces.add (silence.data(), nullptr, (int) silence.size());
    CHECK (pieces.seconds() == Approx (whole.seconds()).margin (1.0));
    for (int b = LevelMap::bandOf (100.0); b < LevelMap::bandOf (10000.0); ++b)
        CHECK (pieces.levels()[(std::size_t) b] == Approx (whole.levels()[(std::size_t) b]).margin (1.0));
}

TEST_CASE ("Duel: a dozen choices find a taste, honest indifference finds none", "[advice][duel]")
{
    std::array<double, LevelMap::kBands> music {};
    for (int b = 0; b < LevelMap::kBands; ++b)
        music[(std::size_t) b] = -0.3 * b;
    std::mt19937 rng (21);
    std::normal_distribution<double> g;
    double before = 0.0, after = 0.0, questions = 0.0;
    int better = 0;
    constexpr int kPeople = 300;
    for (int person = 0; person < kPeople; ++person)
    {
        Duel::Point like {};
        for (auto& v : like)
            v = 3.0 * g (rng);
        Duel duel ({}, music, rng());
        while (! duel.finished())
        {
            const auto& q = duel.question();
            // Somebody who wavers by 1.6 dB in every direction takes the closer one.
            double a = 0.0, b = 0.0;
            for (int i = 0; i < Duel::kDirections; ++i)
            {
                const auto k = (std::size_t) i;
                const double now = like[k] + 1.6 * g (rng);
                a += (q.a[k] - now) * (q.a[k] - now);
                b += (q.b[k] - now) * (q.b[k] - now);
            }
            duel.answer (a < b ? Duel::Answer::A : Duel::Answer::B);
            REQUIRE (duel.asked() <= Duel::kMostQuestions);
        }
        questions += duel.asked();
        double was = 0.0, is = 0.0;
        for (int i = 0; i < Duel::kDirections; ++i)
        {
            const auto k = (std::size_t) i;
            was += like[k] * like[k];
            is += (like[k] - duel.taste().t[k]) * (like[k] - duel.taste().t[k]);
            CHECK (duel.taste().p[k][k] > 0.0);
        }
        before += std::sqrt (was);
        after += std::sqrt (is);
        better += is < was ? 1 : 0;
    }
    INFO ("distance from the taste " << before / kPeople << " dB before, " << after / kPeople << " after " << questions / kPeople << " questions, better for " << better << " of " << kPeople);
    CHECK (after < 0.70 * before); // a third closer
    CHECK (better > kPeople * 85 / 100);

    Duel same ({}, music, 5);
    while (! same.finished())
        same.answer (Duel::Answer::Same);
    for (const double t : same.taste().t)
        CHECK (std::abs (t) < 0.6);
    CHECK (Duel::bands (same.taste().t, 0.7).empty());
}

TEST_CASE ("Duel: it does not ask about what the sound does not have; the bands are ordinary ones; equal loudness holds", "[advice][duel]")
{
    std::array<double, LevelMap::kBands> dull {};
    for (int b = 0; b < LevelMap::kBands; ++b)
        dull[(std::size_t) b] = b < 40 ? -0.3 * b : -100.0; // nothing above 2 kHz
    Duel duel ({}, dull, 3);
    while (! duel.finished())
    {
        const auto& q = duel.question();
        CHECK (std::abs (q.a[4] - q.b[4]) < 1.0); // no air to judge
        duel.answer (Duel::Answer::A);
    }
    const Duel::Point p { 2.0, 3.0, -4.0, 0.2, 5.0 };
    const auto bands = Duel::bands (p, 0.5);
    REQUIRE (bands.size() == 4);
    for (const auto& b : bands)
    {
        CHECK (b.used);
        CHECK (b.rangeDb == 0.0);
    }
    // The predicted change of loudness is the real one.
    auto x = noise (96000 * 2, 31, 0.2f);
    AverageLevels levels (kRate);
    levels.add (x.data(), nullptr, (int) x.size());
    EqParameters q;
    for (std::size_t i = 0; i < bands.size(); ++i)
        q.bands[i] = bands[i];
    LoudnessMeter before, after;
    before.prepare (kRate, 1);
    after.prepare (kRate, 1);
    auto y = x;
    EqProcessor eq;
    eq.setParameters (q);
    eq.prepare (kRate, 512, 1);
    for (int s = 0; s < (int) x.size(); s += 512)
    {
        const int n = std::min (512, (int) x.size() - s);
        const float* in[1] { x.data() + s };
        before.process (in, 1, n);
        float* io[1] { y.data() + s };
        eq.process (io, 1, n);
        const float* out[1] { y.data() + s };
        after.process (out, 1, n);
    }
    auto rounded = p;
    rounded[3] = 0.0; // left out of the bands
    CHECK (Duel::loudnessChange (rounded, levels.levels()) == Approx (after.integratedLufs() - before.integratedLufs()).margin (0.4));
}

TEST_CASE ("A change that is proposed arrives as it is meant, whatever the strength of the curve and the way bands add up", "[advice][advisor][detail]")
{
    auto bell = band (BandShape::Bell, 1000.0, -4.0, 1.2), shelf = band (BandShape::HighShelf, 6000.0, 3.0, 0.7071), dynamic = band (BandShape::Bell, 7000.0, 0.0, 2.0);
    dynamic.rangeDb = -5.0;
    const auto cut = band (BandShape::LowCut, 60.0, 0.0, 0.7071, 24);
    for (const auto model : { GainModel::Sum, GainModel::Proportional, GainModel::Exact })
        for (const double scale : { 0.5, 1.0, 2.0 })
        {
            // (In the Exact model the points that are there already stay on the curve: these are not in the way.)
            auto now = setting ({ band (BandShape::Bell, 250.0, 5.0, 1.2), band (BandShape::LowShelf, 90.0, -2.0, 0.7071) });
            now.model = model;
            now.scale = scale;
            const std::vector<BandSettings> change { bell, shelf, dynamic, cut };
            const auto bands = bandsFor (now, change);
            REQUIRE (bands.size() == change.size());
            auto after = now;
            for (std::size_t i = 0; i < bands.size(); ++i)
                after.bands[i + 2] = bands[i];
            const auto was = makeDesign (now, kRate), is = makeDesign (after, kRate), meant = makeDesign (setting ({ bell, shelf, dynamic, cut }), kRate);
            for (const double f : { 45.0, 250.0, 700.0, 1000.0, 1400.0, 3000.0, 6000.0, 12000.0 })
            {
                const double difference = is.magnitudeDb (f) - was.magnitudeDb (f), wanted = meant.magnitudeDb (f);
                INFO ("model " << (int) model << ", scale " << scale << ", " << f << " Hz: " << difference << " dB, meant " << wanted);
                CHECK (difference == Approx (wanted).margin (model == GainModel::Exact ? 0.6 : 0.35));
            }
            CHECK (bands[2].rangeDb * scale == Approx (-5.0).margin (0.01));
            CHECK (bands[3].frequency == cut.frequency);
        }
}

TEST_CASE ("The adviser: a rumble louder than the voice, a voice on one channel, no place left", "[advice][advisor][detail]")
{
    const auto x = talking (14.0, 3);
    std::mt19937 rng (5);
    std::normal_distribution<double> g;
    double y1 = 0.0, y2 = 0.0;
    auto rumbling = x;
    for (auto& v : rumbling)
    {
        y1 += 0.004 * (g (rng) - y1);
        y2 += 0.004 * (y1 - y2);
        v += (float) (10.0 * y2);
    }
    const double voice = rmsDb (x, 0, (int) x.size()), all = rmsDb (rumbling, 0, (int) x.size());
    const auto a = advise (rumbling);
    INFO ("voice " << voice << " dB, with the rumble " << all << " dB; " << describe (a));
    REQUIRE (all > voice + 6.0);
    const auto* cut = find (a, AdviceItem::Kind::LowCut);
    REQUIRE (cut != nullptr);
    CHECK (cut->band.frequency > 50.0);
    CHECK (cut->band.frequency < 130.0);
    CHECK (cut->band.slope >= 24);

    // On one channel only it is the same voice.
    Advisor::Request q;
    const std::vector<float> nothing (rumbling.size(), 0.0f);
    q.sampleRate = kRate;
    q.samples = (int) rumbling.size();
    q.left = nothing.data();
    q.right = rumbling.data();
    const auto one = Advisor::run (q);
    INFO (describe (one));
    const auto* same = find (one, AdviceItem::Kind::LowCut);
    REQUIRE (same != nullptr);
    CHECK (same->band.frequency == Approx (cut->band.frequency));

    EqParameters full;
    for (auto& b : full.bands)
        b = band (BandShape::Bell, 1000.0, 0.1, 1.0);
    const auto none = advise (rumbling, full);
    CHECK (none.enough);
    CHECK (none.full);
    CHECK (none.items.empty());
}

TEST_CASE ("The adviser leaves held notes of a song alone, and finds the mains in it", "[advice][advisor][detail]")
{
    // Something like a mix: noise with a beat, different on the two sides, a bass, a pad that changes its chord every two seconds
    // and two notes that never stop, one of them where only the bass is.
    constexpr double kChords[4][2] { { 440.0, 659.26 }, { 392.0, 587.33 }, { 349.23, 523.25 }, { 392.0, 493.88 } };
    const int n = 48000 * 14;
    std::vector<float> l ((std::size_t) n), r ((std::size_t) n);
    const auto a = noise (n, 3, 1.0f), b = noise (n, 4, 1.0f), c = noise (n, 5, 1.0f);
    double pa = 0.0, pb = 0.0, pc = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const double t = (double) i / kRate, beat = 0.35 + 0.65 * std::exp (-6.0 * std::fmod (t, 0.5));
        pa = 0.97 * pa + 0.03 * a[i];
        pb = 0.97 * pb + 0.03 * b[i];
        pc = 0.97 * pc + 0.03 * c[i];
        const auto& chord = kChords[(int) (0.5 * t) % 4];
        const double bass = 0.10 * beat * std::sin (kTwoPi * 65.4 * t), pad = 0.03 * std::sin (kTwoPi * chord[0] * t) + 0.02 * std::sin (kTwoPi * chord[1] * t) + 0.04 * std::sin (kTwoPi * 220.0 * t)
                                                                                         + 0.03 * std::sin (kTwoPi * 51.0 * t);
        l[i] = (float) (beat * (0.6 * pc + 0.5 * pa + 0.02 * a[i]) + bass + pad);
        r[i] = (float) (beat * (0.6 * pc + 0.5 * pb + 0.02 * b[i]) + bass + pad);
    }
    const auto run = [&] {
        Advisor::Request q;
        q.sampleRate = kRate;
        q.samples = n;
        q.left = l.data();
        q.right = r.data();
        return Advisor::run (q);
    };
    const auto song = run();
    INFO (describe (song));
    CHECK (find (song, AdviceItem::Kind::Tone) == nullptr);
    for (std::size_t i = 0; i < l.size(); ++i)
    {
        const auto hum = (float) (0.02 * std::sin (kTwoPi * 150.0 * (double) i / kRate));
        l[i] += hum;
        r[i] += hum;
    }
    const auto humming = run();
    INFO (describe (humming));
    const auto* tone = find (humming, AdviceItem::Kind::Tone);
    REQUIRE (tone != nullptr);
    CHECK (tone->band.frequency == Approx (150.0).margin (0.5));
}

TEST_CASE ("The adviser stops within a moment when told in the middle", "[advice][advisor][detail]")
{
    const auto x = talking (18.0, 7, 0.7);
    std::atomic<bool> stop { false };
    std::atomic<float> progress { 0.0f };
    Advisor::Request q;
    q.left = x.data();
    q.samples = (int) x.size();
    q.sampleRate = kRate;
    q.stop = &stop;
    q.progress = &progress;
    Advice a;
    std::thread work ([&] { a = Advisor::run (q); });
    while (progress.load() < 0.35f)
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    const auto from = std::chrono::steady_clock::now();
    stop.store (true);
    work.join();
    const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count();
    INFO (seconds << " s");
    CHECK (seconds < 0.5);
    CHECK (a.items.empty());
}

TEST_CASE ("Duel: the curve found meets the untouched sound twice, and has to win both times", "[advice][duel][detail]")
{
    std::array<double, LevelMap::kBands> music {};
    for (int b = 0; b < LevelMap::kBands; ++b)
        music[(std::size_t) b] = -0.3 * b;
    std::mt19937 rng (8);
    constexpr int kPeople = 1000;
    int offered = 0, unchanged = 0;
    for (int person = 0; person < kPeople; ++person)
    {
        // Answers thrown with a coin lead to a proposal for one in four.
        Duel duel ({}, music, rng());
        while (! duel.finished())
            duel.answer ((rng() & 1u) != 0 ? Duel::Answer::A : Duel::Answer::B);
        CHECK (duel.asked() <= Duel::kMostQuestions);
        offered += Duel::bands (duel.result()).empty() ? 0 : 1;
        // Somebody who likes the sound as it is keeps it.
        Duel other ({}, music, rng());
        std::normal_distribution<double> g;
        while (! other.finished())
        {
            const auto& q = other.question();
            double lead = 0.0, size = 0.0;
            for (std::size_t i = 0; i < q.a.size(); ++i)
            {
                lead += 0.5 * (q.b[i] * q.b[i] - q.a[i] * q.a[i]);
                size += (q.a[i] - q.b[i]) * (q.a[i] - q.b[i]);
            }
            other.answer (lead / std::sqrt (size) + 1.6 * g (rng) > 0.0 ? Duel::Answer::A : Duel::Answer::B);
        }
        unchanged += Duel::bands (other.result()).empty() ? 1 : 0;
    }
    INFO (offered << " of " << kPeople << " coins, " << unchanged << " of " << kPeople << " content people keep their sound");
    CHECK (offered < kPeople * 30 / 100);
    CHECK (unchanged > kPeople * 85 / 100);
    // Stopped before the end, it says what it knows so far.
    Duel early ({}, music, 9);
    for (int k = 0; k < 5; ++k)
        early.answer (early.question().a[0] > early.question().b[0] ? Duel::Answer::A : Duel::Answer::B);
    REQUIRE_FALSE (early.finished());
    CHECK_FALSE (Duel::bands (early.result()).empty());
}

TEST_CASE ("The adviser takes no bass that is played for a rumble, and finds the rumble under a melody", "[advice][advisor][detail]")
{
    // Mono: a melody that changes its note every 0.45 s; under it a held note, plucked notes, or a rumble.
    const int n = 48000 * 14;
    std::vector<float> melody ((std::size_t) n);
    constexpr double kMelody[] { 329.63, 392.0, 440.0, 493.88, 392.0, 587.33, 523.25, 440.0 }, kBass[] { 55.0, 73.42, 82.41, 65.41 };
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / kRate, in = std::fmod (t, 0.45), envelope = std::min (in / 0.01, 1.0) * std::exp (-1.5 * in);
        phase += kTwoPi * kMelody[(int) (t / 0.45) % 8] / kRate;
        for (int h = 1; h <= 8; ++h)
            melody[(std::size_t) i] += (float) (0.12 * envelope / h * std::sin (h * phase));
    }
    const auto harmonics = [] (double x) { return std::sin (x) + 0.5 * std::sin (2.0 * x) + 0.25 * std::sin (3.0 * x); };
    for (const double hz : { 41.2, 55.0, 73.42, 82.41 })
    {
        auto x = melody;
        for (int i = 0; i < n; ++i)
            x[(std::size_t) i] += (float) (0.15 * harmonics (kTwoPi * hz * i / kRate));
        const auto a = advise (x);
        INFO ("a note held at " << hz << " Hz: " << describe (a));
        CHECK (find (a, AdviceItem::Kind::Tone) == nullptr);
        const auto* cut = find (a, AdviceItem::Kind::LowCut);
        CHECK ((cut == nullptr || cut->band.frequency < 0.75 * hz));
    }
    {
        auto x = melody;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / kRate, in = std::fmod (t, 0.45);
            x[(std::size_t) i] += (float) (0.25 * std::min (in / 0.008, 1.0) * std::exp (-3.0 * in) * harmonics (kTwoPi * kBass[(int) (t / 0.9) % 4] * in));
        }
        const auto a = advise (x);
        INFO ("plucked notes: " << describe (a));
        CHECK (find (a, AdviceItem::Kind::Tone) == nullptr);
        const auto* cut = find (a, AdviceItem::Kind::LowCut);
        CHECK ((cut == nullptr || cut->band.frequency < 45.0));
    }
    {
        auto x = melody;
        std::mt19937 rng (5);
        std::normal_distribution<double> g;
        double y1 = 0.0, y2 = 0.0;
        for (auto& v : x)
        {
            y1 += 0.004 * (g (rng) - y1);
            y2 += 0.004 * (y1 - y2);
            v += (float) (2.0 * y2);
        }
        const auto a = advise (x);
        INFO ("a rumble: " << describe (a));
        const auto* cut = find (a, AdviceItem::Kind::LowCut);
        REQUIRE (cut != nullptr);
        CHECK (cut->band.frequency > 70.0);
    }
}

TEST_CASE ("The adviser keeps the remedy of a hard S beside that of a hum, wherever the hum falls between its bands", "[advice][advisor][detail]")
{
    const auto hard = talking (16.0, 7, 0.7);
    for (const double hz : { 199.2, 202.1, 999.0, 1002.0 })
    {
        auto x = hard;
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += (float) (0.02 * std::sin (kTwoPi * hz * (double) i / kRate));
        const auto a = advise (x);
        INFO (hz << " Hz: " << describe (a) << ", from " << a.before << " to " << a.after);
        CHECK (find (a, AdviceItem::Kind::Tone) != nullptr);
        const auto* s = find (a, AdviceItem::Kind::Surge);
        REQUIRE (s != nullptr);
        CHECK (s->solved > 0.4);
        CHECK (a.after < a.before);
    }
}
