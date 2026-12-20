#include "DSP/Analysis/ResonanceDetector.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kBandsPerOctave = 24.0;
    constexpr double kLowHz = 20.0;
    constexpr double kAverageSeconds = 1.5;
    constexpr double kPersistenceSeconds = 10.0;
    constexpr double kPeakThresholdDb = 6.0;
    constexpr double kVoteProminenceDb = 12.0;
    constexpr double kGateDb = 60.0;
    constexpr double kLitDb = 10.0;
    constexpr int kMinVotes = 4;
    constexpr int kVoteHarmonics = 64;
    constexpr int kExplainHarmonics = 400;
    constexpr int kMinMaskBins = 8;  // main-lobe half width of the window in zero-padded bins
    constexpr double kEnvBandsPerOctave = 48.0;
    constexpr double kEnvSeconds = 20.0;
    constexpr int kMaxMaskBins = 24;

    double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }
    double logistic (double x) { return 1.0 / (1.0 + std::exp (-x)); }

    /** True when f lies on a harmonic m f0 (1 <= m <= maxHarmonic) within min(30 cents, f0 / 8). */
    bool onHarmonic (double f, double f0, int maxHarmonic)
    {
        const double m = std::round (f / f0);
        if (m < 1.0 || m > maxHarmonic)
            return false;
        const double tolerance = std::min (m * f0 * (std::exp2 (30.0 / 1200.0) - 1.0), 0.125 * f0);
        return std::abs (f - m * f0) <= tolerance;
    }
} // namespace

void ResonanceDetector::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    int order = 13;
    while ((1 << order) * 48000.0 < 8192.0 * fs * 0.75 && order < 15)
        ++order; // keeps the bins near 5.9 Hz at higher sample rates
    n = 1 << order;
    hop = n / 4;
    fft = std::make_unique<RealFft> (order + 1); // 2x zero padding
    window.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double x = kTwoPi * i / n;
        window[(std::size_t) i] = 0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x);
    }
    windowWidthHz = 1.90 * fs / n; // -3 dB main-lobe width of the 4-term Blackman-Harris window
    ring.assign ((std::size_t) n, 0.0);
    frame.assign ((std::size_t) (2 * n), 0.0);
    const auto size = (std::size_t) n + 1;
    bins.assign (size, {});
    power.assign (size, 0.0);
    average.assign (size, 0.0);
    fullAverage.assign (size, 0.0);
    levelDb.assign (size, kFloorDb);
    prevPower.assign (size, 0.0);
    prevLevelDb.assign (size, kFloorDb);
    prevInstFloorDb.assign (size, kFloorDb);
    prevMask.assign (size, 0);
    averageDb.assign (size, kFloorDb);
    instFloorDb.assign (size, kFloorDb);
    avgFloorDb.assign (size, kFloorDb);
    mask.assign (size, 0);
    used.reserve (kMaxFramePeaks);
    const int bands = (int) std::ceil (std::log2 (0.5 * fs / kLowHz) * kBandsPerOctave) + 1;
    bandLevel.assign ((std::size_t) bands, kFloorDb);
    bandFloor.assign ((std::size_t) bands, kFloorDb);
    peaks.reserve (kMaxFramePeaks);
    framePeaks.reserve (kMaxFramePeaks);
    prevPeaks.reserve (kMaxFramePeaks);
    leak = std::exp (-(double) hop / (kPersistenceSeconds * fs));
    envLeak = std::exp (-(double) hop / (kEnvSeconds * fs));
    const int envBins = (int) std::ceil (std::log2 (0.45 * fs / kLowHz) * kEnvBandsPerOctave) + 1;
    envSum.assign ((std::size_t) envBins, 0.0);
    envCount.assign ((std::size_t) envBins, 0.0);
    envClass.assign ((std::size_t) envBins, std::array<float, 12> {});
    averaging = std::exp (-(double) hop / (kAverageSeconds * fs));
    reset();
}

