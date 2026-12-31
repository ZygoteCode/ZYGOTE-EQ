#include "DSP/Advice/Advisor.h"

#include "DSP/Bands/CurveFitter.h"
#include "DSP/Bands/EqDesign.h"
#include "DSP/EqProcessor.h"
#include "DSP/Metering/LoudnessMeter.h"

#include <algorithm>
#include <memory>
#include <numeric>

namespace zygote::eq::dsp
{
namespace
{
    constexpr int B = LevelMap::kBands;
    constexpr double kWarmUpSeconds = 2.0;

    using StopFlag = const std::atomic<bool>*;
    bool isSet (StopFlag stop) noexcept { return stop != nullptr && stop->load (std::memory_order_relaxed); }

    double edgeRatioOf (double q) noexcept
    {
        const double h = 0.5 / q;
        return std::sqrt (1.0 + h * h) + h;
    }
    double qForWidth (double octaves) noexcept { return 0.5 / std::sinh (0.5 * std::numbers::ln2 * std::max (octaves, 0.05)); }

    struct Recording
    {
        std::vector<float> left, right; // right empty: mono
        double fs = 48000.0;
        StopFlag stop = nullptr; // when it is set, everything below returns within some milliseconds, with half a result
        [[nodiscard]] int samples() const noexcept { return (int) left.size(); }
    };
    struct Rendering
    {
        LevelMap map;
        double peakDb = -120.0;
        std::vector<float> mono;
    };

    struct Excerpt
    {
        int from = 0, to = 0; // frames of the level map
    };

    /** The recording, or an excerpt of it, through the equalizer; only some bands are measured. */
    Rendering play (const Recording& r, const EqParameters& p, Excerpt part = {}, int firstBand = 0, int lastBand = B, bool keepAudio = false)
    {
        constexpr int block = 512;
        const bool stereo = ! r.right.empty();
        const double hop = LevelMap::kHopSeconds * r.fs;
        const int from = part.to > 0 ? (int) std::lround (part.from * hop) : 0, to = part.to > 0 ? std::min (r.samples(), (int) std::lround (part.to * hop)) : r.samples();
        const auto eq = std::make_unique<EqProcessor>();
        eq->setParameters (p);
        eq->prepare (r.fs, block, stereo ? 2 : 1);
        auto run = [&] (std::vector<float>& l, std::vector<float>& rr) {
            for (int s = 0; s < (int) l.size(); s += block)
            {
                if (s % (16 * block) == 0 && isSet (r.stop))
                    return;
                float* io[2] { l.data() + s, stereo ? rr.data() + s : nullptr };
                eq->process (io, stereo ? 2 : 1, std::min (block, (int) l.size() - s));
            }
        };
        // The detectors know the material before it starts: the seconds before the excerpt (or its first ones), unheard.
        const int warm = std::min (to - from, (int) (kWarmUpSeconds * r.fs)), start = from >= warm ? from - warm : from;
        std::vector<float> l (r.left.begin() + start, r.left.begin() + start + warm), rr;
        if (stereo)
            rr.assign (r.right.begin() + start, r.right.begin() + start + warm);
        run (l, rr);
        l.assign (r.left.begin() + from, r.left.begin() + to);
        if (stereo)
            rr.assign (r.right.begin() + from, r.right.begin() + to);
        run (l, rr);
        Rendering out;
        float peak = 0.0f;
        for (const auto* v : { &l, &rr })
            for (const float x : *v)
                peak = std::max (peak, std::abs (x));
        out.peakDb = amplitudeToDb (peak);
        LevelListener listener (r.fs);
        out.map = listener.listen (l.data(), stereo ? rr.data() : nullptr, (int) l.size(), firstBand, lastBand, r.stop);
        if (keepAudio)
        {
            out.mono = l;
            if (stereo)
                for (std::size_t i = 0; i < l.size(); ++i)
                    out.mono[i] = 0.5f * (l[i] + rr[i]);
        }
        return out;
    }

    /** What a setting changed: a map minus the untouched one (dB), over some bands of some frames. */
    struct Change
    {
        int firstBand = 0, lastBand = 0;
        std::vector<float> mid, side;
    };
    Change changeOf (const LevelMap& map, const LevelMap& was, int firstFrame, int firstBand, int lastBand)
    {
        Change c { firstBand, lastBand, std::vector<float> (map.mid.size(), 0.0f), std::vector<float> (map.side.size(), 0.0f) };
        for (int t = 0; t < map.frames; ++t)
            for (int b = firstBand; b < lastBand; ++b)
            {
                const auto i = (std::size_t) (t * B + b), k = (std::size_t) ((t + firstFrame) * B + b);
                c.mid[i] = map.mid[i] - was.mid[k];
                c.side[i] = map.side[i] - was.side[k];
            }
        return c;
    }

    EqParameters with (EqParameters p, const std::vector<BandSettings>& change)
    {
        const auto more = bandsFor (p, change);
        std::size_t at = 0;
        for (auto& b : p.bands)
            if (! b.used && at < more.size())
                b = more[at++];
        return p;
    }

    /** What bands that stay still do to the level of every band (dB), played on top of a setting. */
    std::array<double, B> effectOf (const EqParameters& now, const std::vector<BandSettings>& change, double fs)
    {
        const auto before = makeDesign (now, fs), after = makeDesign (with (now, change), fs);
        std::array<double, B> r {};
        for (int c = 0; c < B; ++c)
        {
            double p = 0.0;
            for (const double x : { 0.17, 0.5, 0.83 })
            {
                const double hz = std::min (20.0 * std::exp2 ((c + x) / LevelMap::kPerOctave), 0.49 * fs);
                p += dbToPower (after.magnitudeDb (hz) - before.magnitudeDb (hz)) / 3.0;
            }
            r[(std::size_t) c] = fastPowerDb (std::max (p, 1.0e-12));
        }
        return r;
    }

    /** What the levels of a recording do, band by band. */
    struct Study
    {
        std::vector<float> level;    // frames * B: mid and side together, dB
        std::vector<float> surprise; // how far each one is above what the rest of the sound makes likely
        std::array<double, B> slope {}, spread {}, average {}, heard {}; // regression; mean power (dB); share of moments it is audible

        Study (const LevelMap& map, const Audibility& ear, StopFlag stop)
        {
            const double floor = ear.loudDb() - 75.0; // what is softer than this is silence
            const auto size = (std::size_t) (map.frames * B);
            level.resize (size);
            surprise.assign (size, 0.0f);
            for (std::size_t i = 0; i < size; ++i)
                level[i] = (float) fastPowerDb (dbToPower (map.mid[i]) + dbToPower (map.side[i]));
            const auto& active = ear.active();
            const double n = std::max<double> (1.0, (double) active.size());
            for (int b = 0; b < B && ! isSet (stop); ++b)
            {
                const auto rest = [&] (int t) {
                    double sum = 0.0;
                    int count = 0;
                    for (int c = 0; c < B; ++c)
                        if (std::abs (c - b) > LevelMap::kPerOctave)
                        {
                            sum += std::max ((double) level[(std::size_t) (t * B + c)], floor);
                            ++count;
                        }
                    return sum / count;
                };
                std::vector<double> y, z;
                double power = 0.0, audible = 0.0;
                for (const int t : active)
                {
                    const double v = level[(std::size_t) (t * B + b)];
                    y.push_back (std::max (v, floor - 10.0));
                    z.push_back (rest (t));
                    power += dbToPower (v);
                    audible += ear.loudness (t, b, v) > 0.0 ? 1.0 : 0.0;
                }
                average[(std::size_t) b] = fastPowerDb (std::max (power / n, 1.0e-12));
                heard[(std::size_t) b] = audible / n;
                const double my = std::accumulate (y.begin(), y.end(), 0.0) / n, mz = std::accumulate (z.begin(), z.end(), 0.0) / n;
                double cyz = 0.0, czz = 0.0;
                for (std::size_t i = 0; i < y.size(); ++i)
                {
                    cyz += (y[i] - my) * (z[i] - mz);
                    czz += (z[i] - mz) * (z[i] - mz);
                }
                const double beta = std::clamp ((cyz + 25.0 * 0.5 * 9.0) / (czz + 25.0 * 9.0), 0.0, 1.5);
                double left = 0.0;
                for (std::size_t i = 0; i < y.size(); ++i)
                {
                    const double e = y[i] - my - beta * (z[i] - mz);
                    left += e * e;
                    surprise[(std::size_t) (active[i] * B + b)] = (float) e;
                }
                slope[(std::size_t) b] = beta;
                spread[(std::size_t) b] = std::sqrt (left / n);
            }
        }
    };

    struct Defect
    {
        AdviceItem item;
        IdealMap ideal;
        int lo = 0, hi = B;               // bands it touches
        std::vector<BandSettings> remedies;
        double untouched = 0.0;           // its audible distance while nothing is done
        explicit Defect (const LevelMap& map) : ideal (map) {}
    };

