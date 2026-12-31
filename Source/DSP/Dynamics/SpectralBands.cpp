#include "DSP/Dynamics/SpectralBands.h"

#include "DSP/Dynamics/DynamicBands.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kSmoothingSeconds = 0.020, kRestSeconds = 0.006;
    // Octaves between the half-gain points of a bell: at 1.75 channels the sum of equal neighbours is flat within 1 %
    // (the ripple of bells h apart, in units of their half width, is 2 exp (-2 pi / h)).
    constexpr double kBellWidth = 1.75 / SpectralGrid::kPerOctave;
    constexpr double kAutoMarginDb = 4.0, kFixedTiltDb = -1.5;
    constexpr double kSettlingSeconds = 0.010, kYoungPeriods = 25.0;
    constexpr int kLanes = AnalyticInput::kLanes;

    double widthToQ (double octaves) noexcept { return 0.5 / std::sinh (0.5 * std::numbers::ln2 * octaves); }
    double tickCoefficient (double seconds, double fs) noexcept
    {
        return std::exp (-(double) SpectralBands::kInterval / (std::max (seconds, 1.0e-6) * fs));
    }
    bool sameStructure (const BandSettings& a, const BandSettings& b) noexcept
    {
        return a.placement == b.placement && a.sidechain == b.sidechain;
    }
} // namespace

//==================================================================================================
std::shared_ptr<const SpectralGrid> SpectralGrid::forRate (double rate)
{
    static std::mutex lock;
    static std::map<double, std::weak_ptr<const SpectralGrid>> made;
    const std::lock_guard<std::mutex> guard (lock);
    if (auto g = made[rate].lock())
        return g;
    auto g = std::make_shared<SpectralGrid>();
    g->fs = rate;
    const double q = widthToQ (kBellWidth), top = std::min (20500.0, 0.46 * rate);
    for (int i = 0; i < kMaxChannels; ++i)
    {
        const double f = kLowHz * std::exp2 ((double) i / kPerOctave);
        if (f > top)
            break;
        g->hz[(std::size_t) i] = f;
        ++g->count;
    }
    g->table.resize ((std::size_t) (g->count * kGains));
    for (int i = 0; i < g->count; ++i)
        for (int k = 0; k < kGains; ++k)
        {
            const double gain = k - kMaxGainDb;
            BandSettings s;
            s.shape = BandShape::Bell;
            s.frequency = g->hz[(std::size_t) i];
            BandDesign d;
            // 0 dB: the identity, with the frequency of a small change, so that a bell leaves rest smoothly.
            designBand (s, gain == 0.0 ? 0.25 : gain, q, rate, d);
            const auto c = SvfCoefficients::fromBiquad (d.digital[0]);
            g->table[(std::size_t) (i * kGains + k)] = { c.c1, c.c2, c.c3, gain == 0.0 ? 1.0 : c.m0, gain == 0.0 ? 0.0 : c.m1, gain == 0.0 ? 0.0 : c.m2 };
        }
    // Overlap of the bells, from the analog shape at each gain: |H|^2 = (u + A^2) / (u + 1 / A^2), u = Q^2 (x - 1 / x)^2.
    auto share = [q] (int channels, double gain) {
        const double x = std::exp2 ((double) channels / kPerOctave), u = std::pow (q * (x - 1.0 / x), 2.0), a2 = std::pow (10.0, gain / 20.0);
        return 10.0 * std::log10 ((u + a2) / (u + 1.0 / a2)) / gain;
    };
    for (int r = 0; r < kRows; ++r)
    {
        const double gain = std::max (0.05, 0.5 * r);
        for (int d = -kReach; d <= kReach; ++d)
            g->reach[(std::size_t) r][(std::size_t) (d + kReach)] = (float) share (d, gain);
        g->far[(std::size_t) r] = (float) share (kReach + 1, gain);
    }
    double tail = 0.0;
    for (int d = kReach + 1; d < 200; ++d)
        tail += share (d, 1.0);
    g->fall = (float) (1.0 - share (kReach + 1, 1.0) / tail);
    made[rate] = g;
    return g;
}