void ResonanceDetector::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0);
    std::fill (average.begin(), average.end(), 0.0);
    std::fill (fullAverage.begin(), fullAverage.end(), 0.0);
    writePos = sinceFrame = frames = f0Count = prevF0Count = prev2F0Count = 0;
    primed = fullPrimed = prevActive = prev2Active = false;
    fullMaxDb = kFloorDb;
    peaks.clear();
    framePeaks.clear();
    prevPeaks.clear();
    for (auto& t : tracks)
        t = {};
    std::fill (envSum.begin(), envSum.end(), 0.0);
    std::fill (envCount.begin(), envCount.end(), 0.0);
    std::fill (envClass.begin(), envClass.end(), std::array<float, 12> {});
}

int ResonanceDetector::push (const float* samples, int count)
{
    int produced = 0;
    for (int i = 0; i < count; ++i)
    {
        ring[(std::size_t) writePos] = sanitise ((double) samples[i]);
        writePos = (writePos + 1) % n;
        if (++sinceFrame >= hop)
        {
            sinceFrame = 0;
            analyseFrame();
            ++produced;
        }
    }
    return produced;
}

void ResonanceDetector::localFloor (const std::vector<double>& pw, std::vector<double>& out, bool flanks)
{
    // 1/24-octave band levels (mean power), then per band either the median over +-1/2 octave (robust
    // to sparse partials: instantaneous spectrum) or, from the medians of the two flanks at 1/4-1/2
    // octave on either side, their mean but at most 3 dB below the higher (the masked long-term
    // spectrum: the skirts of the resonance itself stay out of its floor, a slope is interpolated
    // across, and the region just below a spectral cliff such as a low-pass edge is not taken for a
    // peak), interpolated per bin on the log-frequency axis.
    const double binHz = 0.5 * fs / n; // zero-padded bin spacing
    const int bands = (int) bandLevel.size();
    for (int b = 0; b < bands; ++b)
    {
        const double lo = kLowHz * std::exp2 ((b - 0.5) / kBandsPerOctave), hi = kLowHz * std::exp2 ((b + 0.5) / kBandsPerOctave);
        const int k1 = std::max (1, (int) std::ceil (lo / binHz)), k2 = std::min (n, (int) std::floor (hi / binHz));
        double s = 0.0;
        int c = 0;
        for (int k = k1; k <= k2; ++k, ++c)
            s += pw[(std::size_t) k];
        if (c == 0)
        {
            s = pw[(std::size_t) std::clamp ((int) std::lround (kLowHz * std::exp2 (b / kBandsPerOctave) / binHz), 1, n)];
            c = 1;
        }
        bandLevel[(std::size_t) b] = 10.0 * std::log10 (s / c + 1.0e-30);
    }
    std::array<double, 25> w {};
    std::array<double, 7> lo {}, hi {};
    for (int b = 0; b < bands; ++b)
    {
        if (flanks)
        {
            for (int j = 0; j < 7; ++j)
            {
                lo[(std::size_t) j] = bandLevel[(std::size_t) std::clamp (b - 12 + j, 0, bands - 1)];
                hi[(std::size_t) j] = bandLevel[(std::size_t) std::clamp (b + 6 + j, 0, bands - 1)];
            }
            std::nth_element (lo.begin(), lo.begin() + 3, lo.end());
            std::nth_element (hi.begin(), hi.begin() + 3, hi.end());
            // Mean of the two flanks (a slope is interpolated across), but never more than 3 dB below
            // the higher one: a spectral cliff is not taken for a peak.
            bandFloor[(std::size_t) b] = std::max (lo[3], hi[3]) - 0.5 * std::min (std::abs (lo[3] - hi[3]), 6.0);
            continue;
        }
        int c = 0;
        for (int j = -12; j <= 12; ++j)
            w[(std::size_t) c++] = bandLevel[(std::size_t) std::clamp (b + j, 0, bands - 1)];
        std::nth_element (w.begin(), w.begin() + 12, w.end());
        bandFloor[(std::size_t) b] = w[12];
    }
    for (int k = 1; k <= n; ++k)
    {
        const double pos = std::log2 (std::max (k * binHz, kLowHz) / kLowHz) * kBandsPerOctave;
        const int b = std::clamp ((int) std::floor (pos), 0, bands - 1), b2 = std::min (b + 1, bands - 1);
        const double t = std::clamp (pos - b, 0.0, 1.0);
        out[(std::size_t) k] = bandFloor[(std::size_t) b] + t * (bandFloor[(std::size_t) b2] - bandFloor[(std::size_t) b]);
    }
    out[0] = out[1];
}

