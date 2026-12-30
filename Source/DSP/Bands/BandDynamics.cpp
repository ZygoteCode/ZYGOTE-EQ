#include "DSP/Bands/BandDynamics.h"

#include "DSP/Filters/BiquadDesign.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kSmoothingSeconds = 0.020;
    constexpr double kSlowSeconds = 3.0;
    constexpr double kRestSeconds = 0.006; // back to rest before a structural change
    constexpr double kFullScaleSine = 2.0; // mean square of a full-scale sine is 1/2: reads 0 dB

    /** Power of a constant-Q band-pass on pink noise (relative): 2 atan (sqrt (4 Q^2 - 1)) / sqrt (4 Q^2 - 1). */
    double pinkPower (double q) noexcept
    {
        const double a2 = 4.0 * q * q - 1.0;
        if (a2 <= 1.0e-12)
            return 2.0;
        const double a = std::sqrt (a2);
        return 2.0 * std::atan (a) / a;
    }

    double tickCoefficient (double seconds, double fs) noexcept
    {
        return std::exp (-(double) BandDynamics::kInterval / (std::max (seconds, 1.0e-6) * fs));
    }

    bool sameStructure (const BandSettings& a, const BandSettings& b) noexcept
    {
        return a.shape == b.shape && effectiveSlope (a.shape, a.slope) == effectiveSlope (b.shape, b.slope) && a.placement == b.placement
               && a.sidechain == b.sidechain && a.detection == b.detection;
    }

    /** One SVF step with the coefficients c (order of BandDynamics::Coefficients). */
    inline double svfStep (const double* c, double& s1, double& s2, double x) noexcept
    {
        const double v3 = x - s2;
        const double v1 = c[0] * s1 + c[1] * v3;
        const double v2 = s2 + c[1] * s1 + c[2] * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return c[3] * x + c[4] * v1 + c[5] * v2;
    }
} // namespace

void BandDynamics::prepare (double sampleRate) noexcept
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    aSmooth = tickCoefficient (kSmoothingSeconds, fs);
    aSlow = std::exp (-1.0 / (kSlowSeconds * fs));
    reset();
}

void BandDynamics::reset() noexcept
{
    for (auto& b : bands)
        b = Band {};
    numAwake = 0;
}

void BandDynamics::setTiming (Band& b) noexcept
{
    const double f = std::exp (b.logF), q = std::exp (b.logQ);
    const double attack = std::max (b.now.attackMs * 1.0e-3, b.now.shape == BandShape::Bell ? q / (kPi * f) : 1.0 / (kTwoPi * f));
    b.aAttack = tickCoefficient (attack, fs);
    b.aRelease = tickCoefficient (std::max (b.now.releaseMs * 1.0e-3, 2.0 * attack), fs);
}

void BandDynamics::designDetector (Band& b) noexcept
{
    const double f = std::min (std::exp (b.logF), 0.45 * fs), q = std::clamp (std::exp (b.logQ), 0.5, 20.0);
    auto set = [] (std::array<Svf, 2>& pair, const BiquadCoefficients& c) {
        const auto k = SvfCoefficients::fromBiquad (c);
        pair[0].setCoefficients (k);
        pair[1].setCoefficients (k);
    };
    b.filtered = true;
    b.flanked = b.now.shape == BandShape::Bell && b.now.detection == BandDetection::Relative;
    double seconds = 0.02;
    switch (b.now.shape)
    {
        case BandShape::Bell:
        {
            const double detectorQ = b.flanked ? 2.0 * q : q;
            seconds = std::clamp (8.0 * detectorQ / f, 0.005, 0.5);
            set (b.main, design::bandPassMatched (f, detectorQ, fs));
            if (b.flanked)
            {
                const double bandwidth = 2.0 * std::asinh (0.5 / q) / std::log (2.0); // -3 dB width in octaves
                const double spacing = std::exp2 (std::max (1.0, 2.0 * bandwidth));
                b.focusCorrection = 10.0 * std::log10 (pinkPower (q) / pinkPower (detectorQ));
                set (b.low, design::bandPassMatched (std::max (5.0, f / spacing), q, fs));
                set (b.high, design::bandPassMatched (std::min (f * spacing, 0.45 * fs), q, fs));
            }
            break;
        }
        case BandShape::LowShelf: set (b.main, design::lowPass (f, 0.7071, fs)); seconds = std::clamp (4.0 / f, 0.02, 0.2); break;
        case BandShape::HighShelf: set (b.main, design::highPass (f, 0.7071, fs)); break;
        default: b.filtered = false; break; // tilts listen to everything
    }
    if (b.now.detection == BandDetection::Auto)
        seconds = std::max (seconds, 0.010); // a steady noise must not look like a surge
    b.aEnvelope = std::exp (-1.0 / (seconds * fs));
}