SvfCoefficients SpectralGrid::bell (int channel, double gainDb) const noexcept
{
    const double at = std::clamp (gainDb, -kMaxGainDb, kMaxGainDb) + kMaxGainDb;
    const int k = std::min ((int) at, kGains - 2);
    const double t = at - k;
    const auto& lo = table[(std::size_t) (channel * kGains + k)];
    const auto& hi = table[(std::size_t) (channel * kGains + k + 1)];
    SvfCoefficients c;
    c.c1 = lo[0] + t * (hi[0] - lo[0]);
    c.c2 = lo[1] + t * (hi[1] - lo[1]);
    c.c3 = lo[2] + t * (hi[2] - lo[2]);
    c.m0 = lo[3] + t * (hi[3] - lo[3]);
    c.m1 = lo[4] + t * (hi[4] - lo[4]);
    c.m2 = lo[5] + t * (hi[5] - lo[5]);
    return c;
}

std::array<double, 6> SpectralGrid::polynomials (int channel, double gainDb) const noexcept
{
    // The trapezoidal section as s' = A s + b x, y = d x + c s, whatever its coefficients are (interpolated ones too), then
    // as a biquad: y / x = (b0 z^2 + b1 z + b2) / (z^2 + a1 z + a2).
    const auto k = bell (channel, gainDb);
    const double a11 = 2.0 * k.c1 - 1.0, a12 = -2.0 * k.c2, a21 = 2.0 * k.c2, a22 = 1.0 - 2.0 * k.c3, in1 = 2.0 * k.c2, in2 = 2.0 * k.c3;
    const double d = k.m0 + k.m1 * k.c2 + k.m2 * k.c3, out1 = k.m1 * k.c1 + k.m2 * k.c2, out2 = k.m2 * (1.0 - k.c3) - k.m1 * k.c2;
    const double a1 = -(a11 + a22), a2 = a11 * a22 - a12 * a21;
    const double b0 = d, b1 = d * a1 + out1 * in1 + out2 * in2, b2 = d * a2 + out1 * (a12 * in2 - a22 * in1) + out2 * (a21 * in1 - a11 * in2);
    auto squared = [] (double p, double q, double r) -> std::array<double, 3> {
        const double sum = p + q + r;
        return { sum * sum, -4.0 * (p * q + 4.0 * p * r + q * r), 16.0 * p * r };
    };
    const auto n = squared (b0, b1, b2), m = squared (1.0, a1, a2);
    return { n[0], n[1], n[2], m[0], m[1], m[2] };
}

double SpectralGrid::power (int channel, double gainDb, double w) const noexcept
{
    const auto p = polynomials (channel, gainDb);
    const double sine = std::sin (0.5 * w), s2 = sine * sine;
    return (p[0] + s2 * (p[1] + s2 * p[2])) / (p[3] + s2 * (p[4] + s2 * p[5]));
}

//==================================================================================================
void SpectralBands::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    aSmooth = tickCoefficient (kSmoothingSeconds, fs);
    grid = SpectralGrid::forRate (fs);
    bands.resize ((std::size_t) kNumBands);
    parts.resize ((std::size_t) kNumStereoModes);
    for (int i = 0; i < grid->count; ++i)
    {
        const auto k = (std::size_t) i;
        const double f = grid->hz[k], w = kTwoPi * f / fs;
        // Two equal poles: each 1.55 times as wide as the channel, so that together they are a twelfth of an octave wide at -3 dB.
        const double half = 0.5 * f * 2.0 * std::sinh (0.5 * std::numbers::ln2 / SpectralGrid::kPerOctave) / std::sqrt (std::numbers::sqrt2 - 1.0);
        const double r = std::exp (-kTwoPi * half / fs);
        poleRe[k] = (float) (r * std::cos (w));
        poleIm[k] = (float) (r * std::sin (w));
        poleGain[k] = (float) (1.0 - r);
        smoothing[k] = (float) tickCoefficient (std::clamp (40.0 / f, 0.005, 0.250), fs);
    }
    reset();
}

void SpectralBands::reset() noexcept
{
    for (auto& b : bands)
        b = Band {};
    for (auto& b : banks)
        b = Bank {};
    for (auto& l : levels)
    {
        l.used = false;
        for (int c = 0; c < kMaxChannels; ++c)
            l.forget (c);
    }
    for (auto& p : parts)
        p = Part {};
    soloPart = Part {};
    soloReady = -1;
    usesInput[0] = usesInput[1] = false;
    numAwake = 0;
    rampAt = 0;
}