void ResonanceDetector::analyseFrame()
{
    ++frames;
    std::fill (frame.begin(), frame.end(), 0.0);
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = ring[(std::size_t) ((writePos + i) % n)];
        energy += v * v;
        frame[(std::size_t) i] = v * window[(std::size_t) i];
    }
    const bool active = energy / n > 1.0e-8; // about -80 dBFS: silence produces no evidence
    if (active)
    {
        fft->forward (frame.data(), bins.data());
        double fullMax = 0.0;
        for (int k = 0; k <= n; ++k)
        {
            const double p = std::norm (bins[(std::size_t) k]);
            power[(std::size_t) k] = p;
            levelDb[(std::size_t) k] = 10.0 * std::log10 (p + 1.0e-30);
            // The unmasked long-term spectrum only sets the significance gate.
            auto& f = fullAverage[(std::size_t) k];
            f = fullPrimed ? p + averaging * (f - p) : p;
            fullMax = std::max (fullMax, f);
        }
        fullPrimed = true;
        fullMaxDb = 10.0 * std::log10 (fullMax + 1.0e-30);

        // Harmonic model of this frame, and the mask of the partials it explains.
        localFloor (power, instFloorDb, false);
        findPeaks (levelDb, instFloorDb, framePeaks, kMaxFramePeaks);
        findF0s();
        std::fill (mask.begin(), mask.end(), (unsigned char) 0);
        for (auto& p : framePeaks)
        {
            p.explained = explainedByF0 (p.frequency);
            if (p.explained)
                maskLobe (p.bin);
        }
    }
    else
    {
        framePeaks.clear();
        f0Count = 0;
    }

    // The previous frame becomes evidence once both its neighbours are known: only when the harmonic
    // model is steady across the three (same F0 set within 70 cents, or no F0 in all of them). Frames
    // across a note change, where truncated partials splatter and the model lags, are left out.
    const bool steady = prevActive && prev2Active && active && sameF0Set (prev2F0s, prev2F0Count, prevF0s, prevF0Count)
                        && sameF0Set (prevF0s, prevF0Count, f0s, f0Count);
    if (steady)
        accumulatePrevious();
    else if (! active)
    {
        peaks.clear();
        updateTracks (false, -1.0); // silence: tracks age without evidence and without counting frames
    }

    prev2F0s = prevF0s;
    prev2F0Count = prevF0Count;
    prev2Active = prevActive;
    std::swap (prevPower, power);
    std::swap (prevLevelDb, levelDb);
    std::swap (prevInstFloorDb, instFloorDb);
    std::swap (prevMask, mask);
    std::swap (prevPeaks, framePeaks);
    prevF0s = f0s;
    prevF0Count = f0Count;
    prevActive = active;
}

bool ResonanceDetector::sameF0Set (const std::array<double, kMaxF0>& a, int na, const std::array<double, kMaxF0>& b, int nb)
{
    if (na != nb)
        return false;
    for (int i = 0; i < na; ++i)
    {
        bool found = false;
        for (int j = 0; j < nb; ++j)
            found = found || std::abs (cents (a[(std::size_t) i], b[(std::size_t) j])) <= 70.0;
        if (! found)
            return false;
    }
    return true;
}

