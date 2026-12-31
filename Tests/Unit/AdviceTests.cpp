// The advice: what it hears in a recording, what it proposes, what it learns from finished tracks and from choices.

#include "DSP/Advice/Advisor.h"
#include "DSP/Advice/Duel.h"
#include "DSP/Advice/Signature.h"
#include "DSP/EqProcessor.h"
#include "DSP/Metering/LoudnessMeter.h"
#include "Support/EqTestTools.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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
