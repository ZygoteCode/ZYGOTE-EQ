#include "DSP/Dynamics/DynamicBands.h"

#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Filters/Svf.h"

#include <algorithm>
#include <cmath>
#include <emmintrin.h>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kSmoothingSeconds = 0.020;
    constexpr double kRestSeconds = 0.006; // back to rest before a structural change
    constexpr double kTwoStages = 0.6435942529055826; // sqrt (sqrt 2 - 1): two band-passes of this Q share the -3 dB width of one of Q 1
    constexpr int kLanes = AnalyticInput::kLanes;

    constexpr double kSpanStep = 6.0;     // dB: the tables end at multiples of this
    constexpr double kFarthestStep = 0.02; // of a coefficient in one control tick, for every step of the table the gain has moved

    double tickCoefficient (double seconds, double fs) noexcept
    {
        return std::exp (-(double) DynamicBands::kInterval / (std::max (seconds, 1.0e-6) * fs));
    }
    int ticksOf (int samples) noexcept { return (std::max (0, samples) + DynamicBands::kInterval - 1) / DynamicBands::kInterval; }
    double spanOf (double range) noexcept { return std::copysign (kSpanStep * std::ceil (std::max (std::abs (range), 0.01) / kSpanStep), range); }

    /** Power of pink noise through two equal band-passes of this Q, up to a constant: the integral of (1 + 4 Q^2 sinh^2 x)^-2. */
    double pinkPower (double q) noexcept
    {
        const double s2 = 4.0 * q * q - 1.0; // arctan (s) / s, continued below Q = 1/2
        if (std::abs (s2) < 1.0e-3)
            return 4.0 / 3.0;
        const double ratio = s2 > 0.0 ? std::atan (std::sqrt (s2)) / std::sqrt (s2) : std::atanh (std::sqrt (-s2)) / std::sqrt (-s2);
        return ratio * (1.0 - 1.0 / s2) + 1.0 / s2;
    }

    /** The part of the band structure that the moving filter and its input depend on. A band that is more than an octave away
        from one moment to the next (another preset, a step of the automation) is another band too: gliding there, it would act
        on everything it passes. */
    bool sameStructure (const BandSettings& a, const BandSettings& b) noexcept
    {
        return a.shape == b.shape && effectiveSlope (a.shape, a.slope) == effectiveSlope (b.shape, b.slope) && a.placement == b.placement && a.sidechain == b.sidechain
            && a.frequency <= 2.0 * b.frequency && b.frequency <= 2.0 * a.frequency;
    }
    bool sameDetector (const BandSettings& a, const BandSettings& b) noexcept
    {
        return a.detection == b.detection && a.freeDetection == b.freeDetection;
    }

    inline double svfStep (const double* c, double& s1, double& s2, double x) noexcept
    {
        const double v3 = x - s2;
        const double v1 = c[0] * s1 + c[1] * v3;
        const double v2 = s2 + c[1] * s1 + c[2] * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return c[3] * x + c[4] * v1 + c[5] * v2;
    }

    /** Frames of left and right become frames of mid and side. */
    void toMidSide (double* frames, int n) noexcept
    {
        const __m128d half = _mm_set1_pd (0.5);
        for (int i = 0; i < n; ++i)
        {
            double* f = frames + i * kLanes;
            const __m128d l = _mm_mul_pd (half, _mm_loadu_pd (f)), r = _mm_mul_pd (half, _mm_loadu_pd (f + 2));
            _mm_storeu_pd (f, _mm_add_pd (l, r));
            _mm_storeu_pd (f + 2, _mm_sub_pd (l, r));
        }
    }
} // namespace

//==================================================================================================
void DetectorSection::set (const BiquadCoefficients& c) noexcept
{
    const auto k = SvfCoefficients::fromBiquad (c);
    c1 = k.c1;
    c2 = k.c2;
    c3 = k.c3;
    m0 = k.m0;
    m1 = k.m1;
    m2 = k.m2;
}

void DetectorSection::clear() noexcept
{
    for (int i = 0; i < 4; ++i)
        s1[i] = s2[i] = 0.0;
}