    // ---- what is usual --------------------------------------------------------------------------
    /** How good recordings of one kind are balanced: the average level of every third of an octave (dB, 1 kHz: 0), how much one
        recording differs from it (standard deviation, a slight tilt taken out), and how loud the octave around a frequency
        gets in its loudest hundredth of time against the usual loudness of the whole (weighted, reached by one recording in
        four). Measured for this purpose on 187 excerpts of 20 s: 68 readings of LibriVox, 54 of singers alone (VocalSet,
        vocadito), 65 finished songs of the Free Music Archive (docs/ADVICE.md section 4). */
    struct Usual
    {
        std::array<double, 24> level, spread, loud;
    };
    constexpr std::array<double, 24> kThirds { 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500 };
    constexpr Usual kSpeech { { -23.2, -17.9, -15.3, -8.5, 1.0, 2.9, 5.0, 5.7, 5.7, 5.5, 4.2, 2.1, 0.0, -1.7, -3.1, -4.3, -5.4, -6.0, -6.2, -6.9, -7.8, -9.3, -11.0, -13.0 },
                              { 11.0, 11.0, 11.7, 11.5, 7.3, 5.9, 3.9, 3.1, 2.7, 2.5, 2.5, 2.5, 2.5, 2.5, 2.5, 2.5, 2.5, 2.6, 3.2, 4.1, 5.2, 7.2, 7.5, 7.5 },
                              { -14.4, -2.1, -0.4, 2.1, 6.4, 8.0, 8.5, 9.8, 11.3, 11.6, 11.5, 10.3, 9.4, 7.5, 6.5, 5.0, 3.4, 2.8, 2.6, 3.0, 2.5, 0.9, -1.1, -6.5 } };
    constexpr Usual kSinging { { -32.4, -28.7, -27.0, -20.3, -8.8, -5.2, -0.1, 1.8, 3.4, 4.3, 4.2, 2.8, 0.0, -2.0, -4.2, -6.2, -7.8, -10.8, -13.1, -15.7, -18.3, -21.8, -26.3, -32.8 },
                               { 11.0, 11.0, 11.4, 12.0, 12.0, 11.0, 8.1, 5.4, 3.2, 2.5, 2.5, 2.5, 2.5, 2.5, 2.9, 3.1, 4.0, 3.3, 3.1, 3.8, 4.8, 5.6, 7.0, 8.0 },
                               { -14.4, -2.1, -0.4, 2.1, 6.4, 8.0, 8.5, 9.8, 11.3, 11.6, 11.5, 10.6, 9.4, 7.5, 6.8, 5.0, 3.4, 2.8, 2.6, 3.0, 2.5, 0.9, -1.1, -6.5 } };
    constexpr Usual kMix { { -0.9, 2.0, 2.0, 2.6, 2.7, 2.6, 2.4, 2.4, 2.5, 2.4, 2.0, 1.1, 0.0, -1.1, -2.3, -3.1, -4.1, -5.1, -6.2, -7.5, -8.8, -10.3, -12.5, -15.7 },
                           { 7.0, 7.0, 7.5, 7.3, 5.5, 5.1, 4.3, 4.2, 4.0, 3.6, 3.3, 3.2, 3.2, 3.0, 2.8, 2.8, 3.1, 3.7, 4.4, 5.5, 6.8, 8.0, 8.0, 8.0 },
                           { -2.9, -0.7, -0.3, 1.8, 2.1, 2.5, 3.4, 3.2, 4.0, 3.7, 4.7, 4.7, 4.8, 1.8, 1.4, 0.4, -1.0, -2.2, -3.2, -3.8, -4.8, -7.2, -9.7, -13.0 } };
    double thirdAt (const std::array<double, 24>& v, double hz) noexcept
    {
        if (hz <= kThirds.front())
            return v.front();
        for (std::size_t i = 0; i + 1 < kThirds.size(); ++i)
            if (hz <= kThirds[i + 1])
                return v[i] + (v[i + 1] - v[i]) * std::log (hz / kThirds[i]) / std::log (kThirds[i + 1] / kThirds[i]);
        return v.back();
    }

    // Level and tilt are fitted to about forty bands that are far from independent: the tilt is held close to the usual one
    // (0.3 dB per octave), or a dull recording would pass for a tilted one.
    constexpr double kTiltPrior = 150.0;
    constexpr double kHeldNotes = 0.22; // heldNotes() of speech is below it, of singing and playing above (seven of eight excerpts)

    /** How a recording is balanced: its distance from the usual shape of its kind, level and a gentle tilt left free. */
    struct Balance
    {
        enum class Kind
        {
            Unknown,
            Speech,
            Singing,
            Mix
        };
        Kind kind = Kind::Unknown;
        bool alone = false; // a single voice or instrument
        int from = 0, to = 0;
        std::array<double, B> away {}; // dB above the shape, smoothed over an octave
        [[nodiscard]] const Usual& usual() const noexcept { return kind == Kind::Speech ? kSpeech : (kind == Kind::Singing ? kSinging : kMix); }
    };

    Balance balanceOf (const Study& s, const LevelMap& map, const Audibility& ear, int lowest, double held)
    {
        Balance r;
        // A voice alone has nothing below 75 Hz to speak of and little in the side signal.
        double deep = 0.0, middle = 0.0, side = 0.0, both = 0.0;
        for (int b = 0; b < B; ++b)
        {
            const double f = LevelMap::centreHz (b), p = dbToPower (s.average[(std::size_t) b]);
            deep += b >= lowest && f < 75.0 ? p : 0.0;
            middle += f > 150.0 && f < 1500.0 ? p : 0.0;
        }
        for (const int t : ear.active())
            for (int b = LevelMap::bandOf (300.0); b < LevelMap::bandOf (6000.0); ++b)
            {
                side += dbToPower (map.sideAt (t)[b]);
                both += dbToPower (map.sideAt (t)[b]) + dbToPower (map.midAt (t)[b]);
            }
        r.alone = deep < 0.03 * middle && side < 0.03 * both;
        r.from = std::max (lowest, LevelMap::bandOf (70.0));
        double top = -200.0;
        for (int b = r.from; b < B; ++b)
            top = std::max (top, s.average[(std::size_t) b]);
        r.to = r.from;
        while (r.to < LevelMap::bandOf (13000.0) && s.average[(std::size_t) r.to] > top - 70.0 && (r.to < 8 || s.average[(std::size_t) r.to] > s.average[(std::size_t) r.to - 4] - 22.0))
            ++r.to;
        if (r.to - r.from < 24)
            return r;
        double least = 12.0; // further than this from all of them: no opinion
        std::array<double, B> away {};
        for (const auto kind : { Balance::Kind::Speech, Balance::Kind::Singing, Balance::Kind::Mix })
        {
            // Between speech and singing the closer shape decides, where the notes do not.
            if (r.alone ? kind == Balance::Kind::Mix || (kind == Balance::Kind::Speech && held > 1.4 * kHeldNotes) || (kind == Balance::Kind::Singing && held < kHeldNotes) : kind != Balance::Kind::Mix)
                continue;
            // Robust least squares; a band counts less where good recordings differ more.
            Balance trial;
            trial.kind = kind;
            const auto& usual = trial.usual();
            double level = 0.0, tilt = 0.0;
            for (int round = 0; round < 12; ++round)
            {
                double a00 = 1.0e-6, a01 = 0.0, a11 = kTiltPrior, b0 = 0.0, b1 = 0.0;
                for (int b = r.from; b < r.to; ++b)
                {
                    const double hz = LevelMap::centreHz (b), x = std::log2 (hz / 900.0), y = s.average[(std::size_t) b] - thirdAt (usual.level, hz);
                    const double e = y - level - tilt * x, sigma = thirdAt (usual.spread, hz), w = 9.0 / (sigma * sigma) * (round == 0 ? 1.0 : 1.0 / std::max (1.0, std::abs (e) / sigma));
                    a00 += w;
                    a01 += w * x;
                    a11 += w * x * x;
                    b0 += w * y;
                    b1 += w * x * y;
                }
                const double det = a00 * a11 - a01 * a01;
                level = (b0 * a11 - b1 * a01) / det;
                tilt = (b1 * a00 - b0 * a01) / det;
            }
            std::array<double, B> d {};
            std::vector<double> sizes;
            for (int b = r.from; b < r.to; ++b)
            {
                const double hz = LevelMap::centreHz (b);
                d[(std::size_t) b] = s.average[(std::size_t) b] - thirdAt (usual.level, hz) - level - tilt * std::log2 (hz / 900.0);
                if (hz > 200.0)
                    sizes.push_back (std::abs (d[(std::size_t) b]));
            }
            std::nth_element (sizes.begin(), sizes.begin() + (std::ptrdiff_t) (sizes.size() / 2), sizes.end());
            if (const double spread = 1.48 * sizes[sizes.size() / 2]; spread < least)
            {
                least = spread;
                away = d;
                r.kind = kind;
            }
        }
        for (int b = r.from; b < r.to; ++b)
        {
            double sum = 0.0;
            int n = 0;
            for (int c = std::max (r.from, b - 3); c <= std::min (r.to - 1, b + 3); ++c, ++n)
                sum += away[(std::size_t) c];
            r.away[(std::size_t) b] = sum / n;
        }
        return r;
    }

    // ---- the low end --------------------------------------------------------------------------
    /** A low cut on everything, or on the middle, where the lows are. */
    bool cutsLows (const BandSettings& b) noexcept
    {
        return b.active() && b.shape == BandShape::LowCut && (b.placement == StereoMode::Stereo || b.placement == StereoMode::Mid);
    }

    bool findLowEnd (const Study& s, const LevelMap& map, const EqParameters& current, bool alone, Defect& d)
    {
        // Steady: averaged over a second, a noise hardly moves, while a voice comes and goes. In narrow low bands a shorter
        // average would jump by itself.
        auto steady = [&] (int b) {
            constexpr int second = 50;
            std::vector<double> levels;
            for (int t = 0; t + second <= map.frames; t += second / 2)
            {
                double p = 0.0;
                for (int i = 0; i < second; ++i)
                    p += dbToPower (s.level[(std::size_t) ((t + i) * B + b)]);
                if (p > 1.0e-10)
                    levels.push_back (fastPowerDb (p / second));
            }
            if (levels.size() < 6)
                return false;
            std::sort (levels.begin(), levels.end());
            return levels[levels.size() * 9 / 10] - levels[levels.size() / 10] < 7.0;
        };
        // Up from the bottom, as long as a band does not follow the programme (a steady noise) or is never heard.
        int first = 0;
        bool audible = false;
        // In a mix the lowest notes belong to the music, however steady they are.
        while (first < LevelMap::bandOf (alone ? 150.0 : 38.0))
        {
            const auto b = (std::size_t) first;
            const bool noise = s.slope[b] < 0.35 && steady (first), unheard = s.heard[b] < 0.03;
            if (! noise && ! unheard)
                break;
            audible = audible || (noise && s.heard[b] > 0.2);
            ++first;
        }
        if (first < 2)
            return false;
        double low = 0.0, all = 0.0;
        for (int b = 0; b < B; ++b)
        {
            const double p = dbToPower (s.average[(std::size_t) b]);
            all += p;
            low += b < first ? p : 0.0;
        }
        const double share = 10.0 * std::log10 (std::max (low / std::max (all, 1.0e-12), 1.0e-12));
        if (share < (audible ? -30.0 : -20.0))
            return false;
        for (const auto& b : current.bands)
            if (cutsLows (b) && b.frequency > 0.6 * LevelMap::edgeHz (first))
                return false;
        // The steepest and highest cut that costs the first band above it less than half a dB.
        double best = 1.0e9;
        for (const int slope : { 12, 18, 24, 36 })
            for (double f = LevelMap::edgeHz (first); f > 0.4 * LevelMap::edgeHz (first) && f > 10.0; f *= 0.94)
            {
                BandSettings cut;
                cut.used = true;
                cut.shape = BandShape::LowCut;
                cut.frequency = f;
                cut.q = std::sqrt (0.5);
                cut.slope = slope;
                BandDesign design;
                designBand (cut, 0.0, cut.q, 48000.0, design);
                if (10.0 * std::log10 (design.analogPower (LevelMap::centreHz (first))) < -0.6)
                    continue;
                double left = 0.0;
                for (int b = 0; b < first; ++b)
                    left += dbToPower (s.average[(std::size_t) b]) * design.analogPower (LevelMap::centreHz (b));
                const double cost = 10.0 * std::log10 (std::max (left / all, 1.0e-12)) + 0.10 * slope; // no steeper than it helps: a steep one holds the lows back
                if (cost < best)
                {
                    best = cost;
                    d.item.band = cut;
                }
                break; // lower ones of this slope only leave more
            }
        d.item.kind = AdviceItem::Kind::LowCut;
        d.item.lowHz = 20.0;
        d.item.highHz = LevelMap::edgeHz (first);
        d.item.sizeDb = share;
        d.lo = 0;
        d.hi = first;
        return best < 1.0e8;
    }