void ResonanceDetector::accumulatePrevious()
{
    for (int k = 0; k <= n; ++k)
    {
        const double p = prevPower[(std::size_t) k];
        auto& a = average[(std::size_t) k];
        if (! primed)
            a = prevMask[(std::size_t) k] != 0 ? std::pow (10.0, 0.1 * prevInstFloorDb[(std::size_t) k]) : p;
        else if (prevMask[(std::size_t) k] == 0)
            a = p + averaging * (a - p);
        averageDb[(std::size_t) k] = 10.0 * std::log10 (a + 1.0e-30);
    }
    primed = true;
    localFloor (average, avgFloorDb, true);
    findPeaks (averageDb, avgFloorDb, peaks, kMaxPeaks);

    const double gate = fullMaxDb - kGateDb;
    peaks.erase (std::remove_if (peaks.begin(), peaks.end(),
                                 [&] (const Peak& p) {
                                     double now = kFloorDb;
                                     for (int j = std::max (0, p.bin - 2); j <= std::min (n, p.bin + 2); ++j)
                                         now = std::max (now, prevLevelDb[(std::size_t) j]);
                                     return p.level < gate || now < p.level - kLitDb;
                                 }),
                 peaks.end());
    for (auto& p : peaks)
    {
        // A long-term peak counts as a note partial in this frame when an explained partial sits on it.
        bool onPartial = false;
        for (const auto& q : prevPeaks)
            onPartial = onPartial || (q.explained && std::abs (cents (q.frequency, p.frequency)) <= 30.0);
        p.explained = onPartial;
    }
    updateTracks (true, prevF0Count > 0 ? prevF0s[0] : -1.0);
    if (prevF0Count > 0)
        accumulateEnvelope();
}

