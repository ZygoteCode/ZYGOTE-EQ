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

    double tickCoefficient (double seconds, double fs) noexcept
    {
        return std::exp (-(double) DynamicBands::kInterval / (std::max (seconds, 1.0e-6) * fs));
    }

    /** Power of pink noise through two equal band-passes of this Q, up to a constant: the integral of (1 + 4 Q^2 sinh^2 x)^-2. */
    double pinkPower (double q) noexcept
    {
        const double s2 = 4.0 * q * q - 1.0; // arctan (s) / s, continued below Q = 1/2
        if (std::abs (s2) < 1.0e-3)
            return 4.0 / 3.0;
        const double ratio = s2 > 0.0 ? std::atan (std::sqrt (s2)) / std::sqrt (s2) : std::atanh (std::sqrt (-s2)) / std::sqrt (-s2);
        return ratio * (1.0 - 1.0 / s2) + 1.0 / s2;
    }

    /** The part of the band structure that the moving filter and its input depend on. */
    bool sameStructure (const BandSettings& a, const BandSettings& b) noexcept
    {
        return a.shape == b.shape && effectiveSlope (a.shape, a.slope) == effectiveSlope (b.shape, b.slope) && a.placement == b.placement && a.sidechain == b.sidechain;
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
    fall = 4.0 * DynamicBands::kInterval / sampleRate; // the memory of the loudest falls 4 dB a second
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
    loudest.fill (-120.0);
    awake.fill (false);
}

void OctaveLevels::process (const double* frames, int n) noexcept
{
    double x[DynamicBands::kInterval * kLanes];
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
            p0 = e0 + a * (p0 - e0);
            p1 = e1 + a * (p1 - e1);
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
    for (std::size_t j = 0; j < 3; ++j)
    {
        loudest[j] = std::max (top[j], loudest[j] - fall);
        awake[j] = top[j] > -85.0 && top[j] > loudest[j] - 35.0;
    }
}