    // ---- surges -------------------------------------------------------------------------------
    void findSurges (const Study& s, const Audibility& ear, const LevelMap& map, const Balance& balance, const EqDesign& current, std::vector<Defect>& out, int most)
    {
        // How loud the octave around each band is at each moment (weighted), against how loud it gets in good recordings.
        // In a mix the drums, the cymbals and the bass jump out by trade: there a surge has to be plainer, and it is held back less.
        const bool voice = balance.alone;
        const double plain = voice ? 0.0 : 3.0, deepest = voice ? 12.0 : 6.0;
        const int frames = map.frames;
        std::vector<float> octave ((std::size_t) (frames * B), -200.0f), excess ((std::size_t) (frames * B), 0.0f);
        std::array<double, B> weight {}, allowed {};
        for (int b = 0; b < B; ++b)
        {
            weight[(std::size_t) b] = earWeightDb (LevelMap::centreHz (b));
            allowed[(std::size_t) b] = ear.usualDb() + plain + thirdAt (balance.kind == Balance::Kind::Unknown && voice ? kSpeech.loud : balance.usual().loud, LevelMap::centreHz (b));
        }
        for (int t = 0; t < frames; ++t)
        {
            std::array<double, B + 1> sum {};
            for (int b = 0; b < B; ++b)
                sum[(std::size_t) b + 1] = sum[(std::size_t) b] + dbToPower (s.level[(std::size_t) (t * B + b)] + weight[(std::size_t) b]);
            for (int b = 0; b < B; ++b)
                octave[(std::size_t) (t * B + b)] = (float) fastPowerDb (sum[(std::size_t) std::min (B, b + 4)] - sum[(std::size_t) std::max (0, b - 3)]);
        }
        for (const int t : ear.active())
            for (int b = LevelMap::bandOf (45.0); b < LevelMap::bandOf (15000.0); ++b)
            {
                const auto i = (std::size_t) (t * B + b);
                const double jump = s.surprise[i] - 6.0 - 0.5 * plain, loud = octave[i] - allowed[(std::size_t) b];
                excess[i] = (float) std::clamp (std::min (jump, loud), 0.0, 15.0);
            }

        for (int found = 0, round = 0; found < most && round < 12; ++round)
        {
            std::array<double, B> weightOf {};
            for (const int t : ear.active())
                for (int b = 0; b < B; ++b)
                    if (const double e = excess[(std::size_t) (t * B + b)]; e > 0.0)
                        weightOf[(std::size_t) b] += ear.loudness (t, b, s.level[(std::size_t) (t * B + b)]) * (std::sqrt (e * e + 1.0) - 1.0);
            const int peak = (int) (std::max_element (weightOf.begin(), weightOf.end()) - weightOf.begin());
            const double top = weightOf[(std::size_t) peak];
            if (top <= 0.0)
                return;
            int lo = peak, hi = peak + 1;
            while (lo > 0 && weightOf[(std::size_t) lo - 1] > 0.3 * top)
                --lo;
            while (hi < B && weightOf[(std::size_t) hi] > 0.3 * top)
                ++hi;
            Defect d (map);
            d.lo = lo;
            d.hi = hi;
            struct Moment
            {
                int frame;
                double size, begins; // how much is too much; how far above its expected level that begins
            };
            std::vector<Moment> moments;
            double side = 0.0, both = 0.0;
            for (const int t : ear.active())
            {
                double most1 = 0.0;
                int at = lo;
                for (int b = lo; b < hi; ++b)
                    if (const double e = excess[(std::size_t) (t * B + b)]; e > most1)
                    {
                        most1 = e;
                        at = b;
                    }
                if (most1 > 1.0)
                {
                    moments.push_back ({ t, most1, s.surprise[(std::size_t) (t * B + at)] - most1 });
                    for (int b = lo; b < hi; ++b)
                    {
                        side += dbToPower (map.sideAt (t)[b]);
                        both += dbToPower (map.sideAt (t)[b]) + dbToPower (map.midAt (t)[b]);
                    }
                }
            }
            const double inSide = both > 0.0 ? side / both : 0.0;
            for (const int t : ear.active())
                for (int b = lo; b < hi; ++b)
                {
                    auto& e = excess[(std::size_t) (t * B + b)];
                    // What belongs to the middle is taken from the middle: the side stays as it is, and the other way round.
                    if (inSide < 0.85)
                        d.ideal.midLess[(std::size_t) (t * B + b)] = e;
                    if (inSide > 0.15)
                        d.ideal.sideLess[(std::size_t) (t * B + b)] = e;
                    e = 0.0f;
                }
            const double share = (double) moments.size() / std::max<double> (1.0, (double) ear.active().size());
            d.untouched = audibleDistance (map, d.ideal, ear);
            // Two octaves that rise together are the sound itself, the middle register is where vowels and melodies live, and one
            // narrow line above it is a note.
            const double wide = (double) (hi - lo) / LevelMap::kPerOctave, middle = LevelMap::edgeHz ((lo + hi) / 2);
            if (moments.size() < 6 || share > 0.4 || d.untouched < 0.012 || wide > 1.8 || (wide < 0.6 && middle > 220.0) || (middle > 260.0 && middle < 1800.0))
                continue;
            const auto rank = [&moments] (double part, const std::function<double (const Moment&)>& of) {
                std::vector<double> v;
                for (const auto& m : moments)
                    v.push_back (of (m));
                const auto at = v.begin() + (std::ptrdiff_t) (part * (double) v.size());
                std::nth_element (v.begin(), at, v.end());
                return *at;
            };
            const double size = rank (0.8, [] (const Moment& m) { return m.size; });
            if (size < 2.0)
                continue;
            d.item.kind = AdviceItem::Kind::Surge;
            d.item.lowHz = LevelMap::edgeHz (lo);
            d.item.highHz = LevelMap::edgeHz (hi);
            d.item.share = share;
            d.item.sizeDb = size;

            // Remedies: for the whole band while there is too much of it, for what stands out in it, and, to compare, for all the
            // time. The threshold goes where the excess begins, or a little lower, because the knee needs room: a hard S is held
            // back and an ordinary one is not. Once as a level, once above what the rest of the sound makes likely.
            BandSettings b;
            b.used = true;
            b.frequency = std::sqrt (d.item.lowHz * d.item.highHz);
            const double width = std::log2 (d.item.highHz / d.item.lowHz), q = std::clamp (qForWidth (width * 1.15), 0.5, 4.0);
            b.q = q;
            b.placement = both > 0.0 && side > 1.0e-6 * both ? (inSide <= 0.15 ? StereoMode::Mid : (inSide >= 0.85 ? StereoMode::Side : StereoMode::Stereo)) : StereoMode::Stereo;
            const double margin = std::max (2.0, 0.6 * std::clamp (s.spread[(std::size_t) peak], 1.0, 10.0)); // of ExpectedLevel
            const double above = rank (0.5, [] (const Moment& m) { return m.begins; }) - margin;
            const double level = rank (0.5, [&] (const Moment& m) {
                // What the detector of this band reads: two band-passes in a row (DynamicBands).
                double p = 0.0;
                for (int k = 0; k < B; ++k)
                {
                    const double x = LevelMap::centreHz (k) / b.frequency, r = 0.6436 * b.q * (x - 1.0 / x), h = 1.0 / (1.0 + r * r);
                    const float l = b.placement == StereoMode::Mid ? map.midAt (m.frame)[k] : (b.placement == StereoMode::Side ? map.sideAt (m.frame)[k] : s.level[(std::size_t) (m.frame * B + k)]);
                    p += h * h * dbToPower (l);
                }
                return fastPowerDb (std::max (p, 1.0e-12)) - m.size;
            }) - current.magnitudeDb (b.frequency, b.placement); // it listens before the curve that plays now
            const auto half = [] (double v) { return std::round (2.0 * v) / 2.0; };
            auto remedy = [&] (double depth, double offset, double wider, BandDetection detection) -> BandSettings& {
                auto r = b;
                r.rangeDb = -std::clamp (depth * size, 2.0, deepest);
                r.detection = detection;
                if (detection == BandDetection::Fixed)
                    r.thresholdDb = std::clamp (half (level + offset), -80.0, 0.0);
                else
                    r.offsetDb = std::clamp (half (above + offset), -6.0, 24.0);
                r.q = std::clamp (q * wider, 0.4, 5.0);
                d.remedies.push_back (r);
                return d.remedies.back();
            };
            for (const double depth : { 0.7, 1.1 })
                for (const double offset : { -3.0, 0.0, -6.0 })
                    for (const auto detection : { BandDetection::Fixed, BandDetection::Auto })
                        remedy (depth, offset, 1.0, detection);
            for (const double wider : { 0.7, 1.4 })
                remedy (0.9, -3.0, wider, BandDetection::Auto);
            auto& narrow = remedy (0.9, 0.0, 1.0, BandDetection::Auto);
            narrow.offsetDb = 0.0;
            narrow.spectral = BandSpectral::Wide;
            auto fixed = b;
            double mean = 0.0;
            for (const auto& m : moments)
                mean += m.size / (double) moments.size();
            fixed.gainDb = -std::clamp (0.7 * mean, 1.0, 6.0);
            d.remedies.push_back (fixed);
            out.push_back (std::move (d));
            ++found;
        }
    }