void BandDynamics::wake (Band& b) noexcept
{
    b.now = b.next;
    b.range = b.nextRange;
    b.logF = std::log (b.now.frequency);
    b.logQ = std::log (b.now.q);
    for (auto* pair : { &b.main, &b.low, &b.high })
        for (auto& s : *pair)
            s.reset();
    b.envelope = b.envelopeLow = b.envelopeHigh = b.slow = 0.0;
    b.primed = false;
    b.gain = 0.0;
    b.level = b.thresholdNow = -120.0;
    b.sections = bandSectionCount (b.now.shape, b.now.slope);
    b.live = b.ramping = false;
    b.state.fill ({});
    b.filled.fill (false);
    b.awake = true;
    designDetector (b);
    setTiming (b);
}

void BandDynamics::configure (const std::array<BandSettings, kNumBands>& settings, double scale) noexcept
{
    numAwake = 0;
    for (int k = 0; k < kNumBands; ++k)
    {
        auto& b = bands[(std::size_t) k];
        const auto& s = settings[(std::size_t) k];
        const double range = s.dynamic() && s.classic ? std::clamp (s.rangeDb * scale, -kMaxBandGainDb, kMaxBandGainDb) : 0.0;
        b.wanted = range != 0.0;
        if (b.wanted)
        {
            b.next = s;
            b.nextRange = range;
            if (! b.awake)
                wake (b);
            else if (sameStructure (b.now, s))
            {
                const bool timing = b.now.attackMs != s.attackMs || b.now.releaseMs != s.releaseMs;
                if (range != b.range)
                    b.filled.fill (false); // the table spans the range
                b.now = s;
                b.range = range;
                if (timing)
                    setTiming (b);
            }
        }
        if (b.awake)
            ++numAwake;
    }
}

const std::array<BandDynamics::Coefficients, kMaxBandSections>& BandDynamics::tableEntry (Band& b, int index) noexcept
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

void BandDynamics::aim (Band& b) noexcept
{
    const double position = b.range != 0.0 ? std::clamp (b.gain / b.range, 0.0, 1.0) * kTableSteps : 0.0;
    const int i = std::min ((int) position, kTableSteps - 1);
    const double t = position - i;
    const auto& lo = tableEntry (b, i);
    const auto& hi = tableEntry (b, i + 1);
    for (int s = 0; s < b.sections; ++s)
        for (int c = 0; c < 6; ++c)
        {
            const double v = lo[(std::size_t) s].c[c] + t * (hi[(std::size_t) s].c[c] - lo[(std::size_t) s].c[c]);
            b.target[(std::size_t) s].c[c] = v;
            if (! b.live)
                b.cur[(std::size_t) s].c[c] = c < 3 ? v : (c == 3 ? 1.0 : 0.0); // starts as the identity at the right frequency
            b.step[(std::size_t) s].c[c] = (v - b.cur[(std::size_t) s].c[c]) / kInterval;
        }
    b.ramping = b.live = true;
    b.rampAt = 0;
}