bool OctaveLevels::around (StereoMode part, double lowHz, double highHz, double& levelDb) const noexcept
{
    const auto lane = (std::size_t) laneOf (part);
    double sum = 0.0;
    int n = 0;
    for (int k = 0; k < count; ++k)
        if (const double f = centre (k); f <= 0.5 * lowHz || f >= 2.0 * highHz)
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
    double seconds = 0.010;
    auto design4 = [] (DetectorSection* s, bool high, double hz, double rate) {
        for (int k = 0; k < 2; ++k)
        {
            const double bq = design::butterworthSectionQ (4, k);
            s[k].set (high ? design::highPass (hz, bq, rate) : design::lowPass (hz, bq, rate));
        }
    };
    if (b.now.freeDetection)
    {
        const double lo = std::clamp (std::exp (b.logLow), 10.0, 0.9 * top), hi = std::clamp (std::exp (b.logHigh), lo * 1.06, top);
        design4 (b.main.data(), true, lo, fs);
        design4 (b.main.data() + 2, false, hi, fs);
        b.numMain = 4;
        b.regionLow = lo;
        b.regionHigh = hi;
        double p = 1.0;
        const double r = std::sqrt (lo * hi);
        auto butterworth = [] (double ratio) { return 1.0 / (1.0 + std::pow (ratio, 8.0)); };
        p = butterworth (lo / r) * butterworth (r / hi);
        b.detectorGain = 1.0 / p; // 0 dB in the middle, however narrow
        seconds = std::clamp (1.5 / (hi - lo), 0.0003, 0.060);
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
                if (b.flanked)
                {
                    const double bandwidth = 2.0 * std::asinh (0.5 / q) / std::numbers::ln2; // -3 dB width in octaves
                    const double spacing = std::exp2 (std::max (1.0, 2.0 * bandwidth));
                    b.neighbourCorrection = 10.0 * std::log10 (pinkPower (kTwoStages * q) / pinkPower (kTwoStages * dq));
                    const auto below = design::bandPassMatched (std::max (5.0, f / spacing), kTwoStages * q, fs);
                    const auto above = design::bandPassMatched (std::min (f * spacing, top), kTwoStages * q, fs);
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
                design4 (b.main.data(), false, f, fs);
                b.numMain = 2;
                b.regionLow = 10.0;
                b.regionHigh = f;
                seconds = std::clamp (1.5 / f, 0.002, 0.040);
                break;
            case BandShape::HighShelf:
                design4 (b.main.data(), true, f, fs);
                b.numMain = 2;
                b.regionLow = f;
                b.regionHigh = std::max (f, 20000.0);
                seconds = std::clamp (1.5 / f, 0.001, 0.040);
                break;
            default: // tilts listen to everything
                b.numMain = 0;
                b.regionLow = 10.0;
                b.regionHigh = 20000.0;
                break;
        }
    b.smoothing = std::exp (-1.0 / (seconds * fs));
}

void DynamicBands::wake (Band& b) noexcept
{
    b.now = b.next;
    b.range = b.nextRange;
    b.logF = std::log (b.now.frequency);
    b.logQ = std::log (b.now.q);
    b.logLow = std::log (b.now.detectLowHz);
    b.logHigh = std::log (b.now.detectHighHz);
    for (auto& s : b.main)
        s.clear();
    for (auto* pair : { &b.low, &b.high })
        for (auto& s : *pair)
            s.clear();
    b.envelope = b.envelopeLow = b.envelopeHigh = 0.0;
    b.expectation.reset();
    b.quick = b.lasting = b.gain = 0.0;
    b.level = b.thresholdNow = -120.0;
    b.sections = bandSectionCount (b.now.shape, b.now.slope);
    b.live = b.ramping = false;
    b.state.fill ({});
    b.filled.fill (false);
    b.awake = true;
    designDetector (b);
    setTiming (b);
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
        if (b.wanted)
        {
            b.next = s;
            b.nextRange = range;
            if (! b.awake)
                wake (b);
            else if (sameStructure (b.now, s))
            {
                const bool timing = b.now.attackMs != s.attackMs || b.now.releaseMs != s.releaseMs || b.now.autoTime != s.autoTime || b.now.speed != s.speed;
                const bool detector = ! sameDetector (b.now, s);
                if (range != b.range)
                    b.filled.fill (false); // the table spans the range
                b.now = s;
                b.range = range;
                if (detector)
                {
                    b.logLow = std::log (s.detectLowHz);
                    b.logHigh = std::log (s.detectHighHz);
                    for (auto& section : b.main)
                        section.clear();
                    b.envelope = b.envelopeLow = b.envelopeHigh = 0.0;
                    b.expectation.reset();
                    designDetector (b);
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
    BandSettings s = b.now;
    s.frequency = std::exp (b.logF);
    // 0 dB is the identity with the frequencies of the first step, so the interpolation leaves it smoothly.
    const double g = b.range * std::max (index, 1) / kTableSteps;
    BandDesign d;
    designBand (s, g, std::exp (b.logQ), fs, d);
    for (int i = 0; i < b.sections; ++i)
    {
        const auto k = SvfCoefficients::fromBiquad (i < d.count ? d.digital[(std::size_t) i] : BiquadCoefficients::identity());
        auto& e = entry[(std::size_t) i];
        e.c[0] = k.c1;
        e.c[1] = k.c2;
        e.c[2] = k.c3;
        e.c[3] = index == 0 ? 1.0 : k.m0;
        e.c[4] = index == 0 ? 0.0 : k.m1;
        e.c[5] = index == 0 ? 0.0 : k.m2;
    }
    return entry;
}

void DynamicBands::aim (Band& b) noexcept
{
    const double position = b.range != 0.0 ? std::clamp (b.gain / b.range, 0.0, 1.0) * kTableSteps : 0.0;
    const int i = std::min ((int) position, kTableSteps - 1);
    const double t = position - i;
    const auto& lo = tableEntry (b, i);
    const auto& hi = tableEntry (b, i + 1);
    for (int s = 0; s < b.sections; ++s)
        for (int c = 0; c < 6; ++c)
        {
            const auto k = (std::size_t) s;
            const double v = lo[k].c[c] + t * (hi[k].c[c] - lo[k].c[c]);
            b.target[k].c[c] = v;
            if (! b.live)
                b.cur[k].c[c] = c < 3 ? v : (c == 3 ? 1.0 : 0.0); // starts as the identity at the right frequency
            b.step[k].c[c] = (v - b.cur[k].c[c]) / kInterval;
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
        const bool structural = b.wanted && ! sameStructure (b.now, b.next);
        const bool leaving = ! b.wanted || structural;
        if (leaving && b.gain == 0.0)
        {
            if (structural)
                wake (b);
            else
            {
                b.awake = b.live = false;
                b.level = -120.0;
                continue;
            }
        }

        // Frequency, Q and the free region follow the hand.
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
        const bool filterMoves = moving;
        glide (b.logLow, std::log (b.now.detectLowHz));
        glide (b.logHigh, std::log (b.now.detectHighHz));
        if (moving)
        {
            if (filterMoves)
                b.filled.fill (false);
            designDetector (b);
            setTiming (b);
        }

        // The level, and the level above which the band acts.
        const double level = fastPowerDb (std::max (b.detectorGain * b.envelope, 1.0e-20));
        double threshold = b.now.thresholdDb;
        if (b.flanked)
            threshold = fastPowerDb (std::max (0.5 * (b.envelopeLow + b.envelopeHigh), 1.0e-20)) - b.neighbourCorrection + std::clamp (threshold, -24.0, 24.0);
        else if (b.now.detection != BandDetection::Fixed)
        {
            const auto& rest = octaves[(std::size_t) ((b.now.sidechain ? 2 : 0) + (b.now.placement == StereoMode::Mid || b.now.placement == StereoMode::Side ? 1 : 0))];
            double z = 0.0;
            const bool known = rest.around (b.now.placement, b.regionLow, b.regionHigh, z);
            if (level > dynamics::kSilenceDb && rest.active (b.now.placement))
                b.expectation.learn (level, z, known, tickSeconds);
            const double margin = b.now.detection == BandDetection::Auto ? b.expectation.margin() + b.now.offsetDb : std::clamp (threshold, -24.0, 24.0);
            threshold = b.expectation.ready() ? b.expectation.expected (z) + margin : 200.0;
        }
        b.level = std::max (level, -120.0);
        b.thresholdNow = threshold > 100.0 ? -120.0 : threshold;

        // The size of the change it asks for, through the two followers.
        const double size = std::abs (b.range), before = b.gain;
        const double wanted = leaving || ! (level > dynamics::kSilenceDb) ? 0.0 : dynamics::change (level - threshold, size, b.now.steepness);
        if (leaving)
        {
            const double a = tickCoefficient (kRestSeconds, fs);
            b.quick *= a;
            b.lasting *= a;
        }
        else
        {
            b.quick = dynamics::follow (std::min (b.quick, size), wanted, b.attack, b.release);
            b.lasting = dynamics::follow (std::min (b.lasting, size), wanted, b.slowAttack, b.slowRelease);
        }
        double g = std::max (b.quick, b.lasting);
        if (wanted == 0.0 && g < 2.0e-3)
            g = b.quick = b.lasting = 0.0; // lands exactly: a released band is an exact pass-through again
        b.gain = b.range < 0.0 ? -g : g;

        if (b.gain == 0.0 && before == 0.0)
        {
            if (b.live)
            {
                b.live = false;
                b.state.fill ({});
            }
        }
        else if (b.gain != before || filterMoves || ! b.live)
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
        return;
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