    // ---- resonances ---------------------------------------------------------------------------
    /** Power of every bin of the middle signal, a frame every 40 ms. */
    struct FineSpectrum
    {
        int bins = 0, frames = 0;
        double binHz = 1.0, sineDb = 0.0; // a sine of amplitude A has a peak of power P: 20 log10 A = 10 log10 P + sineDb
        std::vector<float> power;
        FineSpectrum (const std::vector<float>& mono, double fs, StopFlag stop)
        {
            int order = 13;
            for (double r = fs; r > 50000.0 && order < 17; r *= 0.5)
                ++order;
            const int n = 1 << order, hop = (int) std::lround (2.0 * LevelMap::kHopSeconds * fs);
            RealFft fft (order);
            bins = n / 2 + 1;
            binHz = fs / n;
            sineDb = 10.0 * std::log10 (16.0 / ((double) n * n));
            frames = std::max (0, ((int) mono.size() - n) / hop + 1);
            power.resize ((std::size_t) (frames * bins));
            std::vector<double> x ((std::size_t) n);
            std::vector<std::complex<double>> y ((std::size_t) bins);
            for (int t = 0; t < frames && ! isSet (stop); ++t)
            {
                for (int i = 0; i < n; ++i)
                    x[(std::size_t) i] = mono[(std::size_t) (t * hop + i)] * (0.5 - 0.5 * std::cos (kTwoPi * i / n));
                fft.forward (x.data(), y.data());
                for (int k = 0; k < bins; ++k)
                    power[(std::size_t) (t * bins + k)] = (float) std::norm (y[(std::size_t) k]);
            }
        }
        [[nodiscard]] double density (int frame, double lowHz, double highHz) const noexcept
        {
            const int a = std::clamp ((int) std::lround (lowHz / binHz), 1, bins - 1), b = std::clamp ((int) std::lround (highHz / binHz), a, bins - 1);
            double sum = 0.0;
            for (int k = a; k <= b; ++k)
                sum += power[(std::size_t) (frame * bins + k)];
            return sum / (b - a + 1);
        }
    };

    /** A line that never changes (tonesOf). */
    struct Tone
    {
        double hz = 0.0, heightDb = 0.0; // over the noise around it
        double levelDb = -200.0;         // 0: a full-scale sine
        double audible = 0.0;            // mean loudness over time (Audibility)
    };

    /** How much notes are held: the likeness (correlation) of the fine spectrum, 150 Hz to 2.5 kHz, to itself 0.2 s later, in
        the most tonal quarter of the time. Speech glides, notes stay. The lines that never stop are left out: a whistle behind a
        voice makes no singer of it. */
    double heldNotes (const FineSpectrum& s, const std::vector<Tone>& tones)
    {
        const int lo = (int) (150.0 / s.binHz), hi = std::min (s.bins, (int) (2500.0 / s.binHz)), n = hi - lo;
        if (s.frames < 30 || n < 50)
            return 0.0;
        std::vector<std::vector<float>> shape ((std::size_t) s.frames, std::vector<float> ((std::size_t) n));
        std::vector<double> level ((std::size_t) s.frames);
        double loudest = -300.0;
        std::vector<double> sum ((std::size_t) n + 1), db ((std::size_t) n);
        for (int t = 0; t < s.frames; ++t)
        {
            for (int k = 0; k < n; ++k)
                db[(std::size_t) k] = fastPowerDb (s.power[(std::size_t) (t * s.bins + lo + k)] + 1.0e-14);
            for (const auto& tone : tones)
                if (const int at = (int) std::lround (tone.hz / s.binHz) - lo; at >= 4 && at + 4 < n)
                    for (int k = at - 3; k <= at + 3; ++k)
                        db[(std::size_t) k] = db[(std::size_t) (at - 4)] + (db[(std::size_t) (at + 4)] - db[(std::size_t) (at - 4)]) * (k - at + 4) / 8.0;
            // Every bin against the average of the 21 around it, unit energy.
            for (int k = 0; k < n; ++k)
                sum[(std::size_t) k + 1] = sum[(std::size_t) k] + db[(std::size_t) k];
            auto& row = shape[(std::size_t) t];
            double energy = 0.0, mean = 0.0;
            for (int k = 0; k < n; ++k)
            {
                const int a = std::max (0, k - 10), b = std::min (n, k + 11);
                row[(std::size_t) k] = (float) (sum[(std::size_t) k + 1] - sum[(std::size_t) k] - (sum[(std::size_t) b] - sum[(std::size_t) a]) / (b - a));
                mean += row[(std::size_t) k] / n;
            }
            for (auto& v : row)
            {
                v -= (float) mean;
                energy += (double) v * v;
            }
            const auto scale = (float) (1.0 / std::sqrt (energy + 1.0e-9));
            for (auto& v : row)
                v *= scale;
            level[(std::size_t) t] = fastPowerDb (s.density (t, 150.0, 2500.0) + 1.0e-20);
            loudest = std::max (loudest, level[(std::size_t) t]);
        }
        std::vector<double> likeness;
        constexpr int lag = 5;
        for (int t = 0; t + lag < s.frames; ++t)
            if (level[(std::size_t) t] > loudest - 30.0 && level[(std::size_t) (t + lag)] > loudest - 30.0)
                likeness.push_back (std::inner_product (shape[(std::size_t) t].begin(), shape[(std::size_t) t].end(), shape[(std::size_t) (t + lag)].begin(), 0.0));
        if (likeness.size() < 20)
            return 0.0;
        const auto at = likeness.begin() + (std::ptrdiff_t) (likeness.size() * 3 / 4);
        std::nth_element (likeness.begin(), at, likeness.end());
        return *at;
    }

    /** Height of a frequency over both of its sides (dB), averaged over the moments with sound. In speech the partials of the
        voice wander over every frequency and leave no trace in this average; what is left is what rings. */
    struct Ring
    {
        static constexpr int kStep = 24, kSide = 7; // points per octave; where both sides are measured
        double hz = 0.0, heightDb = 0.0, q = 8.0;
        std::array<double, 2 * kSide + 1> over {};  // how far it stands above the line from one side to the other
        /** The same between the points, 0 outside. */
        [[nodiscard]] double overAt (double f) const noexcept
        {
            const double x = kStep * std::log2 (f / hz) + kSide;
            if (x <= 0.0 || x >= 2.0 * kSide)
                return 0.0;
            const auto i = (std::size_t) x;
            return over[i] + (x - (double) i) * (over[i + 1] - over[i]);
        }
    };
    constexpr double kNoRing = 3.0; // dB: this high stands many a frequency of a recording without a ring
    std::vector<Ring> ringsOf (const FineSpectrum& s)
    {
        constexpr int kStep = Ring::kStep, kSide = Ring::kSide;
        const int first = (int) std::ceil (kStep * std::log2 (250.0)), last = (int) std::floor (kStep * std::log2 (std::min (9000.0, 0.4 * s.binHz * 2.0 * s.bins)));
        std::vector<double> whole ((std::size_t) s.frames, 0.0);
        double loudest = -300.0;
        for (int t = 0; t < s.frames; ++t)
        {
            whole[(std::size_t) t] = fastPowerDb (s.density (t, 100.0, 10000.0) + 1.0e-20);
            loudest = std::max (loudest, whole[(std::size_t) t]);
        }
        // Mean level of narrow bands, in dB, so the loud vowels do not decide alone.
        const int margin = 12;
        std::vector<double> level;
        for (int k = first - margin; k <= last + margin; ++k)
        {
            const double hz = std::exp2 ((double) k / kStep);
            double sum = 0.0;
            int n = 0;
            for (int t = 0; t < s.frames; ++t)
                if (whole[(std::size_t) t] > loudest - 35.0)
                {
                    sum += fastPowerDb (s.density (t, hz * std::exp2 (-1.0 / 14.0), hz * std::exp2 (1.0 / 14.0)) + 1.0e-20);
                    ++n;
                }
            level.push_back (n > 0 ? sum / n : -200.0);
        }
        auto height = [&] (int i) { return level[(std::size_t) i] - 0.5 * (level[(std::size_t) (i - kSide)] + level[(std::size_t) (i + kSide)]); };
        std::vector<Ring> rings;
        for (int i = margin; i + margin < (int) level.size(); ++i)
        {
            const double h = height (i);
            if (h < 9.0 || h < height (i - 1) || h < height (i + 1))
                continue;
            // Width at half height: narrower than a formant, wider than a note.
            int l = i, r = i;
            while (l > i - margin && level[(std::size_t) l] > level[(std::size_t) i] - 0.5 * h)
                --l;
            while (r < i + margin && level[(std::size_t) r] > level[(std::size_t) i] - 0.5 * h)
                ++r;
            const double width = std::max (1.0, (double) (r - l) - 1.5) / kStep;
            if (width < 0.36)
            {
                Ring ring { std::exp2 ((double) (first - margin + i) / kStep), h, qForWidth (width) };
                const double low = level[(std::size_t) (i - kSide)], high = level[(std::size_t) (i + kSide)];
                for (int k = 0; k <= 2 * kSide; ++k)
                    ring.over[(std::size_t) k] = std::max (0.0, level[(std::size_t) (i - kSide + k)] - low - (high - low) * k / (2.0 * kSide));
                rings.push_back (ring);
            }
        }
        std::sort (rings.begin(), rings.end(), [] (const Ring& a, const Ring& b) { return a.heightDb > b.heightDb; });
        return rings;
    }

    /** How far a bell of this gain brings a ring down, when nothing else moves (dB, negative). */
    double ringChange (const Ring& r, BandSettings b, double gain) noexcept
    {
        BandDesign design;
        designBand (b, gain, b.q, 48000.0, design);
        const double side = std::exp2 ((double) Ring::kSide / Ring::kStep);
        const auto db = [&] (double hz) { return 10.0 * std::log10 (design.analogPower (hz)); };
        return db (r.hz) - 0.5 * (db (r.hz / side) + db (r.hz * side));
    }