void SpectralBands::shape (Band& b) noexcept
{
    // The share of the range at every channel: the response of the band's own prototype, in dB.
    std::array<AnalogSection, kMaxBandSections> a;
    const double f = std::exp (b.logF), size = 6.0; // the shape hardly depends on the gain
    const int n = analogBand (b.now.shape, b.now.slope, f, std::exp (b.logQ), size, a);
    b.lo = grid->count;
    b.hi = 0;
    for (int i = 0; i < grid->count; ++i)
    {
        double p = 1.0;
        for (int k = 0; k < n; ++k)
            p *= a[(std::size_t) k].magnitudeSquared (grid->hz[(std::size_t) i] / f);
        const auto w = (float) std::clamp (fastPowerDb (p) / size, 0.0, 1.0); // tilts: the side that rises
        b.weight[(std::size_t) i] = w < 0.02f ? 0.0f : w;
        if (w >= 0.02f)
        {
            b.lo = std::min (b.lo, i);
            b.hi = i + 1;
        }
    }
    b.shaped = true;
}

void SpectralBands::setTiming (Band& b) noexcept
{
    for (int c = 0; c < grid->count; ++c)
    {
        const auto i = (std::size_t) c;
        if (b.now.autoTime)
        {
            const auto t = dynamics::automaticTimes (grid->hz[i], b.now.speed);
            b.rise[i] = (float) tickCoefficient (t.attack, fs);
            b.fall[i] = (float) tickCoefficient (t.release, fs);
            b.slowRise[i] = (float) tickCoefficient (t.slowAttack, fs);
            b.slowFall[i] = (float) tickCoefficient (t.slowRelease, fs);
        }
        else
        {
            b.rise[i] = (float) tickCoefficient (1.0e-3 * b.now.attackMs, fs);
            b.fall[i] = (float) tickCoefficient (std::max (1.0e-3 * b.now.releaseMs, 2.0e-3 * b.now.attackMs), fs);
            b.slowRise[i] = 1.0f; // the second follower stays at rest
            b.slowFall[i] = 0.0f;
        }
    }
}

void SpectralBands::wake (Band& b) noexcept
{
    b.now = b.next;
    b.range = b.nextRange;
    b.logF = std::log (b.now.frequency);
    b.logQ = std::log (b.now.q);
    b.quick.fill (0.0f);
    b.lasting.fill (0.0f);
    b.largest = 0.0;
    b.level = b.threshold = -120.0;
    b.awake = true;
    b.settling = (int) std::ceil (kSettlingSeconds * fs / kInterval);
    shape (b);
    b.first = b.lo;
    b.last = b.hi;
    setTiming (b);
}

void SpectralBands::follow (Band& b) noexcept
{
    // Frequency, Q and range follow the hand, before anything is asked of the bank.
    bool moving = false;
    auto glide = [this, &moving] (double& value, double wanted) {
        if (value == wanted)
            return;
        value = wanted + aSmooth * (value - wanted);
        if (std::abs (value - wanted) < 1.0e-6)
            value = wanted;
        moving = true;
    };
    if (const double f = std::log (b.now.frequency); std::abs (f - b.logF) > std::numbers::ln2)
    {
        b.logF = f; // a jump (another preset, a step of the automation): not over everything in between
        b.shaped = false;
    }
    else
        glide (b.logF, f);
    glide (b.logQ, std::log (b.now.q));
    if (moving || ! b.shaped)
        shape (b);
    glide (b.range, b.nextRange);
    // Channels it has left go on until they have let go.
    b.first = b.lo;
    b.last = b.hi;
    for (int c = 0; c < grid->count; ++c)
        if (b.quick[(std::size_t) c] != 0.0f || b.lasting[(std::size_t) c] != 0.0f)
        {
            b.first = std::min (b.first, c);
            b.last = std::max (b.last, c + 1);
        }
}