void DetectorSection::run (double* frames, int pairs, int n) noexcept
{
    const __m128d k1 = _mm_set1_pd (c1), k2 = _mm_set1_pd (c2), k3 = _mm_set1_pd (c3), two = _mm_set1_pd (2.0);
    const __m128d g0 = _mm_set1_pd (m0), g1 = _mm_set1_pd (m1), g2 = _mm_set1_pd (m2);
    for (int p = 0; p < pairs; ++p)
    {
        __m128d a = _mm_load_pd (s1 + 2 * p), b = _mm_load_pd (s2 + 2 * p);
        double* f = frames + 2 * p;
        for (int i = 0; i < n; ++i, f += kLanes)
        {
            const __m128d x = _mm_loadu_pd (f), v3 = _mm_sub_pd (x, b);
            const __m128d v1 = _mm_add_pd (_mm_mul_pd (k1, a), _mm_mul_pd (k2, v3));
            const __m128d v2 = _mm_add_pd (_mm_add_pd (b, _mm_mul_pd (k2, a)), _mm_mul_pd (k3, v3));
            a = _mm_sub_pd (_mm_mul_pd (two, v1), a);
            b = _mm_sub_pd (_mm_mul_pd (two, v2), b);
            _mm_storeu_pd (f, _mm_add_pd (_mm_add_pd (_mm_mul_pd (g0, x), _mm_mul_pd (g1, v1)), _mm_mul_pd (g2, v2)));
        }
        _mm_store_pd (s1 + 2 * p, a);
        _mm_store_pd (s2 + 2 * p, b);
    }
}

//==================================================================================================
void OctaveLevels::prepare (double sampleRate) noexcept
{
    count = 0;
    for (int k = 0; k < kOctaves; ++k)
    {
        const double f = centre (k);
        if (f > 0.42 * sampleRate)
            break;
        const auto c = design::bandPassMatched (f, std::numbers::sqrt2 * kTwoStages, sampleRate);
        for (auto& s : filters[(std::size_t) k])
            s.set (c);
        smoothing[(std::size_t) k] = std::exp (-1.0 / (std::clamp (2.0 / f, 0.002, 0.040) * sampleRate));
        ++count;
    }
    rise = std::exp (-1.0 / (0.001 * sampleRate));
    wholeSmoothing = std::exp (-1.0 / (0.005 * sampleRate));
    tickSeconds = DynamicBands::kInterval / sampleRate;
    fall = 1.5 * tickSeconds; // the memory of the loudest falls 1.5 dB a second: ten seconds of pause, with their noise, are a pause
    reset();
}

void OctaveLevels::reset() noexcept
{
    for (auto& octave : filters)
        for (auto& s : octave)
            s.clear();
    for (auto& p : power)
        p.fill (0.0);
    for (auto& l : level)
        l.fill (-120.0);
    whole.fill (0.0);
    loudest.fill (-120.0);
    loudestWhole.fill (-120.0);
    onset.fill (0.0);
    awake.fill (false);
    on.fill (false);
}

void OctaveLevels::process (const double* frames, int n) noexcept
{
    double x[DynamicBands::kInterval * kLanes];
    for (int s = 0; s < n; ++s)
    {
        const double* f = frames + s * kLanes;
        const double e0 = f[0] * f[0] + f[1] * f[1], e1 = f[2] * f[2] + f[3] * f[3];
        whole[0] = e0 + wholeSmoothing * (whole[0] - e0);
        whole[1] = e1 + wholeSmoothing * (whole[1] - e1);
    }
    for (int k = 0; k < count; ++k)
    {
        const auto i = (std::size_t) k;
        std::copy (frames, frames + n * kLanes, x);
        filters[i][0].run (x, 2, n);
        filters[i][1].run (x, 2, n);
        const double a = smoothing[i];
        double p0 = power[i][0], p1 = power[i][1];
        for (int s = 0; s < n; ++s)
        {
            const double* f = x + s * kLanes;
            const double e0 = f[0] * f[0] + f[1] * f[1], e1 = f[2] * f[2] + f[3] * f[3];
            p0 = e0 + (e0 > p0 ? rise : a) * (p0 - e0);
            p1 = e1 + (e1 > p1 ? rise : a) * (p1 - e1);
        }
        power[i][0] = p0;
        power[i][1] = p1;
    }
}

void OctaveLevels::tick() noexcept
{
    std::array<double, 3> top { -120.0, -120.0, -120.0 };
    for (int k = 0; k < count; ++k)
    {
        auto& l = level[(std::size_t) k];
        const auto& p = power[(std::size_t) k];
        l = { fastPowerDb (std::max (p[0], 1.0e-12)), fastPowerDb (std::max (p[1], 1.0e-12)), fastPowerDb (std::max (0.5 * (p[0] + p[1]), 1.0e-12)) };
        for (std::size_t j = 0; j < 3; ++j)
            top[j] = std::max (top[j], l[j]);
    }
    const double now[3] { fastPowerDb (std::max (whole[0], 1.0e-12)), fastPowerDb (std::max (whole[1], 1.0e-12)), fastPowerDb (std::max (0.5 * (whole[0] + whole[1]), 1.0e-12)) };
    for (std::size_t j = 0; j < 3; ++j)
    {
        loudest[j] = std::max (top[j], loudest[j] - fall);
        awake[j] = top[j] > -85.0 && top[j] > loudest[j] - 35.0;
        loudestWhole[j] = std::max (now[j], loudestWhole[j] - fall);
        on[j] = now[j] > -85.0 && now[j] > loudestWhole[j] - 20.0;
        onset[j] = on[j] ? std::min (onset[j] + tickSeconds, 10.0) : 0.0;
    }
}