void ResonanceDetector::accumulateEnvelope()
{
    for (auto& s : envSum)
        s *= envLeak;
    for (auto& c : envCount)
        c *= envLeak;
    for (auto& cl : envClass)
        for (auto& v : cl)
            v *= (float) envLeak;

    // One level per harmonic of each F0: the strongest explained peak within its tolerance (window
    // sidelobes and splatter around a partial would otherwise enter as "partials" tens of dB down).
    int count = 0;
    for (int i = 0; i < prevF0Count; ++i)
    {
        const double f0 = prevF0s[(std::size_t) i];
        const int cls = ((int) std::lround (12.0 * std::log2 (f0 / 440.0)) % 12 + 12) % 12;
        for (const auto& p : prevPeaks)
        {
            if (! p.explained || ! onHarmonic (p.frequency, f0, kExplainHarmonics))
                continue;
            const int m = (int) std::lround (p.frequency / f0);
            int slot = -1;
            for (int k = 0; k < count; ++k)
                if (partialHarmonic[(std::size_t) k] == m && partialF0[(std::size_t) k] == i)
                    slot = k;
            if (slot < 0)
            {
                if (count >= (int) partialLevel.size())
                    continue;
                slot = count++;
                partialHarmonic[(std::size_t) slot] = m;
                partialF0[(std::size_t) slot] = i;
                partialClass[(std::size_t) slot] = cls;
                partialLevel[(std::size_t) slot] = -1.0e9;
            }
            if (p.level > partialLevel[(std::size_t) slot])
            {
                partialLevel[(std::size_t) slot] = p.level;
                partialHz[(std::size_t) slot] = p.frequency;
            }
        }
    }

    // Residual of each partial against the line through the other partials of its frame (within one
    // octave, those within 1/6 octave excluded).
    const int mapBins = (int) envSum.size();
    for (int k = 0; k < count; ++k)
    {
        const double f = partialHz[(std::size_t) k];
        if (f < kLowHz)
            continue;
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        int m = 0;
        for (int j = 0; j < count; ++j)
        {
            if (j == k)
                continue;
            const double x = std::log2 (partialHz[(std::size_t) j] / f);
            if (std::abs (x) > 1.0 || std::abs (x) < 1.0 / 6.0)
                continue;
            sx += x;
            sy += partialLevel[(std::size_t) j];
            sxx += x * x;
            sxy += x * partialLevel[(std::size_t) j];
            ++m;
        }
        if (m < 3)
            continue;
        const double den = m * sxx - sx * sx;
        const double slope = std::abs (den) > 1.0e-12 ? (m * sxy - sx * sy) / den : 0.0;
        const double reference = (sy - slope * sx) / m; // the line at the partial itself (x = 0)
        const double residual = std::clamp (partialLevel[(std::size_t) k] - reference, -24.0, 24.0);
        const int b = (int) std::lround (std::log2 (f / kLowHz) * kEnvBandsPerOctave);
        if (b < 0 || b >= mapBins)
            continue;
        envSum[(std::size_t) b] += residual;
        envCount[(std::size_t) b] += 1.0;
        envClass[(std::size_t) b][(std::size_t) partialClass[(std::size_t) k]] += 1.0f;
    }
}
void ResonanceDetector::envelopeCandidates (std::vector<Candidate>& out) const
{
    const int mapBins = (int) envSum.size();
    if (mapBins < 5)
        return;
    // Smoothed mean residual over +-2 mapBins (+-1/24 octave), weighted by the sample counts.
    std::vector<double> mean ((std::size_t) mapBins, 0.0), support ((std::size_t) mapBins, 0.0);
    for (int b = 0; b < mapBins; ++b)
    {
        double s = 0.0, c = 0.0;
        for (int j = -2; j <= 2; ++j)
        {
            const int k = b + j;
            if (k < 0 || k >= mapBins)
                continue;
            const double w = 3.0 - std::abs (j);
            s += w * envSum[(std::size_t) k];
            c += w * envCount[(std::size_t) k];
        }
        support[(std::size_t) b] = c / 3.0;
        mean[(std::size_t) b] = c > 1.0e-9 ? s / c : 0.0;
    }
    for (int b = 1; b + 1 < mapBins; ++b)
    {
        const double e = mean[(std::size_t) b];
        if (e < 3.0 || support[(std::size_t) b] < 2.0 || ! (e > mean[(std::size_t) (b - 1)] && e >= mean[(std::size_t) (b + 1)]))
            continue;
        // Peak position (parabola) and width at half height.
        const double a = mean[(std::size_t) (b - 1)], c3 = mean[(std::size_t) (b + 1)];
        const double denom = a - 2.0 * e + c3;
        const double delta = denom < 0.0 ? std::clamp (0.5 * (a - c3) / denom, -0.5, 0.5) : 0.0;
        int lo = b, hi = b;
        while (lo > 0 && mean[(std::size_t) (lo - 1)] > 0.5 * e)
            --lo;
        while (hi + 1 < mapBins && mean[(std::size_t) (hi + 1)] > 0.5 * e)
            ++hi;
        Candidate c;
        c.fromPartials = true;
        c.frequency = kLowHz * std::exp2 ((b + delta) / kEnvBandsPerOctave);
        const double widthOct = std::max ((hi - lo + 1) / kEnvBandsPerOctave, 1.0 / kEnvBandsPerOctave);
        const double bandwidth = c.frequency * (std::exp2 (0.5 * widthOct) - std::exp2 (-0.5 * widthOct));
        c.q = std::clamp (c.frequency / std::max (bandwidth, 1.0e-6), 2.0, 30.0);
        c.qIsLowerBound = hi == lo;
        c.prominenceDb = e;
        // Pitch classes that contributed within +-1/8 octave (6 map bins: the skirts of a Q 8 resonance).
        std::array<float, 12> classes {};
        for (int k = std::max (0, b - 6); k <= std::min (mapBins - 1, b + 6); ++k)
            for (int i = 0; i < 12; ++i)
                classes[(std::size_t) i] += envClass[(std::size_t) k][(std::size_t) i];
        int distinct = 0;
        for (float v : classes)
            distinct += v >= 0.5f ? 1 : 0;
        c.sProminence = 1.0 / (1.0 + std::exp (-(e - 3.0)));
        c.sPersistence = std::min (1.0, support[(std::size_t) b] / 8.0); // ~0.35 s of steady frames with a partial in the band
        c.sStability = 1.0;
        c.sHarmonic = 1.0;
        c.sCrossNote = std::min (1.0, distinct / 3.0);
        c.confidence = c.sProminence * c.sPersistence * c.sCrossNote;
        c.suggestedCutDb = -std::min (e, 12.0);
        out.push_back (c);
    }
}
void ResonanceDetector::findPeaks (const std::vector<double>& db, const std::vector<double>& floor, std::vector<Peak>& out, int maxCount) const
{
    out.clear();
    const double binHz = 0.5 * fs / n;
    const int kMin = std::max (2, (int) (kLowHz / binHz)), kMax = std::min (n - 2, (int) (0.45 * fs / binHz));
    for (int k = kMin; k <= kMax; ++k)
    {
        const double l = db[(std::size_t) k];
        if (! (l > db[(std::size_t) k - 1] && l >= db[(std::size_t) k + 1]))
            continue;
        if (l - floor[(std::size_t) k] < kPeakThresholdDb)
            continue;
        // Quadratic interpolation of the peak (in dB).
        const double a = db[(std::size_t) k - 1], c = db[(std::size_t) k + 1];
        const double denom = a - 2.0 * l + c;
        const double delta = denom < 0.0 ? 0.5 * (a - c) / denom : 0.0;
        const double peakLevel = l - 0.25 * (a - c) * delta;
        const double f = (k + delta) * binHz;
        // Width at half the peak's height above the floor (in dB) from interpolated crossings: the
        // midpoint-gain bandwidth that defines Q for the bell filters, so f / B is the Q of the cut.
        const double target = peakLevel - 0.5 * (peakLevel - floor[(std::size_t) k]);
        auto crossing = [&] (int dir) {
            int j = k;
            while (j + dir >= 1 && j + dir <= n && db[(std::size_t) (j + dir)] > target && std::abs (j - k) < 4000)
                j += dir;
            const double l0 = db[(std::size_t) j], l1 = db[(std::size_t) std::clamp (j + dir, 1, n)];
            const double frac = (l0 - l1) != 0.0 ? (l0 - target) / (l0 - l1) : 0.0;
            return (j + dir * std::clamp (frac, 0.0, 1.0)) * binHz;
        };
        const double width = std::abs (crossing (+1) - crossing (-1));
        out.push_back ({ f, peakLevel, peakLevel - floor[(std::size_t) k], width, k, false });
    }
    std::sort (out.begin(), out.end(), [] (const Peak& x, const Peak& y) { return x.prominence > y.prominence; });
    if ((int) out.size() > maxCount)
        out.resize ((std::size_t) maxCount);
}