void SpectralBands::configure (const std::array<BandSettings, kNumBands>& settings, double scale, int lookAhead) noexcept
{
    ahead = lookAhead;
    numAwake = 0;
    usesInput[0] = usesInput[1] = false;
    std::array<bool, 2 * kNumStereoModes> wantLevels {};
    int lo[2] { SpectralGrid::kMaxChannels, SpectralGrid::kMaxChannels }, hi[2] { 0, 0 };
    for (int k = 0; k < kNumBands; ++k)
    {
        auto& b = bands[(std::size_t) k];
        const auto& s = settings[(std::size_t) k];
        const bool mine = s.dynamic() && ! s.classic && s.spectral != BandSpectral::Off;
        const double range = mine ? std::clamp (s.rangeDb * scale, -SpectralGrid::kMaxGainDb, SpectralGrid::kMaxGainDb) : 0.0;
        b.wanted = range != 0.0;
        if (! b.wanted && b.awake && b.largest == 0.0)
        {
            b.awake = false; // it has come to rest
            b.level = -120.0;
        }
        if (b.wanted)
        {
            b.next = s;
            b.nextRange = range;
            // Another placement or input: at rest, and here, before the channels it needs are asked for below.
            if (! b.awake || (b.largest == 0.0 && ! sameStructure (b.now, s)))
                wake (b);
            else if (sameStructure (b.now, s))
            {
                if (b.now.shape != s.shape || b.now.slope != s.slope)
                    b.shaped = false;
                const bool timing = b.now.autoTime != s.autoTime || b.now.speed != s.speed || b.now.attackMs != s.attackMs || b.now.releaseMs != s.releaseMs;
                b.now = s;
                if (timing)
                    setTiming (b);
                follow (b);
            }
        }
        if (! b.awake)
            continue;
        ++numAwake;
        const int source = b.now.sidechain ? 1 : 0;
        usesInput[source] = true;
        wantLevels[levelIndex (b.now.sidechain, b.now.placement)] = true;
        // The band needs its own channels and an octave on each side to compare them with.
        lo[source] = std::min (lo[source], std::max (0, b.lo - SpectralGrid::kPerOctave));
        hi[source] = std::max (hi[source], std::min (grid->count, b.hi + SpectralGrid::kPerOctave));
    }
    for (int i = 0; i < 2; ++i)
    {
        auto& bank = banks[(std::size_t) i];
        const bool used = usesInput[i] && hi[i] > lo[i];
        if (used)
            for (int c = lo[i]; c < hi[i]; ++c)
                if (! bank.used || c < bank.lo || c >= bank.hi)
                {
                    for (auto& row : bank.y) // channels that join start from silence, whatever they heard before
                        row[(std::size_t) c] = 0.0f;
                    for (int part = 0; part < kNumStereoModes; ++part)
                        levels[levelIndex (i == 1, static_cast<StereoMode> (part))].forget (c);
                    // Two poles this narrow take some twenty periods to forget how they started.
                    bank.young[(std::size_t) c] = ticksToForget (c, 0);
                    bank.held[(std::size_t) c] = 0;
                }
        bank.used = used;
        bank.lo = used ? lo[i] : 0;
        bank.hi = used ? hi[i] : 0;
    }
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        if (wantLevels[i] && ! levels[i].used)
            for (int c = 0; c < kMaxChannels; ++c)
                levels[i].forget (c);
        levels[i].used = wantLevels[i];
    }
    if (numAwake == 0 && soloReady >= 0)
    {
        soloPart = Part {}; // nobody ticks it any more: it must not go on with its last ramp
        soloReady = -1;
    }
}

int SpectralBands::behind() const noexcept { return ahead - std::min (ahead, (int) (0.006 * fs)); }

int SpectralBands::ticksToForget (int channel, int emptySamples) const noexcept
{
    return (int) std::ceil ((std::clamp (kYoungPeriods / grid->hz[(std::size_t) channel], 0.010, 0.300) * fs + behind() + emptySamples) / kInterval);
}

void SpectralBands::distrust (int emptySamples) noexcept
{
    for (auto& bank : banks)
        if (bank.used)
            for (int c = bank.lo; c < bank.hi; ++c)
                (bank.young[(std::size_t) c] > 0 ? bank.young : bank.held)[(std::size_t) c] = ticksToForget (c, emptySamples);
}