bool OctaveLevels::around (StereoMode part, double lowHz, double highHz, double& levelDb) const noexcept
{
    const auto lane = (std::size_t) laneOf (part);
    double sum = 0.0;
    int n = 0;
    for (int k = 0; k < count; ++k)
        // Not the octaves far below the band either: they take their time to rise, and say little about it.
        if (const double f = centre (k); (f <= 0.5 * lowHz && f >= lowHz / 12.0) || f >= 2.0 * highHz)
        {
            sum += std::max (level[(std::size_t) k][lane], -90.0);
            ++n;
        }
    levelDb = n > 0 ? sum / n : 0.0;
    return n > 0;
}

//==================================================================================================
void DynamicBands::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    aSmooth = tickCoefficient (kSmoothingSeconds, fs);
    bands.resize ((std::size_t) kNumBands); // on the heap: the tables are large
    for (auto& o : octaves)
        o.prepare (fs);
    reset();
}

void DynamicBands::reset() noexcept
{
    for (auto& b : bands)
        b = Band {};
    for (auto& o : octaves)
        o.reset();
    octavesUsed.fill (false);
    usesInput[0] = usesInput[1] = false;
    numAwake = 0;
}

void DynamicBands::setTiming (Band& b) noexcept
{
    const double f = std::exp (b.logF), q = std::exp (b.logQ);
    const double filter = b.now.shape == BandShape::Bell ? 0.5 * q / (kPi * f) : 0.25 / (kPi * f); // the filter itself is not faster
    double ahead_ = 0.0;
    if (b.now.autoTime)
    {
        const auto t = dynamics::automaticTimes (f, b.now.speed);
        ahead_ = std::max (t.attack, filter);
        b.attack = tickCoefficient (ahead_, fs);
        b.release = tickCoefficient (t.release, fs);
        b.slowAttack = tickCoefficient (t.slowAttack, fs);
        b.slowRelease = tickCoefficient (t.slowRelease, fs);
    }
    else
    {
        ahead_ = std::max (1.0e-3 * b.now.attackMs, filter);
        b.attack = tickCoefficient (ahead_, fs);
        b.release = tickCoefficient (std::max (1.0e-3 * b.now.releaseMs, 2.0 * ahead_), fs);
        b.slowAttack = 1.0; // the second follower stays at rest
        b.slowRelease = 0.0;
    }
    // Look ahead by most of the attack and by what the detector itself needs: the splitter about 0.3 periods, the filters
    // their ring-up, the control rate a tick and a half.
    const double heard = std::sqrt (b.regionLow * b.regionHigh), width = std::max (b.regionHigh - b.regionLow, 1.0);
    const int wanted = (int) std::lround (fs * (1.6 * ahead_ + 0.3 / heard + 0.4 / width) + 1.5 * kInterval);
    b.delay = ahead - std::min (ahead, wanted);
}