void ResonanceDetector::findF0s()
{
    // Greedy polyphonic sieve: each round takes the 32 strongest peaks not yet explained (so the weaker
    // note of a transition, or of a dyad, is not crowded out by the partials of the stronger one);
    // candidate F0 = peak / h (h = 1..4) in 40-1000 Hz, score = peaks of that set standing 12 dB above
    // the floor on its harmonics; ties go to the higher F0 (its subharmonics match the same peaks).
    f0Count = 0;
    const int total = (int) framePeaks.size();
    used.assign ((std::size_t) total, 0);
    std::array<int, kMaxPeaks> active {};
    for (int round = 0; round < kMaxF0; ++round)
    {
        int count = 0;
        for (int i = 0; i < total && count < kMaxPeaks; ++i)
            if (used[(std::size_t) i] == 0)
                active[(std::size_t) count++] = i;
        double best = -1.0;
        int bestScore = kMinVotes - 1;
        for (int ia = 0; ia < count; ++ia)
        {
            const auto& p = framePeaks[(std::size_t) active[(std::size_t) ia]];
            if (p.prominence < kVoteProminenceDb)
                continue;
            for (int h = 1; h <= 4; ++h)
            {
                const double f0 = p.frequency / h;
                if (f0 < 40.0 || f0 > 1000.0)
                    continue;
                int score = 0;
                for (int ja = 0; ja < count; ++ja)
                {
                    const auto& q = framePeaks[(std::size_t) active[(std::size_t) ja]];
                    if (q.prominence >= kVoteProminenceDb && onHarmonic (q.frequency, f0, kVoteHarmonics))
                        ++score;
                }
                if (score > bestScore || (score == bestScore && best > 0.0 && f0 > best))
                {
                    bestScore = score;
                    best = f0;
                }
            }
        }
        if (best < 0.0)
            break;
        // Least-squares refinement over the matched partials, F0 = sum(m f) / sum(m^2), twice: the
        // coarse F0 = peak / h is only as precise as one peak, and high harmonics need better.
        for (int pass = 0; pass < 2; ++pass)
        {
            double num = 0.0, den = 0.0;
            for (int j = 0; j < total; ++j)
            {
                const double f = framePeaks[(std::size_t) j].frequency;
                if (used[(std::size_t) j] == 0 && onHarmonic (f, best, kVoteHarmonics))
                {
                    const double m = std::round (f / best);
                    num += m * f;
                    den += m * m;
                }
            }
            if (den > 0.0)
                best = num / den;
        }
        f0s[(std::size_t) f0Count++] = best;
        for (int j = 0; j < total; ++j)
            if (onHarmonic (framePeaks[(std::size_t) j].frequency, best, kExplainHarmonics))
                used[(std::size_t) j] = 1;
    }
}