void SpectralBands::measure (int input, StereoMode part) noexcept
{
    const auto& bank = banks[(std::size_t) input];
    auto& l = levels[levelIndex (input == 1, part)];
    const auto& lr = bank.y[4];
    const auto& li = bank.y[5];
    const auto& rr = bank.y[6];
    const auto& ri = bank.y[7];
    std::array<double, (std::size_t) kMaxChannels + 1> sum {};
    std::array<int, (std::size_t) kMaxChannels + 1> believed {};
    for (int c = bank.lo; c < bank.hi; ++c)
    {
        const auto i = (std::size_t) c;
        double p = 0.0;
        switch (part)
        {
            case StereoMode::Stereo: p = 0.5 * ((double) lr[i] * lr[i] + (double) li[i] * li[i] + (double) rr[i] * rr[i] + (double) ri[i] * ri[i]); break;
            case StereoMode::Mid:
            {
                const double re = 0.5 * (lr[i] + rr[i]), im = 0.5 * (li[i] + ri[i]);
                p = re * re + im * im;
                break;
            }
            case StereoMode::Side:
            {
                const double re = 0.5 * (lr[i] - rr[i]), im = 0.5 * (li[i] - ri[i]);
                p = re * re + im * im;
                break;
            }
            case StereoMode::Right: p = (double) rr[i] * rr[i] + (double) ri[i] * ri[i]; break;
            case StereoMode::Left:
            case StereoMode::Count: p = (double) lr[i] * lr[i] + (double) li[i] * li[i]; break;
        }
        if (bank.young[i] > 0)
        {
            l.power[i] = 0.0f; // as if it heard nothing, for itself and for its neighbours
            l.db[i] = -130.0f;
            sum[i + 1] = sum[i];
            believed[i + 1] = believed[i];
            continue;
        }
        if (bank.held[i] == 0)
            l.power[i] = (float) (p + smoothing[i] * (l.power[i] - p));
        l.db[i] = (float) fastPowerDb (std::max ((double) l.power[i], 1.0e-13));
        sum[i + 1] = sum[i] + l.power[i];
        believed[i + 1] = believed[i] + 1;
    }
    // Power mean of the octave on each side, without the two nearest channels.
    constexpr int far = SpectralGrid::kPerOctave, near = 2;
    for (int c = bank.lo; c < bank.hi; ++c)
    {
        const int l0 = std::max (bank.lo, c - far), l1 = std::max (bank.lo, c - near), h0 = std::min (bank.hi, c + near + 1), h1 = std::min (bank.hi, c + far + 1);
        const int n = (believed[(std::size_t) l1] - believed[(std::size_t) l0]) + (believed[(std::size_t) h1] - believed[(std::size_t) h0]);
        const double total = (sum[(std::size_t) l1] - sum[(std::size_t) l0]) + (sum[(std::size_t) h1] - sum[(std::size_t) h0]);
        l.around[(std::size_t) c] = n > 0 ? (float) fastPowerDb (std::max (total / n, 1.0e-13)) : -120.0f;
    }
    // A tone between two channels reads low on both, 3 dB half way. Its place follows from their difference, and what it would
    // read on a channel from its place: 20 log10 (1 + 1.657 d^2), d channels away. Only for what stands alone, as a tone does.
    const Row raw = l.db;
    for (int c = bank.lo + 2; c + 2 < bank.hi; ++c)
    {
        const float* d = raw.data() + c;
        if (d[0] < d[1] || d[0] <= d[-1])
            continue;
        const int side = d[1] > d[-1] ? 1 : -1;
        const float apart = d[0] - d[side], alone = std::min (d[0] - d[-side], d[0] - d[2 * side]);
        if (apart >= 8.5f || alone <= 6.0f || d[0] < -100.0f)
            continue;
        const float low = 3.0f * std::pow (1.0f - apart / 8.5f, 1.4f) * std::min (1.0f, (alone - 6.0f) / 3.0f);
        l.db[(std::size_t) c] += low;
        l.db[(std::size_t) (c + side)] += low;
    }
}

double SpectralBands::thresholdAt (const Band& b, const Levels& l, int channel) const noexcept
{
    const auto i = (std::size_t) channel;
    switch (b.now.detection)
    {
        case BandDetection::Fixed: return b.now.thresholdDb + kFixedTiltDb * (std::log (grid->hz[i]) - b.logF) / std::numbers::ln2;
        case BandDetection::Relative: return l.around[i] + std::clamp (b.now.thresholdDb, -24.0, 24.0);
        case BandDetection::Auto:
        case BandDetection::Count: break;
    }
    return l.around[i] + kAutoMarginDb + b.now.offsetDb;
}

void SpectralBands::look (int band, float* levelDb, float* thresholdDb, int& lo, int& hi) const noexcept
{
    const auto& b = bands[(std::size_t) band];
    const auto& l = levels[levelIndex (b.now.sidechain, b.now.placement)];
    lo = hi = 0;
    if (! b.awake || b.hi <= b.lo)
        return;
    lo = b.lo;
    hi = b.hi;
    for (int c = lo; c < hi; ++c)
    {
        levelDb[c] = l.db[(std::size_t) c];
        thresholdDb[c] = (float) thresholdAt (b, l, c);
    }
}