void DynamicBands::designDetector (Band& b) noexcept
{
    const double f = std::min (std::exp (b.logF), 0.45 * fs), q = std::clamp (std::exp (b.logQ), 0.5, 20.0), top = 0.45 * fs;
    b.flanked = false;
    b.detectorGain = 1.0;
    double seconds = 0.010, ringing = 0.0; // of the level; how long the filters take to forget how they started
    double at = 0.0, through = 1.0;        // power of the sections at one angular frequency
    auto design4 = [&] (DetectorSection* s, bool high, double hz) {
        for (int k = 0; k < 2; ++k)
        {
            const double bq = design::butterworthSectionQ (4, k);
            const auto c = high ? design::highPass (hz, bq, fs) : design::lowPass (hz, bq, fs);
            s[k].set (c);
            through *= std::norm (c.response (at));
        }
    };
    if (b.now.freeDetection)
    {
        const double lo = std::clamp (std::exp (b.logLow), 10.0, 0.9 * top), hi = std::clamp (std::exp (b.logHigh), lo * 1.06, top);
        at = kTwoPi * std::sqrt (lo * hi) / fs;
        design4 (b.main.data(), true, lo);
        design4 (b.main.data() + 2, false, hi);
        b.numMain = 4;
        b.regionLow = lo;
        b.regionHigh = hi;
        b.detectorGain = 1.0 / std::max (through, 1.0e-6); // 0 dB in the middle, however narrow and however high
        seconds = std::clamp (1.5 / (hi - lo), 0.0003, 0.060);
        ringing = 2.0 / lo + 2.0 / (hi - lo);
    }
    else
        switch (b.now.shape)
        {
            case BandShape::Bell:
            {
                b.flanked = b.now.detection == BandDetection::Relative;
                const double dq = b.flanked ? 2.0 * q : q, h = 0.5 / q;
                const auto c = design::bandPassMatched (f, kTwoStages * dq, fs);
                b.main[0].set (c);
                b.main[1].set (c);
                b.numMain = 2;
                b.regionLow = f * (std::sqrt (1.0 + h * h) - h);
                b.regionHigh = f * (std::sqrt (1.0 + h * h) + h);
                seconds = std::clamp (1.5 * dq / f, 0.0003, 0.060);
                ringing = 4.0 * dq / f;
                if (b.flanked)
                {
                    const double bandwidth = 2.0 * std::asinh (0.5 / q) / std::numbers::ln2; // -3 dB width in octaves
                    const double spacing = std::exp2 (std::max (1.0, 2.0 * bandwidth));
                    b.neighbourCorrection = 10.0 * std::log10 (pinkPower (kTwoStages * q) / pinkPower (kTwoStages * dq));
                    // A neighbour counts as long as its place is one where there is sound, the same at every sample rate; within half
                    // an octave of these ends it gives way to the other one.
                    constexpr double lowest = 30.0, highest = 16000.0;
                    const double under = f / spacing, over = f * spacing;
                    b.lowShare = std::clamp (2.0 * std::log2 (under / lowest), 0.0, 1.0);
                    b.highShare = std::clamp (2.0 * std::log2 (highest / over), 0.0, 1.0);
                    const double missing = 0.5 * std::max (0.0, 1.0 - b.lowShare - b.highShare); // wider than everything there is: both, at the ends
                    b.lowShare += missing;
                    b.highShare += missing;
                    const double both = b.lowShare + b.highShare;
                    b.lowShare /= both;
                    b.highShare /= both;
                    const auto below = design::bandPassMatched (std::max (under, lowest), kTwoStages * q, fs);
                    const auto above = design::bandPassMatched (std::min ({ over, highest, top }), kTwoStages * q, fs);
                    ringing = 4.0 * q / std::max (under, lowest);
                    for (std::size_t k = 0; k < 2; ++k)
                    {
                        b.low[k].set (below);
                        b.high[k].set (above);
                    }
                    seconds = std::clamp (4.0 * dq / f, 0.002, 0.250); // three levels are compared: steadier ones
                }
                break;
            }
            case BandShape::LowShelf:
                design4 (b.main.data(), false, f);
                b.numMain = 2;
                b.regionLow = 10.0;
                b.regionHigh = f;
                seconds = std::clamp (1.5 / f, 0.002, 0.040);
                ringing = 2.0 / f;
                break;
            case BandShape::HighShelf:
                design4 (b.main.data(), true, f);
                b.numMain = 2;
                b.regionLow = f;
                b.regionHigh = std::max (f, 20000.0);
                seconds = std::clamp (1.5 / f, 0.001, 0.040);
                ringing = 2.0 / f;
                break;
            default: // tilts listen to everything
                b.numMain = 0;
                b.regionLow = 10.0;
                b.regionHigh = 20000.0;
                break;
        }
    b.smoothing = std::exp (-1.0 / (seconds * fs));
    b.settled = (int) std::ceil (std::clamp (ringing + 4.0 * seconds, 0.010, 0.200) * fs / kInterval);
}

void DynamicBands::restartDetector (Band& b) noexcept
{
    for (auto& s : b.main)
        s.clear();
    for (auto* pair : { &b.low, &b.high })
        for (auto& s : *pair)
            s.clear();
    b.envelope = b.envelopeLow = b.envelopeHigh = 0.0;
    b.expectation.reset();
    designDetector (b);
    b.settling = b.settled;
}