    /** Lines that never change, not even in the pauses: hum, whistles, screens. Looked for in the quieter half of the frames, where
        the voice or the music covers them least; kept when they stick out of their band for a tenth of the time and are less than
        62 dB below the loud moments (what is softer nobody will ever hear), the most audible first. */
    std::vector<Tone> tonesOf (const FineSpectrum& s, const LevelMap& map, const Audibility& ear, StopFlag stop)
    {
        std::vector<std::pair<double, int>> order;
        for (int t = 0; t < s.frames; ++t)
            if (const double p = s.density (t, 60.0, 12000.0); p > 1.0e-13)
                order.emplace_back (p, t);
        std::sort (order.begin(), order.end());
        const std::size_t many = std::max<std::size_t> (25, order.size() / 2);
        if (order.size() < many)
            return {};
        std::vector<float> quiet ((std::size_t) s.bins, -200.0f), spread ((std::size_t) s.bins), v (many);
        for (int k = 1; k < s.bins; ++k)
        {
            if (k % 256 == 0 && isSet (stop))
                return {};
            for (std::size_t i = 0; i < many; ++i)
                v[i] = s.power[(std::size_t) (order[i].second * s.bins + k)];
            const auto low = v.begin() + (std::ptrdiff_t) (many / 8), high = v.begin() + (std::ptrdiff_t) (many * 5 / 8);
            std::nth_element (v.begin(), low, v.end());
            quiet[(std::size_t) k] = (float) fastPowerDb (*low + 1.0e-20);
            std::nth_element (v.begin(), high, v.end());
            spread[(std::size_t) k] = (float) fastPowerDb (*high + 1.0e-20) - quiet[(std::size_t) k];
        }
        std::vector<Tone> tones;
        for (int k = 5; k + 5 < s.bins; ++k)
        {
            const float q = quiet[(std::size_t) k];
            if (spread[(std::size_t) k] > 4.0f || q < quiet[(std::size_t) k - 1] || q < quiet[(std::size_t) k + 1])
                continue;
            std::vector<float> around;
            const int reach = std::max (8, k / 12);
            for (int j = std::max (1, k - reach); j <= std::min (s.bins - 1, k + reach); ++j)
                if (std::abs (j - k) > 3)
                    around.push_back (quiet[(std::size_t) j]);
            std::nth_element (around.begin(), around.begin() + (std::ptrdiff_t) (around.size() / 2), around.end());
            if (const double h = q - around[around.size() / 2]; h > 14.0)
            {
                // Between the bins.
                const double a = quiet[(std::size_t) k - 1], c = quiet[(std::size_t) k + 1], at = 0.5 * (a - c) / std::min (-1.0e-6, a - 2.0 * q + c);
                Tone tone { (k + std::clamp (at, -0.5, 0.5)) * s.binHz, h, q + s.sineDb };
                if (tone.levelDb < ear.loudDb() - 62.0)
                    continue;
                const int b = LevelMap::bandOf (tone.hz);
                int moments = 0;
                for (int t = 0; t < map.frames; ++t)
                    if (tone.levelDb > map.midAt (t)[b] - 6.0)
                    {
                        tone.audible += ear.loudness (t, b, tone.levelDb) / map.frames;
                        ++moments;
                    }
                if (moments > map.frames / 10)
                    tones.push_back (tone);
            }
        }
        std::sort (tones.begin(), tones.end(), [] (const Tone& a, const Tone& b) { return a.audible != b.audible ? a.audible > b.audible : a.levelDb > b.levelDb; });
        return tones;
    }

    bool isMains (double hz) noexcept
    {
        for (const double mains : { 50.0, 60.0 })
            if (const double m = std::round (hz / mains); m >= 1.0 && m <= 12.0 && std::abs (hz - m * mains) < 0.2 + 0.001 * hz)
                return true;
        return false;
    }
    /** In music a line that never moves is more often a held note than a fault: there it has to sit on the mains or be far softer
        than the music; down where the bass plays, and the ear weighs little, only the mains count. Behind a voice a line is a
        fault, unless it is so loud that it can only be meant. */
    bool mayBeMusic (const Tone& t, const Audibility& ear, bool notes) noexcept
    {
        return ! isMains (t.hz) && ((notes && t.hz < 120.0) || t.levelDb + earWeightDb (t.hz) > ear.usualDb() - (notes ? 26.0 : 13.5));
    }

    /** What lies below this frequency is played, not a rumble: a line that stays there and is not the mains, with a good part of
        the power, or notes that last and change: the shape of the spectrum, without its mean over time, is still like itself 0.2 s
        later (correlation; noise has none). */
    struct LowNotes
    {
        double line = -100.0, likeness = 0.0; // dB: the strongest line against all of it
        [[nodiscard]] bool played() const noexcept { return line > -8.0 || likeness > 0.20; }
    };
    LowNotes lowNotes (const FineSpectrum& s, const std::vector<Tone>& tones, double topHz)
    {
        LowNotes r;
        const int lo = std::max (2, (int) std::floor (25.0 / s.binHz)), hi = std::min (s.bins, std::max (lo + 8, (int) std::ceil (topHz / s.binHz) + 1)), n = hi - lo;
        if (s.frames < 30 || n < 6)
            return r;
        double power = 0.0, loudest = -300.0;
        std::vector<double> mean ((std::size_t) n, 0.0), level ((std::size_t) s.frames);
        std::vector<float> shape ((std::size_t) (s.frames * n));
        for (int t = 0; t < s.frames; ++t)
        {
            double sum = 0.0;
            for (int k = 0; k < n; ++k)
            {
                const double p = s.power[(std::size_t) (t * s.bins + lo + k)];
                sum += p;
                shape[(std::size_t) (t * n + k)] = (float) fastPowerDb (p + 1.0e-14);
                mean[(std::size_t) k] += shape[(std::size_t) (t * n + k)] / s.frames;
            }
            power += sum / s.frames;
            level[(std::size_t) t] = fastPowerDb (sum + 1.0e-20);
            loudest = std::max (loudest, level[(std::size_t) t]);
        }
        const double all = fastPowerDb (power / 1.5 + 1.0e-20) + s.sineDb; // as one sine, which fills a bin and a half
        for (const auto& t : tones)
            if (t.hz < topHz && ! isMains (t.hz))
                r.line = std::max (r.line, t.levelDb - all);
        for (int t = 0; t < s.frames; ++t)
        {
            auto* row = shape.data() + t * n;
            double middle = 0.0, energy = 0.0;
            for (int k = 0; k < n; ++k)
                middle += (row[k] -= (float) mean[(std::size_t) k]) / n;
            for (int k = 0; k < n; ++k)
            {
                row[k] -= (float) middle;
                energy += (double) row[k] * row[k];
            }
            const auto scale = (float) (1.0 / std::sqrt (energy + 1.0e-9));
            for (int k = 0; k < n; ++k)
                row[k] *= scale;
        }
        constexpr int lag = 5;
        double sum = 0.0;
        int count = 0;
        for (int t = 0; t + lag < s.frames; ++t)
            if (level[(std::size_t) t] > loudest - 25.0 && level[(std::size_t) (t + lag)] > loudest - 25.0)
            {
                for (int k = 0; k < n; ++k)
                    sum += (double) shape[(std::size_t) (t * n + k)] * shape[(std::size_t) ((t + lag) * n + k)];
                ++count;
            }
        r.likeness = count > 20 ? sum / count : 0.0;
        return r;
    }

    // ---- colour -------------------------------------------------------------------------------
    /** What there is too much of: dB to take away per band where the sound stands further above the usual balance than good
        recordings do from each other. Only cuts, and only what is plain. Tried on all 187 recordings with faults put in on
        purpose: a cut of what is beyond 1.3 standard deviations between 150 and 700 Hz (1.6 above) brings a muddy, boxy or
        harsh recording closer to what it was and leaves the others alone; a lift of what seems missing takes a recording away
        from itself as often as not. How bright or full a sound should be is a matter of taste: Signature and Duel ask. */
    std::array<double, B> excessOf (const Balance& r)
    {
        std::array<double, B> add {};
        if (r.kind == Balance::Kind::Unknown)
            return add;
        for (int b = std::max (r.from, LevelMap::bandOf (150.0)); b < r.to; ++b)
        {
            const double hz = LevelMap::centreHz (b);
            const bool low = hz < 700.0;
            if (! low && ! r.alone)
                break;
            const double over = r.away[(std::size_t) b] - (low && r.alone ? 1.3 : 1.6) * thirdAt (r.usual().spread, hz);
            if (over > 0.0)
                add[(std::size_t) b] = -std::min (over, r.alone ? 7.0 : 5.0);
        }
        // Stretches narrower than half an octave say nothing about the balance.
        for (int b = 0; b < B;)
        {
            int e = b;
            while (e < B && add[(std::size_t) e] != 0.0 && (add[(std::size_t) e] > 0.0) == (add[(std::size_t) b] > 0.0))
                ++e;
            if (e - b < 3)
                std::fill (add.begin() + b, add.begin() + std::max (e, b + 1), 0.0);
            b = std::max (e, b + 1);
        }
        return add;
    }

    /** A band and the correction it stands for (dB to add, per band of the map). */
    struct Broad
    {
        BandSettings band;
        std::array<double, B> add {};
    };
    /** One broad filter for every stretch of the correction. */
    std::vector<Broad> broadBands (const std::array<double, B>& add)
    {
        std::vector<Broad> bands;
        for (int b = 0; b < B;)
        {
            if (add[(std::size_t) b] == 0.0)
            {
                ++b;
                continue;
            }
            const bool up = add[(std::size_t) b] > 0.0;
            int e = b;
            double most = 0.0, sum = 0.0, centre = 0.0;
            for (; e < B && add[(std::size_t) e] != 0.0 && (add[(std::size_t) e] > 0.0) == up; ++e)
            {
                const double v = std::abs (add[(std::size_t) e]);
                most = std::max (most, v);
                sum += v;
                centre += v * (e + 0.5);
            }
            BandSettings s;
            s.used = true;
            s.frequency = 20.0 * std::exp2 (centre / sum / LevelMap::kPerOctave);
            s.gainDb = (up ? 1.0 : -1.0) * most;
            s.q = std::clamp (qForWidth (std::max (1.0, (double) (e - b) / LevelMap::kPerOctave)), 0.4, 1.4);
            if (LevelMap::edgeHz (e) > 11000.0)
            {
                s.shape = BandShape::HighShelf;
                s.frequency = LevelMap::edgeHz (b) * std::sqrt (std::sqrt (LevelMap::edgeHz (e) / LevelMap::edgeHz (b)));
                s.gainDb = (up ? 1.0 : -1.0) * sum / (e - b);
                s.q = std::sqrt (0.5);
            }
            Broad broad { s, {} };
            std::copy (add.begin() + b, add.begin() + e, broad.add.begin() + b);
            bands.push_back (broad);
            b = e;
        }
        return bands;
    }

    /** A few bands that make a whole correction together; what each of them stands for is left empty. */
    std::vector<Broad> fittedBands (const std::array<double, B>& add)
    {
        std::vector<double> hz, db, weight;
        for (int b = LevelMap::bandOf (35.0); b < B; ++b)
        {
            hz.push_back (LevelMap::centreHz (b));
            db.push_back (add[(std::size_t) b]);
            weight.push_back (1.0);
        }
        CurveFitSettings set;
        set.maxBands = 5;
        set.toleranceDb = 0.5;
        set.allowCuts = false;
        set.minQ = 0.3;
        set.maxQ = 2.5;
        std::vector<Broad> bands;
        for (const auto& b : fitCurve (hz, db, weight, set).bands)
            bands.push_back ({ b, {} });
        return bands;
    }