void SpectralBands::act (Band& b) noexcept
{
    const auto& l = levels[levelIndex (b.now.sidechain, b.now.placement)];
    auto& part = parts[(std::size_t) static_cast<int> (b.now.placement)];
    const bool leaving = ! b.wanted || ! sameStructure (b.now, b.next);
    const double size = std::abs (b.range), slope = b.now.steepness;
    Row asked {};
    const int spread = b.now.spectral == BandSpectral::Wide ? 4 : (b.now.spectral == BandSpectral::Medium ? 2 : 0);
    const bool holds = b.settling > 0 && ! leaving;
    b.settling = std::max (0, b.settling - 1);
    if (! leaving && ! holds)
        for (int c = b.lo; c < b.hi; ++c)
        {
            const auto i = (std::size_t) c;
            if (l.db[i] <= -100.0f)
                continue;
            asked[i] = (float) dynamics::change (l.db[i] - thresholdAt (b, l, c), size, slope);
        }
    if (spread > 0 && ! leaving)
    {
        // A wider action: the largest of the neighbours, each falling off with the distance.
        const Row narrow = asked;
        for (int c = b.lo; c < b.hi; ++c)
        {
            float most = 0.0f;
            for (int d = std::max (b.lo, c - spread); d <= std::min (b.hi - 1, c + spread); ++d)
            {
                const float t = (float) (d - c) / (float) (spread + 1);
                most = std::max (most, narrow[(std::size_t) d] * (1.0f - t * t));
            }
            asked[(std::size_t) c] = most;
        }
    }
    const double rest = tickCoefficient (kRestSeconds, fs), sign = b.range < 0.0 ? -1.0 : 1.0;
    double most = 0.0;
    int at = -1;
    for (int c = b.first; c < b.last; ++c)
    {
        const auto i = (std::size_t) c;
        double quick = b.quick[i], lasting = b.lasting[i];
        const double wanted = asked[i] * b.weight[i]; // 0 where the band has left
        if (leaving)
        {
            quick *= rest;
            lasting *= rest;
        }
        else
        {
            quick = std::min (quick, size);
            lasting = std::min (lasting, size);
            if (! holds)
            {
                quick = dynamics::follow (quick, wanted, b.rise[i], b.fall[i]);
                lasting = dynamics::follow (lasting, wanted, b.slowRise[i], b.slowFall[i]);
            }
        }
        double g = std::max (quick, lasting);
        if (wanted == 0.0 && ! holds && g < 2.0e-3)
            g = quick = lasting = 0.0;
        b.quick[i] = (float) quick;
        b.lasting[i] = (float) lasting;
        part.wanted[i] += (float) (sign * g);
        if (g > most)
        {
            most = g;
            if (c >= b.lo && c < b.hi)
                at = c;
        }
    }
    b.largest = sign * most;
    // What the graph shows: the channel that acts most, or the loudest one while none does.
    if (at < 0)
        for (int c = b.lo; c < b.hi; ++c)
            if (at < 0 || l.db[(std::size_t) c] > l.db[(std::size_t) at])
                at = c;
    if (at >= 0)
    {
        const double carried = kFixedTiltDb * (std::log (grid->hz[(std::size_t) at]) - b.logF) / std::numbers::ln2;
        b.level = std::max (-120.0, l.db[(std::size_t) at] - carried);
        b.threshold = thresholdAt (b, l, at) - carried;
    }
}