void DynamicBands::wake (Band& b) noexcept
{
    b.now = b.next;
    b.range = b.nextRange;
    b.logF = std::log (b.now.frequency);
    b.logQ = std::log (b.now.q);
    b.logLow = std::log (b.now.detectLowHz);
    b.logHigh = std::log (b.now.detectHighHz);
    b.quick = b.lasting = b.gain = 0.0;
    b.level = b.thresholdNow = -120.0;
    b.sections = bandSectionCount (b.now.shape, b.now.slope);
    b.live = b.ramping = false;
    b.arrived = true;
    b.aimedAt = 0.0;
    b.state.fill ({});
    b.span = spanOf (b.range);
    b.filled.fill (false);
    b.awake = true;
    restartDetector (b);
    setTiming (b);
    b.settling = b.settled + ticksOf (b.delay); // what it reads may start with that much of nothing
}

void DynamicBands::distrust (int emptySamples) noexcept
{
    for (auto& b : bands)
        if (b.awake)
            b.settling = std::max (b.settling, b.settled + ticksOf (b.delay + emptySamples));
}

void DynamicBands::configure (const std::array<BandSettings, kNumBands>& settings, double scale, int lookAhead) noexcept
{
    const bool moved = lookAhead != ahead;
    ahead = lookAhead;
    numAwake = 0;
    usesInput[0] = usesInput[1] = false;
    std::array<bool, 4> wantOctaves {};
    for (int k = 0; k < kNumBands; ++k)
    {
        auto& b = bands[(std::size_t) k];
        const auto& s = settings[(std::size_t) k];
        const bool mine = s.dynamic() && ! s.classic && s.spectral == BandSpectral::Off;
        const double range = mine ? std::clamp (s.rangeDb * scale, -kMaxBandGainDb, kMaxBandGainDb) : 0.0;
        b.wanted = range != 0.0;
        if (! b.wanted && b.awake && b.gain == 0.0)
        {
            b.awake = b.live = false; // it has come to rest
            b.level = -120.0;
        }
        if (b.wanted)
        {
            b.next = s;
            b.nextRange = range;
            // A band becomes another one (shape, slope, placement, input) at rest, and here: what it needs is asked for below.
            if (! b.awake || (b.gain == 0.0 && ! sameStructure (b.now, s)))
                wake (b);
            else if (sameStructure (b.now, s))
            {
                const bool timing = b.now.attackMs != s.attackMs || b.now.releaseMs != s.releaseMs || b.now.autoTime != s.autoTime || b.now.speed != s.speed;
                const bool detector = ! sameDetector (b.now, s);
                b.now = s;
                if (detector)
                {
                    b.logLow = std::log (s.detectLowHz);
                    b.logHigh = std::log (s.detectHighHz);
                    restartDetector (b);
                }
                if (timing || detector || moved)
                    setTiming (b);
            }
            else if (moved)
                setTiming (b);
        }
        if (! b.awake)
            continue;
        ++numAwake;
        const int source = b.now.sidechain ? 1 : 0;
        usesInput[source] = true;
        const bool automatic = b.now.detection == BandDetection::Auto || (b.now.detection == BandDetection::Relative && ! b.flanked);
        if (automatic)
            wantOctaves[(std::size_t) (2 * source + (b.now.placement == StereoMode::Mid || b.now.placement == StereoMode::Side ? 1 : 0))] = true;
    }
    for (std::size_t i = 0; i < octaves.size(); ++i)
    {
        if (wantOctaves[i] && ! octavesUsed[i])
            octaves[i].reset();
        octavesUsed[i] = wantOctaves[i];
    }
}

const std::array<DynamicBands::Coefficients, kMaxBandSections>& DynamicBands::tableEntry (Band& b, int index) noexcept
{
    auto& entry = b.table[(std::size_t) index];
    if (b.filled[(std::size_t) index])
        return entry;
    b.filled[(std::size_t) index] = true;
    // 0 dB is the identity with the frequencies of the first step, so the interpolation leaves it smoothly.
    designAt (b, b.span * std::max (index, 1) / kTableSteps, entry);
    if (index == 0)
        for (auto& e : entry)
        {
            e.c[3] = 1.0;
            e.c[4] = e.c[5] = 0.0;
        }
    return entry;
}

void DynamicBands::designAt (const Band& b, double gainDb, std::array<Coefficients, kMaxBandSections>& out) const noexcept
{
    BandSettings s = b.now;
    s.frequency = std::exp (b.logF);
    BandDesign d;
    designBand (s, gainDb, std::exp (b.logQ), fs, d);
    for (int i = 0; i < b.sections; ++i)
    {
        const auto k = SvfCoefficients::fromBiquad (i < d.count ? d.digital[(std::size_t) i] : BiquadCoefficients::identity());
        auto& e = out[(std::size_t) i];
        e.c[0] = k.c1;
        e.c[1] = k.c2;
        e.c[2] = k.c3;
        e.c[3] = k.m0;
        e.c[4] = k.m1;
        e.c[5] = k.m2;
    }
}