    /** The ideal of a defect that is always there: the recording plus these dB. */
    void wantAlways (Defect& d, const LevelMap& map, const std::array<double, B>& add)
    {
        for (int t = 0; t < map.frames; ++t)
            for (int c = 0; c < B; ++c)
                d.ideal.midLess[(std::size_t) (t * B + c)] = d.ideal.sideLess[(std::size_t) (t * B + c)] = (float) -add[(std::size_t) c];
    }

    void addColour (const LevelMap& map, const Audibility& ear, const EqParameters& now, double fs, const std::vector<Broad>& bands, double smallest, std::vector<Defect>& out)
    {
        for (const auto& broad : bands)
        {
            auto b = broad.band;
            b.gainDb = std::clamp (std::round (b.gainDb * 10.0) / 10.0, -8.0, 8.0);
            if (std::abs (b.gainDb) < smallest)
                continue;
            Defect d (map);
            const auto r = effectOf (now, { b }, fs);
            d.lo = B;
            d.hi = 0;
            for (int c = 0; c < B; ++c)
            {
                if (std::abs (r[(std::size_t) c]) > 0.35 * std::abs (b.gainDb))
                {
                    d.lo = std::min (d.lo, c);
                    d.hi = c + 1;
                }
            }
            wantAlways (d, map, broad.add);
            if (d.hi <= d.lo)
                continue;
            d.item.kind = AdviceItem::Kind::Colour;
            d.item.band = b;
            d.item.lowHz = LevelMap::edgeHz (d.lo);
            d.item.highHz = LevelMap::edgeHz (d.hi);
            d.item.sizeDb = b.gainDb;
            d.untouched = audibleDistance (map, d.ideal, ear);
            out.push_back (std::move (d));
        }
    }
    /** Loudness of a map (K-weighted power of its moments with sound, dB): to play before and after equally loud. */
    double loudnessDb (const LevelMap& map, const Audibility& ear)
    {
        std::array<double, B> k {};
        for (int b = 0; b < B; ++b)
            k[(std::size_t) b] = loudnessWeight (LevelMap::centreHz (b));
        double power = 0.0;
        for (const int t : ear.active())
            if (t < map.frames)
                for (int b = 0; b < B; ++b)
                    power += k[(std::size_t) b] * (dbToPower (map.midAt (t)[b]) + dbToPower (map.sideAt (t)[b]));
        return fastPowerDb (std::max (power, 1.0e-20));
    }
} // namespace

std::vector<BandSettings> bandsFor (const EqParameters& now, const std::vector<BandSettings>& change)
{
    const double scale = std::max (0.05, now.scale);
    const auto isPoint = [] (BandShape s) { return s == BandShape::Bell || s == BandShape::LowShelf || s == BandShape::HighShelf; };
    const auto limited = [] (double db) { return std::clamp (db, -kMaxBandGainDb, kMaxBandGainDb); };
    const bool exact = now.model == GainModel::Exact;
    const auto design = exact ? makeDesign (now, 48000.0) : EqDesign {};
    auto bands = change;
    for (std::size_t i = 0; i < bands.size(); ++i)
    {
        auto& b = bands[i];
        if (! shapeHasGain (b.shape))
            continue;
        double gain = b.gainDb;
        if (exact && isPoint (b.shape))
        {
            // The curve will pass through this point: where it is now, and what every new band adds there.
            double level = 0.0;
            for (int k = 0; k < kNumBands; ++k)
                if (const auto& o = now.bands[(std::size_t) k]; o.active() && o.placement == b.placement && isPoint (o.shape))
                    level += design.bandMagnitudeDb (k, b.frequency, true);
            for (std::size_t k = 0; k < change.size(); ++k)
                if (const auto& o = change[k]; k != i && o.gainDb != 0.0 && o.placement == b.placement && isPoint (o.shape))
                {
                    BandDesign d;
                    designBand (o, o.gainDb, o.q, 48000.0, d);
                    level += 10.0 * std::log10 (std::max (d.analogPower (b.frequency), 1.0e-12));
                }
            gain += level / (b.shape == BandShape::Bell ? 1.0 : 0.5);
        }
        else if (now.model == GainModel::Proportional && b.shape == BandShape::Bell && gain != 0.0)
            b.q = std::clamp (b.q * b.q / proportionalQ (b.q, gain), kMinBandQ, maxQFor (b.shape));
        b.gainDb = limited (gain / scale);
        b.rangeDb = limited (b.rangeDb / scale);
    }
    return bands;
}

double loudnessWeight (double hz) noexcept
{
    static const auto stages = LoudnessMeter::kWeighting (48000.0);
    const double w = kTwoPi * std::min (hz, 23000.0) / 48000.0;
    return std::norm (stages[0].response (w)) * std::norm (stages[1].response (w));
}

PhaseAdvice advisePhase (const EqParameters& p, double fs)
{
    // Group delay of the zero-latency curve against the smallest one that is heard (Blauert and Laws 1978: 3.2 ms at 500 Hz, 2 at
    // 1 kHz, 1 at 2 kHz, 1.5 at 4 kHz, 2 at 8 kHz; below 500 Hz the same share of a period, 1.6 periods).
    PhaseAdvice a;
    const auto design = makeDesign (p, fs);
    const auto limitOf = [] (double hz) {
        constexpr std::array<double, 5> f { 500.0, 1000.0, 2000.0, 4000.0, 8000.0 }, ms { 3.2, 2.0, 1.0, 1.5, 2.0 };
        if (hz <= f.front())
            return std::max (3.2, 1600.0 / hz);
        for (std::size_t i = 0; i + 1 < f.size(); ++i)
            if (hz <= f[i + 1])
                return ms[i] + (ms[i + 1] - ms[i]) * std::log2 (hz / f[i]);
        return ms.back();
    };
    // The ear hears one critical band (Glasberg and Moore 1990) at a time: what counts is the mean delay of what is left in it, by
    // power. A narrow notch holds almost nothing back, because there is almost nothing in it; a narrow peak holds back all it lifts.
    const double lowest = 25.0, top = std::min (16000.0, 0.45 * fs);
    std::vector<double> grid, places;
    for (double hz = lowest; hz < top; hz *= std::exp2 (1.0 / 96.0))
        grid.push_back (hz);
    for (double hz = 30.0; hz < 0.95 * top; hz *= std::exp2 (1.0 / 24.0))
        places.push_back (hz);
    for (const auto& b : p.bands)
        if (b.active() && b.frequency > 30.0 && b.frequency < 0.95 * top)
        {
            places.push_back (b.frequency);
            for (int k = -16; k <= 16; ++k)
                if (const double hz = b.frequency * std::exp2 (0.125 * k / std::max (b.q, 0.5)); hz > lowest && hz < top)
                    grid.push_back (hz);
        }
    std::sort (grid.begin(), grid.end());
    grid.erase (std::unique (grid.begin(), grid.end(), [] (double x, double y) { return y - x < 1.0e-6 * x; }), grid.end());
    double worst = 0.0;
    for (const auto part : { StereoMode::Stereo, StereoMode::Mid, StereoMode::Side, StereoMode::Left, StereoMode::Right })
    {
        if (part != StereoMode::Stereo && ! design.uses (part))
            continue;
        std::vector<double> power { 0.0 }, late { 0.0 }; // up to each frequency: what passes, and the same times its delay
        auto before = design.digitalResponse (grid.front(), part);
        for (std::size_t i = 1; i < grid.size(); ++i)
        {
            const auto h = design.digitalResponse (grid[i], part);
            const double width = grid[i] - grid[i - 1], passes = 0.5 * (std::norm (h) + std::norm (before)) * width;
            const double seconds = std::norm (before) > 0.0 && std::norm (h) > 0.0 ? -std::arg (h / before) / (kTwoPi * width) : 0.0;
            power.push_back (power.back() + passes);
            late.push_back (late.back() + passes * seconds);
            before = h;
        }
        const auto upTo = [&grid] (const std::vector<double>& sum, double hz) {
            const auto k = (std::size_t) std::clamp<std::ptrdiff_t> (std::upper_bound (grid.begin(), grid.end(), hz) - grid.begin(), 1, (std::ptrdiff_t) grid.size() - 1);
            const double t = std::clamp ((hz - grid[k - 1]) / (grid[k] - grid[k - 1]), 0.0, 1.0);
            return sum[k - 1] + t * (sum[k] - sum[k - 1]);
        };
        for (const double hz : places)
        {
            const double half = 0.5 * 24.7 * (0.00437 * hz + 1.0), lo = std::max (lowest, hz - half), hi = std::min (grid.back(), hz + half);
            const double passes = upTo (power, hi) - upTo (power, lo);
            if (passes < dbToPower (-12.0) * (hi - lo))
                continue; // what a deep cut has removed cannot be heard late
            const double ms = 1000.0 * (upTo (late, hi) - upTo (late, lo)) / passes, share = std::abs (ms) / limitOf (hz);
            if (share > worst)
            {
                worst = share;
                a.delayMs = ms;
                a.hz = hz;
                a.limitMs = limitOf (hz);
            }
        }
    }
    a.heard = worst > 1.5; // those limits are for clicks on headphones: music hides more
    return a;
}

Advice Advisor::run (const Request& q)
{
    Advice advice;
    const int longest = (int) (kLongestSeconds * q.sampleRate);
    const int from = std::max (0, q.samples - longest), count = q.samples - from;
    if (q.left == nullptr || count < (int) (kShortestSeconds * q.sampleRate))
        return advice;
    Recording rec;
    rec.fs = q.sampleRate;
    rec.left.assign (q.left + from, q.left + from + count);
    rec.stop = q.stop;
    if (q.right != nullptr && ! std::equal (rec.left.begin(), rec.left.end(), q.right + from))
    {
        // A voice on one channel only is a mono recording.
        rec.right.assign (q.right + from, q.right + from + count);
        const auto energy = [] (const std::vector<float>& v) { return std::inner_product (v.begin(), v.end(), v.begin(), 0.0); };
        const double l = energy (rec.left), r = energy (rec.right);
        if (l < 1.0e-5 * r)
            rec.left.swap (rec.right);
        if (std::min (l, r) < 1.0e-5 * std::max (l, r))
            rec.right.clear();
    }
    auto stopped = [&q] { return isSet (q.stop); };
    auto report = [&q] (double x) {
        if (q.progress != nullptr)
            q.progress->store ((float) x);
    };
    auto each = [&q] (int n, const std::function<void (int)>& job) {
        if (q.parallel)
            q.parallel (n, job);
        else
            for (int i = 0; i < n; ++i)
                job (i);
    };

    // The equalizer as it is, without the parts that only change the level or the delay.
    auto base = q.current;
    base.phase = PhaseMode::Minimum;
    base.gainComp = GainCompMode::Off;
    base.outputGainDb = 0.0;
    base.character = CharacterMode::Clean;
    base.bypass = false;
    const int room = (int) std::count_if (base.bands.begin(), base.bands.end(), [] (const BandSettings& b) { return ! b.used; });
    const auto now = play (rec, base, {}, 0, B, true);
    ++advice.tried;
    const Audibility ear (now.map);
    advice.seconds = (double) ear.active().size() * LevelMap::kHopSeconds;
    if (stopped() || advice.seconds < 0.8 * kShortestSeconds)
        return advice;
    advice.enough = true;
    advice.full = room == 0;
    if (advice.full)
        return advice;
    {
        AverageLevels average (rec.fs);
        average.add (now.map);
        advice.levels = average.levels();
    }
    report (0.12);
    const Study study (now.map, ear, q.stop);

    // ---- find ----------------------------------------------------------------------------------
    std::vector<Defect> defects;
    int lowest = 0;
    const FineSpectrum fine (now.mono, rec.fs, q.stop);
    if (stopped())
        return advice;
    const auto tones = q.colourOnly ? std::vector<Tone> {} : tonesOf (fine, now.map, ear, q.stop);
    const double held = heldNotes (fine, tones), heldWithLines = std::max (held, heldNotes (fine, {}));
    if (! q.colourOnly)
    {
        // A loud rumble makes a voice look like a mix, which has lows of its own: first as if it were a voice; if what is left
        // above the rumble is none, or what is below it is played, again as a mix.
        Defect d (now.map);
        bool found = findLowEnd (study, now.map, base, true, d);
        if (found && (lowNotes (fine, tones, d.item.highHz).played() || ! balanceOf (study, now.map, ear, d.hi, held).alone))
        {
            d = Defect (now.map);
            found = findLowEnd (study, now.map, base, false, d);
        }
        if (found)
        {
            // Below, nothing should be left but what the cut leaves.
            lowest = d.hi;
            const auto r = effectOf (base, { d.item.band }, rec.fs);
            std::array<double, B> add {};
            std::copy (r.begin(), r.begin() + d.hi, add.begin());
            wantAlways (d, now.map, add);
            defects.push_back (std::move (d));
        }
    }
    const auto balance = balanceOf (study, now.map, ear, lowest, held);
    if (stopped())
        return advice;
    auto corrected = study; // what is left once the narrow faults are gone: the colour is judged on that
    {
        const auto handled = [&base, &defects] (double hz) {
            for (const auto& b : base.bands)
                if ((b.active() && b.shape == BandShape::Notch && std::abs (std::log2 (b.frequency / hz)) < 0.03) || (cutsLows (b) && b.frequency > hz))
                    return true;
            return std::any_of (defects.begin(), defects.end(), [hz] (const Defect& d) { return d.item.kind == AdviceItem::Kind::LowCut && d.item.band.frequency > 1.15 * hz; });
        };
        int kept = 0;
        for (const auto& t : tones)
        {
            if (kept == 3 || t.hz < 30.0 || t.hz > 18000.0 || handled (t.hz) || mayBeMusic (t, ear, ! balance.alone || held >= kHeldNotes))
                continue;
            Defect d (now.map);
            auto& b = d.item.band;
            b.used = true;
            b.shape = BandShape::Notch;
            b.frequency = t.hz;
            b.q = 30.0;
            d.lo = LevelMap::bandOf (t.hz);
            d.hi = d.lo + 1;
            // Without the line the band has the rest of its power.
            for (int f = 0; f < now.map.frames; ++f)
            {
                const float level = now.map.midAt (f)[d.lo];
                const double power = dbToPower (level);
                d.ideal.midLess[(std::size_t) (f * B + d.lo)] = level - (float) fastPowerDb (std::max (power - dbToPower (t.levelDb), 0.01 * power));
            }
            d.item.kind = AdviceItem::Kind::Tone;
            d.item.lowHz = t.hz / edgeRatioOf (b.q);
            d.item.highHz = t.hz * edgeRatioOf (b.q);
            d.item.sizeDb = t.heightDb;
            defects.push_back (std::move (d));
            ++kept;
        }
        kept = 0;
        if (heldWithLines < kHeldNotes && ! q.colourOnly) // in doubt it is a note
            for (const auto& c : ringsOf (fine))
            {
                if (kept == 2 || std::any_of (defects.begin(), defects.end(), [&c] (const Defect& d) { return d.item.kind == AdviceItem::Kind::Tone && std::abs (std::log2 (d.item.band.frequency / c.hz)) < 0.2; }))
                    continue;
                Defect d (now.map);
                auto& b = d.item.band;
                b.used = true;
                b.frequency = c.hz;
                b.q = std::clamp (c.q, 3.0, 12.0);
                // As deep as it takes to bring it down to the height that anything may have, at most 10 dB.
                double gain = -2.0;
                while (gain > -10.0 && c.heightDb + ringChange (c, b, gain) > kNoRing)
                    gain -= 0.1;
                b.gainDb = std::round (10.0 * gain) / 10.0;
                const auto r = effectOf (base, { b }, rec.fs);
                for (int k = 0; k < B; ++k)
                    corrected.average[(std::size_t) k] += r[(std::size_t) k];
                const double e = edgeRatioOf (b.q);
                d.lo = LevelMap::bandOf (c.hz / e);
                d.hi = LevelMap::bandOf (c.hz * e) + 1;
                std::array<double, B> add {};
                for (int k = d.lo; k < d.hi; ++k)
                    add[(std::size_t) k] = -c.overAt (LevelMap::centreHz (k)) * (c.heightDb - kNoRing) / c.heightDb;
                wantAlways (d, now.map, add);
                d.item.kind = AdviceItem::Kind::Resonance;
                d.item.lowHz = c.hz / e;
                d.item.highHz = c.hz * e;
                d.item.sizeDb = c.heightDb;
                d.untouched = audibleDistance (now.map, d.ideal, ear);
                defects.push_back (std::move (d));
                ++kept;
            }
    }
    if (stopped())
        return advice;
    report (0.25);
    if (! q.colourOnly)
        findSurges (study, ear, now.map, balance, makeDesign (base, rec.fs), defects, 3);
    if (q.signature != nullptr)
    {
        const auto wanted = q.signature->correction (advice.levels);
        addColour (now.map, ear, base, rec.fs, fittedBands (wanted), 0.6, defects);
        if (! defects.empty())
            wantAlways (defects.front(), now.map, wanted); // the first one stands for all of it
    }
    else
        addColour (now.map, ear, base, rec.fs, broadBands (excessOf (balanceOf (corrected, now.map, ear, lowest, held))), 1.5, defects);
    if (stopped())
        return advice;
    if ((int) defects.size() > room)
        defects.erase (defects.begin() + room, defects.end());
    if (defects.empty())
    {
        report (1.0);
        return advice;
    }
    report (0.30);

    if (q.lookOnly)
    {
        for (auto& d : defects)
        {
            if (! d.remedies.empty())
            {
                if (d.untouched < 0.03)
                    continue; // so little that only a trial could tell
                d.item.band = d.remedies.front(); // the usual one, untried
            }
            advice.items.push_back (d.item);
        }
        report (1.0);
        return advice;
    }

    // ---- try -----------------------------------------------------------------------------------
    // Remedies of defects far from each other are played together, each judged in its own region: first on the seven seconds
    // that hold most of them, then the best of each kind on all of it. (A threshold that follows the sound may look well on seven
    // seconds and take what is too much for usual after twenty.)
    constexpr int kExcerpt = 350, kMargin = 7;
    std::vector<std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < defects.size(); ++i)
    {
        if (defects[i].remedies.empty())
            continue;
        const auto apart = [&] (std::size_t j) { return defects[i].lo > defects[j].hi + 2 * kMargin || defects[j].lo > defects[i].hi + 2 * kMargin; };
        const auto g = std::find_if (groups.begin(), groups.end(), [&] (const auto& members) { return std::all_of (members.begin(), members.end(), apart); });
        if (g != groups.end())
            g->push_back (i);
        else
            groups.push_back ({ i });
    }
    std::vector<Excerpt> where (groups.size());
    for (std::size_t g = 0; g < groups.size(); ++g)
    {
        std::vector<double> until ((std::size_t) now.map.frames + 1, 0.0);
        for (int t = 0; t < now.map.frames; ++t)
        {
            double sum = 0.0;
            for (const auto i : groups[g])
                for (int b = defects[i].lo; b < defects[i].hi; ++b)
                    sum += (defects[i].ideal.midLess[(std::size_t) (t * B + b)] + defects[i].ideal.sideLess[(std::size_t) (t * B + b)]) / std::max (1.0, defects[i].item.sizeDb * defects[i].item.share);
            until[(std::size_t) t + 1] = until[(std::size_t) t] + sum;
        }
        if (now.map.frames > kExcerpt)
        {
            int at = 0;
            for (int t = 0; t + kExcerpt <= now.map.frames; t += 10)
                if (until[(std::size_t) (t + kExcerpt)] - until[(std::size_t) t] > until[(std::size_t) (at + kExcerpt)] - until[(std::size_t) at])
                    at = t;
            where[g] = { at, at + kExcerpt };
        }
    }
    auto rangeOf = [&] (const std::vector<std::size_t>& members) {
        int lo = B, hi = 0;
        for (const auto i : members)
        {
            lo = std::min (lo, std::max (0, defects[i].lo - kMargin));
            hi = std::max (hi, std::min (B, defects[i].hi + kMargin));
        }
        return std::pair { lo, hi };
    };
    std::vector<std::vector<double>> score (defects.size());
    std::vector<std::vector<Change>> changes (defects.size()); // on the whole recording
    auto tryAll = [&] (bool whole, double from1, double to1) {
        struct Trial
        {
            std::size_t group = 0, round = 0;
        };
        std::vector<Trial> trials;
        for (std::size_t g = 0; g < groups.size(); ++g)
        {
            std::size_t rounds = 0;
            for (const auto i : groups[g])
                rounds = std::max (rounds, defects[i].remedies.size());
            for (std::size_t r = 0; r < rounds; ++r)
                trials.push_back ({ g, r });
        }
        for (std::size_t i = 0; i < defects.size(); ++i)
        {
            score[i].assign (defects[i].remedies.size(), 1.0e9);
            changes[i].assign (whole ? defects[i].remedies.size() : 0, Change {});
        }
        std::atomic<int> done { 0 };
        each ((int) trials.size(), [&] (int k) {
            if (stopped())
                return;
            const auto& trial = trials[(std::size_t) k];
            const auto& members = groups[trial.group];
            std::vector<BandSettings> more;
            for (const auto i : members)
                if (trial.round < defects[i].remedies.size())
                    more.push_back (defects[i].remedies[trial.round]);
            const auto [lo, hi] = rangeOf (members);
            const auto part = whole ? Excerpt {} : where[trial.group];
            const auto played = play (rec, with (base, more), part, lo, hi);
            if (stopped())
                return;
            for (const auto i : members)
                if (trial.round < defects[i].remedies.size())
                {
                    const auto& d = defects[i];
                    const int first = std::max (0, d.lo - kMargin), last = std::min (B, d.hi + kMargin);
                    // Of two that do about as well: the whole band before the spectral one, a threshold that follows the sound before
                    // a level, and a band that moves before a cut that stays, which also takes what is not too much.
                    const auto& remedy = d.remedies[trial.round];
                    const double extra = remedy.rangeDb == 0.0 ? 1.15 : (remedy.spectral != BandSpectral::Off || remedy.detection == BandDetection::Fixed ? 1.04 : 1.0);
                    score[i][trial.round] = extra * audibleDistance (played.map, d.ideal, ear, first, last, part.from);
                    if (whole)
                        changes[i][trial.round] = changeOf (played.map, now.map, 0, first, last);
                }
            report (from1 + (to1 - from1) * (double) ++done / (double) trials.size());
        });
        advice.tried += (int) trials.size();
    };
    // The best remedy of each kind: with a threshold that follows the sound, with a level, or still.
    auto bestOfEach = [&] (std::size_t i) {
        const auto& d = defects[i];
        std::array<int, 3> best { -1, -1, -1 };
        for (int r = 0; r < (int) d.remedies.size(); ++r)
        {
            const auto& b = d.remedies[(std::size_t) r];
            auto& at = best[b.rangeDb == 0.0 ? 2 : (b.detection == BandDetection::Fixed ? 1 : 0)];
            if (at < 0 || score[i][(std::size_t) r] < score[i][(std::size_t) at])
                at = r;
        }
        std::vector<BandSettings> v;
        for (const int r : best)
            if (r >= 0)
                v.push_back (d.remedies[(std::size_t) r]);
        return v;
    };
    std::vector<std::vector<float>> mids (defects.size()), sides (defects.size()); // what each band changes on the whole recording
    if (! groups.empty())
    {
        tryAll (false, 0.30, 0.55);
        // Around the best ones.
        for (std::size_t i = 0; i < defects.size(); ++i)
        {
            const auto around = bestOfEach (i);
            defects[i].remedies.clear();
            for (const auto& b : around)
            {
                auto& v = defects[i].remedies;
                v.push_back (b);
                for (const double k : { 0.8, 1.25 })
                {
                    auto o = b;
                    (b.rangeDb != 0.0 ? o.rangeDb : o.gainDb) = std::max (balance.alone ? -13.0 : -7.0, (b.rangeDb != 0.0 ? b.rangeDb : b.gainDb) * k);
                    v.push_back (o);
                    o = b;
                    o.q = std::clamp (b.q * k, 0.4, 6.0);
                    v.push_back (o);
                    if (b.rangeDb != 0.0)
                    {
                        o = b;
                        (b.detection == BandDetection::Fixed ? o.thresholdDb : o.offsetDb) += k < 1.0 ? -1.5 : 1.5;
                        o.offsetDb = std::min (o.offsetDb, 24.0);
                        v.push_back (o);
                    }
                }
            }
        }
        tryAll (false, 0.55, 0.72);
        for (std::size_t i = 0; i < defects.size(); ++i)
            defects[i].remedies = bestOfEach (i);
        tryAll (true, 0.72, 0.80);
        for (std::size_t i = 0; i < defects.size(); ++i)
            if (! defects[i].remedies.empty())
            {
                const auto at = (std::size_t) (std::min_element (score[i].begin(), score[i].end()) - score[i].begin());
                defects[i].item.band = defects[i].remedies[at];
                mids[i] = std::move (changes[i][at].mid);
                sides[i] = std::move (changes[i][at].side);
            }
        changes.clear();
    }
    if (stopped())
        return advice;