void BandDynamics::tick() noexcept
{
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
                b.awake = false;
                b.live = false;
                b.level = -120.0;
                continue;
            }
        }

        // Frequency and Q follow the point.
        const double lf = std::log (b.now.frequency), lq = std::log (b.now.q);
        const bool moving = b.logF != lf || b.logQ != lq;
        if (moving)
        {
            b.logF = lf + aSmooth * (b.logF - lf);
            b.logQ = lq + aSmooth * (b.logQ - lq);
            if (std::abs (b.logF - lf) < 1.0e-6)
                b.logF = lf;
            if (std::abs (b.logQ - lq) < 1.0e-6)
                b.logQ = lq;
            b.filled.fill (false);
            designDetector (b);
            setTiming (b);
        }

        const double absolute = 10.0 * std::log10 (std::max (kFullScaleSine * b.envelope, 1.0e-20));
        double l = absolute, threshold = b.now.thresholdDb;
        if (b.flanked)
        {
            const double around = kFullScaleSine * 0.5 * (b.envelopeLow + b.envelopeHigh);
            const double aroundDb = 10.0 * std::log10 (std::max (around, 1.0e-20)) - b.focusCorrection;
            l = absolute - aroundDb;
            threshold = std::clamp (threshold, -24.0, 24.0); // below 0: acts unless the band is missing
            b.thresholdNow = aroundDb + threshold;
        }
        else if (b.now.detection == BandDetection::Fixed)
            b.thresholdNow = threshold;
        else
        {
            if (! b.primed && absolute > kSilenceDb)
            {
                b.slow = b.envelope;
                b.primed = true;
            }
            const double recent = 10.0 * std::log10 (std::max (kFullScaleSine * b.slow, 1.0e-20));
            l = absolute - recent;
            threshold = kAutoThresholdDb;
            b.thresholdNow = recent + threshold;
        }
        b.level = std::max (absolute, -120.0);

        const double before = b.gain;
        b.gain = b.range > 0.0 ? std::clamp (b.gain, 0.0, b.range) : std::clamp (b.gain, b.range, 0.0); // the range may have shrunk
        const double wanted = leaving || ! (absolute > kSilenceDb) ? 0.0 : b.range * std::clamp ((l - threshold) / kKneeDb, 0.0, 1.0);
        const double a = leaving ? tickCoefficient (kRestSeconds, fs) : (std::abs (wanted) > std::abs (b.gain) ? b.aAttack : b.aRelease);
        b.gain = wanted + a * (b.gain - wanted);
        if (wanted == 0.0 && std::abs (b.gain) < 2.0e-3)
            b.gain = 0.0; // lands exactly: a released band is an exact pass-through again

        if (b.gain == 0.0 && before == 0.0)
        {
            if (b.live)
            {
                b.live = false;
                b.state.fill ({});
            }
        }
        else if (b.gain != before || moving || ! b.live)
            aim (b);
    }
}

void BandDynamics::detectLane (Band& b, int lane, const double* x, int n, double* power, double* powerLow, double* powerHigh) noexcept
{
    const auto k = (std::size_t) lane;
    for (int i = 0; i < n; ++i)
    {
        const double y = b.filtered ? b.main[k].process (x[i]) : x[i];
        power[i] += y * y;
        if (b.flanked)
        {
            const double lo = b.low[k].process (x[i]), hi = b.high[k].process (x[i]);
            powerLow[i] += lo * lo;
            powerHigh[i] += hi * hi;
        }
    }
}

void BandDynamics::runLane (Band& b, int lane, double* x, int n) noexcept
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

void BandDynamics::runSections (Band& b, double* left, double* right, int n) noexcept
{
    if (left != nullptr)
        runLane (b, 0, left, n);
    if (right != nullptr)
        runLane (b, 1, right, n);
    b.rampAt += n;
}