void SpectralBands::aim (Part& p) noexcept
{
    constexpr int reach = SpectralGrid::kReach;
    int lo = grid->count, hi = 0;
    for (int c = 0; c < grid->count; ++c)
        if (p.wanted[(std::size_t) c] != 0.0f)
        {
            lo = std::min (lo, c);
            hi = c + 1;
        }
    Row next {};
    if (hi > lo)
    {
        // What bells with these gains do together, in dB at every channel. size: as if all went the same way.
        auto together = [&] (const Row& g, bool size) {
            Row sum {};
            std::array<float, (std::size_t) kMaxChannels> far {};
            for (int d = lo; d < hi; ++d)
            {
                const float v = size ? std::abs (g[(std::size_t) d]) : g[(std::size_t) d];
                if (v == 0.0f)
                    continue;
                const auto row = SpectralGrid::rowOf (v);
                const float* a = grid->reach[row].data() + (reach - d);
                const int from = std::max (lo, d - reach), to = std::min (hi, d + reach + 1);
                for (int c = from; c < to; ++c)
                    sum[(std::size_t) c] += v * a[c];
                far[(std::size_t) d] = v * grid->far[row];
            }
            float up = 0.0f, down = 0.0f;
            for (int c = lo + reach + 1; c < hi; ++c)
                sum[(std::size_t) c] += up = up * grid->fall + far[(std::size_t) (c - reach - 1)];
            for (int c = hi - reach - 2; c >= lo; --c)
                sum[(std::size_t) c] += down = down * grid->fall + far[(std::size_t) (c + reach + 1)];
            return sum;
        };
        const Row most = together (p.wanted, true);
        for (int c = lo; c < hi; ++c)
            if (const float g = p.wanted[(std::size_t) c]; g != 0.0f)
                next[(std::size_t) c] = g * std::abs (g) / most[(std::size_t) c];
        // Corrections by what is still missing: at a peak the sum of the bells is the wanted change within a few hundredths of a dB
        // (beside a region that ends abruptly within some tenths).
        for (int pass = 0; pass < 3; ++pass)
        {
            const Row total = together (next, false);
            for (int c = lo; c < hi; ++c)
            {
                const auto i = (std::size_t) c;
                if (next[i] != 0.0f && total[i] * p.wanted[i] > 0.0f)
                    next[i] *= std::clamp (p.wanted[i] / total[i], 0.5f, 2.0f);
            }
        }
    }
    p.acting = false;
    const int from = std::min (lo, p.lo), to = std::max (hi, p.hi);
    p.lo = grid->count;
    p.hi = 0;
    for (int c = from; c < to; ++c)
    {
        const auto i = (std::size_t) c;
        auto& s = p.section[i];
        if (s.ramping)
        {
            std::copy (s.goal, s.goal + 6, s.cur); // land exactly
            s.ramping = false;
        }
        const float g = next[i];
        if (g == 0.0f && p.gain[i] == 0.0f)
        {
            if (s.live)
            {
                s.live = false;
                std::fill (s.s, s.s + 4, 0.0);
            }
            continue;
        }
        p.acting = true;
        p.lo = std::min (p.lo, c);
        p.hi = c + 1;
        if (g != p.gain[i] || ! s.live)
        {
            const auto k = grid->bell (c, g);
            const double goal[6] { k.c1, k.c2, k.c3, k.m0, k.m1, k.m2 };
            for (int j = 0; j < 6; ++j)
            {
                if (! s.live)
                    s.cur[j] = j < 3 ? goal[j] : (j == 3 ? 1.0 : 0.0);
                s.goal[j] = goal[j];
                s.step[j] = (goal[j] - s.cur[j]) / kInterval;
            }
            s.live = s.ramping = true;
        }
        p.gain[i] = g;
    }
}

void SpectralBands::tick() noexcept
{
    rampAt = 0;
    for (int input = 0; input < 2; ++input)
        if (banks[(std::size_t) input].used)
            for (int part = 0; part < kNumStereoModes; ++part)
                if (levels[levelIndex (input == 1, static_cast<StereoMode> (part))].used)
                    measure (input, static_cast<StereoMode> (part));
    for (auto& p : parts)
        p.wanted.fill (0.0f);
    for (auto& b : bands)
        if (b.awake)
            act (b);
    for (auto& bank : banks)
        for (auto* counts : { &bank.young, &bank.held })
            for (auto& n : *counts)
                n = std::max (0, n - 1);
    const auto moves = [] (const Part& p) { return p.acting || std::any_of (p.wanted.begin(), p.wanted.end(), [] (float g) { return g != 0.0f; }); };
    for (auto& p : parts)
        if (moves (p))
            aim (p);
    if (soloBand != soloReady)
        soloPart = Part {};
    soloReady = soloBand;
    if (soloBand < 0)
        return;
    // The bells that one band would have without the others.
    const auto& b = bands[(std::size_t) soloBand];
    soloPart.wanted.fill (0.0f);
    if (b.awake)
        for (int c = b.first; c < b.last; ++c)
            soloPart.wanted[(std::size_t) c] = (b.range < 0.0 ? -1.0f : 1.0f) * std::max (b.quick[(std::size_t) c], b.lasting[(std::size_t) c]);
    if (moves (soloPart))
        aim (soloPart);
}