void DynamicBands::aim (Band& b) noexcept
{
    const double position = b.span != 0.0 ? std::clamp (b.gain / b.span, 0.0, 1.0) * kTableSteps : 0.0;
    const int i = std::min ((int) position, kTableSteps - 1);
    const double t = position - i;
    const auto& lo = tableEntry (b, i);
    const auto& hi = tableEntry (b, i + 1);
    // Neighbouring gains can get quite different sections (shelves and tilts, near the top and near 0 dB): between them only the
    // design of the gain itself is what the graph draws.
    bool far = i == 0 && b.now.shape != BandShape::Bell;
    for (int s = 0; s < b.sections; ++s)
    {
        const auto& from = lo[(std::size_t) s].c;
        const auto& to = hi[(std::size_t) s].c;
        for (int c = 0; c < 3; ++c)
            far = far || std::abs (to[c] - from[c]) > 0.004;
        far = far || std::abs (to[1] - from[1]) > 0.006 * std::max (from[1], to[1]); // low sections have small coefficients: by their share
    }
    std::array<Coefficients, kMaxBandSections> wanted;
    if (b.gain == 0.0 && b.live)
        for (int s = 0; s < b.sections; ++s) // back at rest: the identity, whose frequencies do not matter, so they stay
            for (int c = 0; c < 6; ++c)
                wanted[(std::size_t) s].c[c] = c < 3 ? b.cur[(std::size_t) s].c[c] : (c == 3 ? 1.0 : 0.0);
    else if (far && t > 0.0)
        designAt (b, b.gain, wanted);
    else
        for (int s = 0; s < b.sections; ++s)
            for (int c = 0; c < 6; ++c)
                wanted[(std::size_t) s].c[c] = lo[(std::size_t) s].c[c] + t * (hi[(std::size_t) s].c[c] - lo[(std::size_t) s].c[c]);
    // Two designs of nearly the same response can be made of quite different sections (the fit changes its mind at one gain): from
    // one to the other in some ticks, not in one, which would click. A gain that moves fast may move its coefficients as fast.
    double part = 1.0;
    if (b.live)
    {
        const double farthest = kFarthestStep * (1.0 + std::abs (position - b.aimedAt));
        for (int s = 0; s < b.sections; ++s)
            for (int c = 0; c < 3; ++c)
                part = std::min (part, farthest / std::max (1.0e-9, std::abs (wanted[(std::size_t) s].c[c] - b.cur[(std::size_t) s].c[c])));
    }
    b.arrived = part >= 1.0;
    b.aimedAt = position;
    for (int s = 0; s < b.sections; ++s)
        for (int c = 0; c < 6; ++c)
        {
            const auto k = (std::size_t) s;
            if (! b.live)
                b.cur[k].c[c] = c < 3 ? wanted[k].c[c] : (c == 3 ? 1.0 : 0.0); // starts as the identity at the right frequency
            b.target[k].c[c] = b.arrived ? wanted[k].c[c] : b.cur[k].c[c] + part * (wanted[k].c[c] - b.cur[k].c[c]);
            b.step[k].c[c] = (b.target[k].c[c] - b.cur[k].c[c]) / kInterval;
        }
    b.ramping = b.live = true;
    b.rampAt = 0;
}