void BandDynamics::processSolo (int band, SoloState& solo, double* const* audio, int lanes, int n) const noexcept
{
    const auto& b = bands[(std::size_t) band];
    if (! b.live)
        return;
    for (int lane = 0; lane < lanes; ++lane)
        for (int s = 0; s < b.sections; ++s)
        {
            const auto k = (std::size_t) s;
            double c[6];
            double& s1 = solo.s[k][(std::size_t) (2 * lane)];
            double& s2 = solo.s[k][(std::size_t) (2 * lane + 1)];
            for (int i = 0; i < n; ++i)
            {
                const double at = b.ramping ? (double) (b.rampAt + i + 1) : 0.0;
                for (int j = 0; j < 6; ++j)
                    c[j] = b.cur[k].c[j] + at * b.step[k].c[j];
                audio[lane][i] = svfStep (c, s1, s2, audio[lane][i]);
            }
        }
}

void BandDynamics::process (const double* const* detector, const double* const* sidechain, double* const* audio, int channels, int n) noexcept
{
    double mix[2][kInterval], power[kInterval], low[kInterval], high[kInterval];
    for (auto& b : bands)
    {
        if (! b.awake)
            continue;
        const double* const* in = b.now.sidechain ? sidechain : detector;
        const StereoMode place = channels > 1 ? b.now.placement : StereoMode::Left;
        std::fill (power, power + n, 0.0);
        std::fill (low, low + n, 0.0);
        std::fill (high, high + n, 0.0);
        double share = 1.0;
        switch (place)
        {
            case StereoMode::Stereo:
                detectLane (b, 0, in[0], n, power, low, high);
                detectLane (b, 1, in[1], n, power, low, high);
                share = 0.5;
                break;
            case StereoMode::Mid:
            case StereoMode::Side:
            {
                const double sign = place == StereoMode::Mid ? 0.5 : -0.5;
                for (int i = 0; i < n; ++i)
                    mix[0][i] = 0.5 * in[0][i] + sign * in[1][i];
                detectLane (b, 0, mix[0], n, power, low, high);
                break;
            }
            case StereoMode::Right: detectLane (b, 0, in[1], n, power, low, high); break;
            case StereoMode::Left:
            case StereoMode::Count:
            default: detectLane (b, 0, in[0], n, power, low, high); break;
        }
        const double a = b.aEnvelope, g = share;
        double e = b.envelope, el = b.envelopeLow, eh = b.envelopeHigh, slow = b.slow;
        const bool averaging = b.primed && b.now.detection != BandDetection::Fixed && ! b.flanked;
        for (int i = 0; i < n; ++i)
        {
            const double p = g * power[i];
            e = p + a * (e - p);
            if (averaging)
                slow = e + aSlow * (slow - e);
        }
        if (b.flanked)
            for (int i = 0; i < n; ++i)
            {
                el = g * low[i] + a * (el - g * low[i]);
                eh = g * high[i] + a * (eh - g * high[i]);
            }
        b.envelope = e;
        b.envelopeLow = el;
        b.envelopeHigh = eh;
        b.slow = slow;

        if (! b.live)
            continue;
        switch (place)
        {
            case StereoMode::Stereo: runSections (b, audio[0], audio[1], n); break;
            case StereoMode::Mid:
            case StereoMode::Side:
            {
                for (int i = 0; i < n; ++i)
                {
                    mix[0][i] = 0.5 * (audio[0][i] + audio[1][i]);
                    mix[1][i] = 0.5 * (audio[0][i] - audio[1][i]);
                }
                runSections (b, place == StereoMode::Mid ? mix[0] : mix[1], nullptr, n);
                for (int i = 0; i < n; ++i)
                {
                    audio[0][i] = mix[0][i] + mix[1][i];
                    audio[1][i] = mix[0][i] - mix[1][i];
                }
                break;
            }
            case StereoMode::Right: runSections (b, nullptr, audio[1], n); break;
            case StereoMode::Left:
            case StereoMode::Count:
            default: runSections (b, audio[0], nullptr, n); break;
        }
    }
}

} // namespace zygote::eq::dsp