bool ResonanceDetector::explainedByF0 (double frequency) const
{
    for (int i = 0; i < f0Count; ++i)
        if (onHarmonic (frequency, f0s[(std::size_t) i], kExplainHarmonics))
            return true;
    return false;
}

void ResonanceDetector::maskLobe (int bin)
{
    // The main lobe of an explained partial: at least the window's main-lobe half width, then onwards
    // while the level keeps falling (a broadened lobe), at most kMaxMaskBins.
    auto extent = [&] (int dir) {
        int j = bin;
        for (int step = 0; step < kMaxMaskBins; ++step)
        {
            const int next = j + dir;
            if (next < 0 || next > n || (step >= kMinMaskBins && levelDb[(std::size_t) next] > levelDb[(std::size_t) j]))
                break;
            j = next;
        }
        return j;
    };
    const int lo = extent (-1), hi = extent (+1);
    for (int k = lo; k <= hi; ++k)
        mask[(std::size_t) k] = 1;
}

void ResonanceDetector::updateTracks (bool activeFrame, double f0)
{
    const bool tonal = f0 > 0.0;
    std::array<bool, kMaxTracks> matched {};
    // Each lit long-term peak goes to the nearest live track within 25 cents (or starts a new one).
    for (const auto& p : peaks)
    {
        int bestTrack = -1;
        double bestDist = 25.0;
        for (int t = 0; t < kMaxTracks; ++t)
            if (tracks[(std::size_t) t].alive && ! matched[(std::size_t) t])
            {
                const double d = std::abs (cents (p.frequency, tracks[(std::size_t) t].frequency));
                if (d <= bestDist)
                {
                    bestDist = d;
                    bestTrack = t;
                }
            }
        if (bestTrack < 0)
            for (int t = 0; t < kMaxTracks; ++t)
                if (! tracks[(std::size_t) t].alive)
                {
                    tracks[(std::size_t) t] = {};
                    tracks[(std::size_t) t].alive = true;
                    tracks[(std::size_t) t].frequency = p.frequency;
                    tracks[(std::size_t) t].referenceHz = p.frequency;
                    bestTrack = t;
                    break;
                }
        if (bestTrack < 0)
            continue; // all tracks busy: the weakest peaks are dropped
        auto& tr = tracks[(std::size_t) bestTrack];
        matched[(std::size_t) bestTrack] = true;
        const double c = cents (p.frequency, tr.referenceHz);
        tr.frequency = p.frequency;
        tr.sumCents += c;
        tr.sumCents2 += c * c;
        tr.sumProminence += p.prominence;
        // Window broadening removed in quadrature, with the window's own width at the same depth
        // (near its top the main lobe is close to a Gaussian: width ~ sqrt(depth / 3 dB)).
        const double bMeas = p.width, bWin = windowWidthHz * std::sqrt (std::max (0.5 * p.prominence, 0.5) / 3.0);
        const double b = std::sqrt (std::max (bMeas * bMeas - bWin * bWin, 0.25 * bWin * bWin));
        tr.sumQ += p.frequency / b;
        tr.sumBandwidth += b;
        tr.qLowerBound += bMeas <= 1.2 * bWin ? 1 : 0;
        ++tr.hits;
        ++tr.detections;
        tr.misses = 0;
        tr.explained += p.explained ? 1 : 0;
        if (tonal)
        {
            ++tr.tonalFrames;
            const int cls = ((int) std::lround (12.0 * std::log2 (f0 / 440.0)) % 12 + 12) % 12;
            tr.f0Classes[(std::size_t) cls] = true;
        }
        tr.recent = tr.recent * leak + 1.0;
        tr.recentFrames = tr.recentFrames * leak + 1.0;
        if (tr.hits >= 3)
            tr.confirmed = true;
    }
    for (int t = 0; t < kMaxTracks; ++t)
    {
        auto& tr = tracks[(std::size_t) t];
        if (! tr.alive || matched[(std::size_t) t])
            continue;
        if (activeFrame)
        {
            tr.recentFrames = tr.recentFrames * leak + 1.0; // an active frame without this peak
            tr.recent *= leak;
        }
        if (++tr.misses > 5 && tr.recent < 0.5)
            tr.alive = false;
        tr.hits = 0; // hits count consecutive detections
    }
}