void DynamicBands::tick() noexcept
{
    for (std::size_t i = 0; i < octaves.size(); ++i)
        if (octavesUsed[i])
            octaves[i].tick();
    const double tickSeconds = kInterval / fs;
    for (auto& b : bands)
    {
        if (! b.awake)
            continue;
        if (b.ramping)
        {
            b.cur = b.target; // land exactly
            b.ramping = false;
        }
        const bool leaving = ! b.wanted || ! sameStructure (b.now, b.next);

        // Frequency, Q, range and the free region follow the hand.
        bool moving = false;
        auto glide = [this, &moving] (double& value, double wanted) {
            if (value == wanted)
                return;
            value = wanted + aSmooth * (value - wanted);
            if (std::abs (value - wanted) < 1.0e-6)
                value = wanted;
            moving = true;
        };
        glide (b.logF, std::log (b.now.frequency));
        glide (b.logQ, std::log (b.now.q));
        bool filterMoves = moving;
        glide (b.logLow, std::log (b.now.detectLowHz));
        glide (b.logHigh, std::log (b.now.detectHighHz));
        if (moving)
        {
            const double low = b.regionLow, high = b.regionHigh;
            designDetector (b);
            setTiming (b);
            if (low != b.regionLow || high != b.regionHigh)
                b.expectation.doubt (0.3); // what is usual is another thing here
        }
        if (! leaving)
            glide (b.range, b.nextRange);
        if (const double span = spanOf (b.range); filterMoves || span != b.span)
        {
            b.span = span;
            b.filled.fill (false);
        }

        // The level, and the level above which the band acts.
        const double level = fastPowerDb (std::max (b.detectorGain * b.envelope, 1.0e-20));
        double threshold = b.now.thresholdDb;
        if (b.flanked)
            threshold = fastPowerDb (std::max (b.lowShare * b.envelopeLow + b.highShare * b.envelopeHigh, 1.0e-20)) - b.neighbourCorrection + std::clamp (threshold, -24.0, 24.0);
        else if (b.now.detection != BandDetection::Fixed)
        {
            const auto& rest = octaves[(std::size_t) ((b.now.sidechain ? 2 : 0) + (b.now.placement == StereoMode::Mid || b.now.placement == StereoMode::Side ? 1 : 0))];
            double z = 0.0;
            const bool known = rest.around (b.now.placement, b.regionLow, b.regionHigh, z);
            if (level > dynamics::kSilenceDb && rest.active (b.now.placement) && b.settling == 0)
                b.expectation.learn (level, z, known, tickSeconds);
            const double margin = b.now.detection == BandDetection::Auto ? b.expectation.margin() + b.now.offsetDb : std::clamp (threshold, -24.0, 24.0);
            // After a pause the lower octaves are the last to be there: for 40 ms, and then less and less, a band is not expected to
            // be softer than it usually is.
            const double usual = b.expectation.usual() - 400.0 * std::max (0.0, rest.sinceOnset (b.now.placement) - 0.040);
            threshold = b.expectation.ready() ? std::max (b.expectation.expected (z), usual) + margin : 200.0;
        }
        b.level = std::max (level, -120.0);
        b.thresholdNow = threshold > 100.0 ? -120.0 : threshold;

        // The size of the change it asks for, through the two followers.
        const double size = std::abs (b.range), before = b.gain;
        const bool holds = b.settling > 0 && ! leaving; // not to be believed yet: the band stays as it is
        b.settling = std::max (0, b.settling - 1);
        const double wanted = leaving || holds || level <= dynamics::kSilenceDb ? 0.0 : dynamics::change (level - threshold, size, b.now.steepness);
        if (leaving)
        {
            const double a = tickCoefficient (kRestSeconds, fs);
            b.quick *= a;
            b.lasting *= a;
        }
        else
        {
            b.quick = std::min (b.quick, size);
            b.lasting = std::min (b.lasting, size);
            if (! holds)
            {
                b.quick = dynamics::follow (b.quick, wanted, b.attack, b.release);
                b.lasting = dynamics::follow (b.lasting, wanted, b.slowAttack, b.slowRelease);
            }
        }
        double g = std::max (b.quick, b.lasting);
        if (wanted == 0.0 && ! holds && g < 2.0e-3)
            g = b.quick = b.lasting = 0.0; // lands exactly: a released band is an exact pass-through again
        b.gain = b.range < 0.0 ? -g : g;

        if (b.gain == 0.0 && before == 0.0 && b.arrived)
        {
            if (b.live)
            {
                b.live = false;
                b.state.fill ({});
            }
        }
        else if (b.gain != before || filterMoves || ! b.live || ! b.arrived)
            aim (b);
    }
}

void DynamicBands::detect (Band& b, const AnalyticInput& input, bool stereo, int n) noexcept
{
    double frames[kInterval * kLanes];
    input.read (frames, b.delay, n);
    const auto place = stereo ? b.now.placement : StereoMode::Left;
    int pairs = 1;
    double share = 1.0;
    switch (place)
    {
        case StereoMode::Stereo:
            pairs = 2;
            share = 0.5; // the mean power of both channels
            break;
        case StereoMode::Mid: toMidSide (frames, n); break;
        case StereoMode::Side:
            toMidSide (frames, n);
            [[fallthrough]];
        case StereoMode::Right:
            for (int i = 0; i < n; ++i)
            {
                frames[i * kLanes] = frames[i * kLanes + 2];
                frames[i * kLanes + 1] = frames[i * kLanes + 3];
            }
            break;
        case StereoMode::Left:
        case StereoMode::Count: break;
    }
    auto measure = [&] (DetectorSection* sections, int count, double* x, double& envelope) {
        for (int k = 0; k < count; ++k)
            sections[k].run (x, pairs, n);
        double e = envelope;
        const double a = b.smoothing;
        for (int i = 0; i < n; ++i)
        {
            const double* f = x + i * kLanes;
            const double p = share * (pairs == 2 ? f[0] * f[0] + f[1] * f[1] + (f[2] * f[2] + f[3] * f[3]) : f[0] * f[0] + f[1] * f[1]);
            e = p + a * (e - p);
        }
        envelope = e;
    };
    if (b.flanked)
    {
        double other[kInterval * kLanes];
        std::copy (frames, frames + n * kLanes, other);
        measure (b.low.data(), 2, other, b.envelopeLow);
        std::copy (frames, frames + n * kLanes, other);
        measure (b.high.data(), 2, other, b.envelopeHigh);
    }
    measure (b.main.data(), b.numMain, frames, b.envelope);
}