    // ---- keep ----------------------------------------------------------------------------------
    // In dB the changes of the bands add up, so every combination is known.
    for (std::size_t i = 0; i < defects.size(); ++i)
        if (mids[i].empty())
        {
            const auto r = effectOf (base, { defects[i].item.band }, rec.fs);
            mids[i].resize (now.map.mid.size());
            for (std::size_t k = 0; k < mids[i].size(); ++k)
                mids[i][k] = (float) r[k % (std::size_t) B];
            sides[i] = mids[i];
        }
    std::vector<bool> kept (defects.size(), true);
    auto idealOf = [&] {
        IdealMap all (now.map);
        for (std::size_t d = 0; d < defects.size(); ++d)
            if (kept[d])
                for (std::size_t i = 0; i < all.midLess.size(); ++i)
                {
                    all.midLess[i] += defects[d].ideal.midLess[i];
                    all.sideLess[i] += defects[d].ideal.sideLess[i];
                }
        return all;
    };
    auto distanceWithout = [&] (const IdealMap& ideal, int skip) {
        LevelMap m = now.map;
        for (std::size_t d = 0; d < defects.size(); ++d)
            if (kept[d] && (int) d != skip)
                for (std::size_t i = 0; i < m.mid.size(); ++i)
                {
                    m.mid[i] += mids[d][i];
                    m.side[i] += sides[d][i];
                }
        return audibleDistance (m, ideal, ear);
    };
    std::vector<double> helps (defects.size(), 0.0);
    while (! q.colourOnly)
    {
        // Without each one: what does not help enough by itself goes, the least useful first.
        const auto ideal = idealOf();
        const double all = distanceWithout (ideal, -1);
        int worst = -1;
        double least = 0.0;
        for (std::size_t d = 0; d < defects.size(); ++d)
        {
            if (! kept[d] || defects[d].item.kind == AdviceItem::Kind::LowCut || defects[d].item.kind == AdviceItem::Kind::Tone)
                continue; // what does not belong to the sound goes, however quiet
            if (stopped())
                return advice;
            helps[d] = distanceWithout (ideal, (int) d) - all;
            if (const double over = helps[d] - std::max (0.004, 0.3 * defects[d].untouched); over < least)
            {
                least = over;
                worst = (int) d;
            }
        }
        if (worst < 0)
            break;
        kept[(std::size_t) worst] = false;
    }
    if (stopped())
        return advice;
    report (0.85);