std::vector<ResonanceDetector::Candidate> ResonanceDetector::candidates (int maxCount) const
{
    std::vector<Candidate> out;
    for (const auto& tr : tracks)
    {
        if (! tr.alive || ! tr.confirmed || tr.detections < 3)
            continue;
        Candidate c;
        const double d = (double) tr.detections;
        const double meanCents = tr.sumCents / d;
        const double sdCents = std::sqrt (std::max (0.0, tr.sumCents2 / d - meanCents * meanCents));
        c.frequency = tr.referenceHz * std::exp2 (meanCents / 1200.0);
        c.prominenceDb = tr.sumProminence / d;
        c.q = tr.sumQ / d;
        c.qIsLowerBound = tr.qLowerBound * 2 > tr.detections;
        c.sProminence = logistic ((c.prominenceDb - 4.5) / 1.5);
        c.sPersistence = tr.recentFrames > 0.0 ? clamp01 (tr.recent / tr.recentFrames) : 0.0;
        // Stability relative to the resonance's own bandwidth: a broad resonance whose long-term peak
        // wobbles within its width is steady; a peak that wanders by more than a quarter of it is not.
        const double sdHz = c.frequency * (std::exp2 (sdCents / 1200.0) - 1.0);
        const double scale = 0.25 * std::max (tr.sumBandwidth / d, 1.0e-6);
        c.sStability = std::exp (-(sdHz / scale) * (sdHz / scale));
        c.sHarmonic = 1.0 - (double) tr.explained / d;
        int classes = 0;
        for (bool b : tr.f0Classes)
            classes += b ? 1 : 0;
        c.sCrossNote = (double) tr.tonalFrames / d < 0.2 ? 1.0 : std::min (1.0, classes / 3.0);
        c.confidence = c.sProminence * c.sPersistence * c.sStability * c.sHarmonic * c.sCrossNote;
        c.suggestedCutDb = -std::min (std::max (c.prominenceDb - 3.0, 0.0), 12.0);
        c.q = std::clamp (c.q, 2.0, 30.0);
        out.push_back (c);
    }
    envelopeCandidates (out);
    std::sort (out.begin(), out.end(), [] (const Candidate& a, const Candidate& b) { return a.confidence > b.confidence; });
    // One candidate per resonance: the fine structure of the long-term spectrum can leave several local
    // maxima (tracks) on one resonance hill; a candidate within half the bandwidth (at least 1/24 octave)
    // of a stronger one is the same resonance and is dropped.
    std::vector<Candidate> kept;
    for (const auto& c : out)
    {
        bool same = false;
        for (const auto& k : kept)
        {
            const double reach = std::max (0.5 * k.frequency / k.q, k.frequency * (std::exp2 (1.0 / 24.0) - 1.0));
            same = same || std::abs (c.frequency - k.frequency) <= reach;
        }
        if (! same)
            kept.push_back (c);
        if ((int) kept.size() >= maxCount)
            break;
    }
    return kept;
}

} // namespace zygote::eq::dsp