void DynamicBands::runLane (Band& b, int lane, double* x, int n) noexcept
{
    for (int s = 0; s < b.sections; ++s)
    {
        const auto k = (std::size_t) s;
        double c[6];
        std::copy (b.cur[k].c, b.cur[k].c + 6, c);
        double s1 = b.state[k].s1[lane], s2 = b.state[k].s2[lane];
        if (b.ramping)
        {
            // Position times step, not a running sum: the same bits however the host cuts its blocks.
            const double* from = b.cur[k].c;
            const double* d = b.step[k].c;
            for (int i = 0; i < n; ++i)
            {
                const double at = (double) (b.rampAt + i + 1);
                for (int j = 0; j < 6; ++j)
                    c[j] = from[j] + at * d[j];
                x[i] = svfStep (c, s1, s2, x[i]);
            }
        }
        else
            for (int i = 0; i < n; ++i)
                x[i] = svfStep (c, s1, s2, x[i]);
        b.state[k].s1[lane] = s1;
        b.state[k].s2[lane] = s2;
    }
}

void DynamicBands::process (const AnalyticInput& input, const AnalyticInput& sidechain, double* const* audio, int channels, int n) noexcept
{
    for (std::size_t i = 0; i < octaves.size(); ++i)
        if (octavesUsed[i])
        {
            double frames[kInterval * kLanes];
            (i >= 2 ? sidechain : input).read (frames, 0, n);
            if (i % 2 == 1)
                toMidSide (frames, n);
            octaves[i].process (frames, n);
        }
    for (auto& b : bands)
    {
        if (! b.awake)
            continue;
        detect (b, b.now.sidechain ? sidechain : input, channels > 1, n);
        if (! b.live)
            continue;
        const auto place = channels > 1 ? b.now.placement : StereoMode::Left;
        switch (place)
        {
            case StereoMode::Stereo:
                runLane (b, 0, audio[0], n);
                runLane (b, 1, audio[1], n);
                break;
            case StereoMode::Mid:
            case StereoMode::Side:
            {
                double mid[kInterval], side[kInterval];
                for (int i = 0; i < n; ++i)
                {
                    mid[i] = 0.5 * (audio[0][i] + audio[1][i]);
                    side[i] = 0.5 * (audio[0][i] - audio[1][i]);
                }
                runLane (b, 0, place == StereoMode::Mid ? mid : side, n);
                for (int i = 0; i < n; ++i)
                {
                    audio[0][i] = mid[i] + side[i];
                    audio[1][i] = mid[i] - side[i];
                }
                break;
            }
            case StereoMode::Right: runLane (b, 1, audio[1], n); break;
            case StereoMode::Left:
            case StereoMode::Count: runLane (b, 0, audio[0], n); break;
        }
        b.rampAt += n;
    }
}

void DynamicBands::processSolo (int band, SoloState& solo, double* const* audio, int lanes, int n) const noexcept
{
    const auto& b = bands[(std::size_t) band];
    if (! b.live)
    {
        solo = {};
        return;
    }
    for (int lane = 0; lane < lanes; ++lane)
        for (int s = 0; s < b.sections; ++s)
        {
            const auto k = (std::size_t) s;
            const double* from = b.cur[k].c;
            const double* d = b.step[k].c;
            double c[6];
            double& s1 = solo.s[k][(std::size_t) (2 * lane)];
            double& s2 = solo.s[k][(std::size_t) (2 * lane + 1)];
            for (int i = 0; i < n; ++i)
            {
                const double at = b.ramping ? (double) (b.rampAt + i + 1) : 0.0;
                for (int j = 0; j < 6; ++j)
                    c[j] = from[j] + at * d[j];
                audio[lane][i] = svfStep (c, s1, s2, audio[lane][i]);
            }
        }
}

} // namespace zygote::eq::dsp