    // ---- what it does, played for real ----------------------------------------------------------
    // The recording has the last word: when everything together does not help, only what never belonged to the sound goes.
    const auto isCleaning = [&defects] (std::size_t d) { return defects[d].item.kind == AdviceItem::Kind::LowCut || defects[d].item.kind == AdviceItem::Kind::Tone; };
    std::vector<BandSettings> chosen;
    Rendering last;
    IdealMap ideal (now.map);
    for (;;)
    {
        chosen.clear();
        bool cleaning = true;
        for (std::size_t d = 0; d < defects.size(); ++d)
            if (kept[d])
            {
                chosen.push_back (defects[d].item.band);
                cleaning = cleaning && isCleaning (d);
            }
        if (chosen.empty())
        {
            report (1.0);
            return advice;
        }
        last = play (rec, with (base, chosen));
        if (stopped())
            return advice;
        ++advice.tried;
        ideal = idealOf();
        // A line fills its band and part of the next one, more or less by where it falls: without it, those bands are as its notch
        // leaves them.
        for (std::size_t d = 0; d < defects.size(); ++d)
            if (kept[d] && defects[d].item.kind == AdviceItem::Kind::Tone)
                for (int t = 0; t < now.map.frames; ++t)
                    for (int c = std::max (0, defects[d].lo - 1); c < std::min (B, defects[d].hi + 1); ++c)
                    {
                        const auto i = (std::size_t) (t * B + c);
                        ideal.midLess[i] = now.map.mid[i] - last.map.mid[i];
                        ideal.sideLess[i] = now.map.side[i] - last.map.side[i];
                    }
        advice.before = audibleDistance (now.map, ideal, ear);
        advice.after = audibleDistance (last.map, ideal, ear);
        if (cleaning || advice.after < advice.before)
            break;
        for (std::size_t d = 0; d < defects.size(); ++d)
            kept[d] = kept[d] && isCleaning (d);
    }
    advice.trimDb = loudnessDb (now.map, ear) - loudnessDb (last.map, ear);
    const auto was0 = makeDesign (base, rec.fs), is0 = makeDesign (with (base, chosen), rec.fs);
    std::vector<std::pair<double, AdviceItem>> found;
    for (std::size_t d = 0; d < defects.size(); ++d)
        if (kept[d])
        {
            auto item = defects[d].item;
            const int lo = std::max (0, defects[d].lo - 1), hi = std::min (B, defects[d].hi + 1);
            const double was = audibleDistance (now.map, ideal, ear, lo, hi), is = audibleDistance (last.map, ideal, ear, lo, hi);
            item.solved = was > 0.0 ? std::clamp (1.0 - is / was, 0.0, 1.0) : 0.0;
            if (item.kind == AdviceItem::Kind::Resonance)
            {
                // By how much it stands out less, of what is more than anything may.
                const double f = item.band.frequency, side = std::exp2 ((double) Ring::kSide / Ring::kStep);
                const auto change = [&] (double hz) { return is0.magnitudeDb (hz) - was0.magnitudeDb (hz); };
                const double less = 0.5 * (change (f / side) + change (f * side)) - change (f);
                item.solved = std::clamp (less / std::max (1.0, item.sizeDb - kNoRing), 0.0, 1.0);
            }
            if (item.kind == AdviceItem::Kind::LowCut)
                item.roomDb = std::max (0.0, now.peakDb - play (rec, with (base, { item.band }), {}, 0, 1).peakDb);
            found.emplace_back (helps[d], item);
        }
    std::stable_sort (found.begin(), found.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    for (auto& f : found)
        advice.items.push_back (f.second);
    report (1.0);
    return advice;
}

} // namespace zygote::eq::dsp