void SpectralBands::runBank (Bank& bank, const double* frames, int n) noexcept
{
    const int lo = bank.lo, count = bank.hi - bank.lo;
    const float* pr = poleRe.data() + lo;
    const float* pi = poleIm.data() + lo;
    const float* pg = poleGain.data() + lo;
    for (int side = 0; side < 2; ++side)
    {
        float* __restrict ar = bank.y[(std::size_t) (2 * side)].data() + lo;
        float* __restrict ai = bank.y[(std::size_t) (2 * side + 1)].data() + lo;
        float* __restrict br = bank.y[(std::size_t) (2 * side + 4)].data() + lo;
        float* __restrict bi = bank.y[(std::size_t) (2 * side + 5)].data() + lo;
        for (int i = 0; i < n; ++i)
        {
            const auto xr = (float) frames[i * kLanes + 2 * side], xi = (float) frames[i * kLanes + 2 * side + 1];
            for (int c = 0; c < count; ++c)
            {
                const float r1 = pg[c] * xr + pr[c] * ar[c] - pi[c] * ai[c], i1 = pg[c] * xi + pr[c] * ai[c] + pi[c] * ar[c];
                const float r2 = pg[c] * r1 + pr[c] * br[c] - pi[c] * bi[c], i2 = pg[c] * i1 + pr[c] * bi[c] + pi[c] * br[c];
                ar[c] = r1;
                ai[c] = i1;
                br[c] = r2;
                bi[c] = i2;
            }
        }
    }
}

void SpectralBands::runPart (Part& p, double* const* x, int lanes, int at, int n) noexcept
{
    for (int c = p.lo; c < p.hi; ++c)
    {
        auto& s = p.section[(std::size_t) c];
        if (! s.live)
            continue;
        for (int lane = 0; lane < lanes; ++lane)
        {
            double* y = x[lane];
            double s1 = s.s[2 * lane], s2 = s.s[2 * lane + 1];
            double k[6];
            std::copy (s.cur, s.cur + 6, k);
            for (int i = 0; i < n; ++i)
            {
                if (s.ramping)
                {
                    const double t = (double) (at + i + 1);
                    for (int j = 0; j < 6; ++j)
                        k[j] = s.cur[j] + t * s.step[j];
                }
                const double v3 = y[i] - s2;
                const double v1 = k[0] * s1 + k[1] * v3;
                const double v2 = s2 + k[1] * s1 + k[2] * v3;
                s1 = 2.0 * v1 - s1;
                s2 = 2.0 * v2 - s2;
                y[i] = k[3] * y[i] + k[4] * v1 + k[5] * v2;
            }
            s.s[2 * lane] = s1;
            s.s[2 * lane + 1] = s2;
        }
    }
}

void SpectralBands::processSolo (double* const* audio, int lanes, int n) noexcept
{
    if (soloReady >= 0 && soloPart.acting)
        runPart (soloPart, audio, lanes, rampAt, n);
}

void SpectralBands::process (const AnalyticInput& input, const AnalyticInput& sidechain, double* const* audio, int channels, int n) noexcept
{
    for (int i = 0; i < 2; ++i)
        if (banks[(std::size_t) i].used)
        {
            double frames[kInterval * kLanes];
            (i == 1 ? sidechain : input).read (frames, behind(), n);
            runBank (banks[(std::size_t) i], frames, n);
        }
    auto partOf = [this] (StereoMode m) -> Part& { return parts[(std::size_t) static_cast<int> (m)]; };
    if (channels < 2)
    {
        // Mono: there is one signal, and every part but the side is it.
        for (const auto m : { StereoMode::Stereo, StereoMode::Left, StereoMode::Right, StereoMode::Mid })
            if (partOf (m).acting)
                runPart (partOf (m), audio, 1, rampAt, n);
        rampAt += n;
        return;
    }
    if (partOf (StereoMode::Stereo).acting)
        runPart (partOf (StereoMode::Stereo), audio, 2, rampAt, n);
    if (partOf (StereoMode::Left).acting)
        runPart (partOf (StereoMode::Left), audio, 1, rampAt, n);
    if (partOf (StereoMode::Right).acting)
    {
        double* right[1] { audio[1] };
        runPart (partOf (StereoMode::Right), right, 1, rampAt, n);
    }
    if (partOf (StereoMode::Mid).acting || partOf (StereoMode::Side).acting)
    {
        double mid[kInterval], side[kInterval];
        for (int i = 0; i < n; ++i)
        {
            mid[i] = 0.5 * (audio[0][i] + audio[1][i]);
            side[i] = 0.5 * (audio[0][i] - audio[1][i]);
        }
        double* m[1] { mid };
        double* s[1] { side };
        if (partOf (StereoMode::Mid).acting)
            runPart (partOf (StereoMode::Mid), m, 1, rampAt, n);
        if (partOf (StereoMode::Side).acting)
            runPart (partOf (StereoMode::Side), s, 1, rampAt, n);
        for (int i = 0; i < n; ++i)
        {
            audio[0][i] = mid[i] + side[i];
            audio[1][i] = mid[i] - side[i];
        }
    }
    rampAt += n;
}

} // namespace zygote::eq::dsp
