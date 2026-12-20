#include "DSP/Analysis/ProblemFinder.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kLeakSeconds = 10.0;
    constexpr double kFullConfidenceSeconds = 10.0;
    constexpr double kMinAnalysedSeconds = 3.0;

    struct Region
    {
        ProblemFinder::Kind kind;
        double lo, hi;          // Hz (band centres included)
        double threshold;       // dB; positive: excess, negative: deficit
        const char* title;
        const char* explanation;
        const char* suggestion;
    };

    // Region names are mixing conventions; sources place them differently (up to an octave), and the
    // explanations say so where it matters.
    const Region kRegions[] = {
        { ProblemFinder::Kind::Rumble, 20.0, 40.0, 6.0, "Low-frequency rumble",
          "Energy below 40 Hz well above the programme's trend: handling noise, air conditioning, traffic or stage rumble "
          "that eats headroom and is barely audible on most systems.",
          "Try the high-pass filter at 30-40 Hz (12-24 dB/oct) and compare." },
        { ProblemFinder::Kind::Boom, 50.0, 125.0, 4.0, "Boomy low end",
          "The 50-125 Hz region stands above the overall tilt: often room modes, proximity effect or a resonant body. "
          "It may be intended for bass-heavy material.",
          "Try a cut of 2-3 dB around the centre of the region with a wide band (one octave)." },
        { ProblemFinder::Kind::Mud, 160.0, 400.0, 3.0, "Muddy low mids",
          "Excess energy around 160-400 Hz, the region usually called \"mud\": it blurs definition and masks other parts.",
          "Try a cut of 2-3 dB around the centre of the region (about two-thirds of an octave wide)." },
        { ProblemFinder::Kind::Boxiness, 500.0, 1000.0, 3.0, "Boxy midrange",
          "The 500 Hz - 1 kHz region stands out: a \"boxy\" or cupped colour, typical of small rooms and close miking.",
          "Try a narrow-to-medium cut of 2-3 dB at the centre of the region and listen for openness." },
        { ProblemFinder::Kind::Honk, 1250.0, 2000.0, 3.0, "Honky / nasal upper mids",
          "Excess around 1.25-2 kHz: a honky or nasal quality on voices and horns.",
          "Try a cut of 1.5-3 dB; avoid going too wide or the sound loses presence." },
        { ProblemFinder::Kind::Harshness, 2500.0, 5000.0, 3.0, "Harsh upper midrange",
          "The 2.5-5 kHz region, where hearing is most sensitive, stands above the trend: listening fatigue and edginess.",
          "Try a cut of 1.5-3 dB, or an adaptive band so it only acts when the region gets loud." },
        { ProblemFinder::Kind::Sibilance, 6300.0, 10000.0, 4.0, "Sibilance / splashiness",
          "Excess around 6.3-10 kHz: sharp \"s\" sounds on voices or splashy cymbals.",
          "An adaptive band (relative mode, cut) acts only on the loud moments; a static cut also dulls the rest." },
        { ProblemFinder::Kind::Brittle, 12500.0, 20000.0, 4.0, "Brittle top end",
          "The top octave stands above the trend: brittle, hissy or over-brightened.",
          "Try a gentle high shelf cut or the low-pass filter above 16 kHz." },
        { ProblemFinder::Kind::Thin, 50.0, 250.0, -5.0, "Thin low end",
          "Little energy at 50-250 Hz compared with the overall tilt: the sound lacks body or warmth (or a high-pass is set high).",
          "Check the high-pass setting first; a gentle boost of 1-3 dB around 100-200 Hz adds body." },
        { ProblemFinder::Kind::Dull, 2500.0, 8000.0, -5.0, "Dull / muffled",
          "Little energy at 2.5-8 kHz compared with the trend: reduced clarity and intelligibility.",
          "Try a broad boost of 1-3 dB around 3-5 kHz and compare at matched loudness." },
        { ProblemFinder::Kind::NoAir, 12500.0, 20000.0, -6.0, "Lack of air",
          "The top octave falls well below the trend: the sound may feel closed (or the source is band-limited).",
          "A gentle high shelf of 1-3 dB from about 10-12 kHz; nothing to recover if the source has no content there." },
    };

    double bandCentre (int b) { return 1000.0 * std::pow (10.0, (b - 17) / 10.0); }
} // namespace

double ProblemFinder::bandCentreHz (int band) noexcept
{
    return bandCentre (band);
}

void ProblemFinder::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    int order = 13;
    while ((1 << order) * 48000.0 < 8192.0 * fs * 0.75 && order < 15)
        ++order;
    n = 1 << order;
    hop = n / 2;
    fft = std::make_unique<RealFft> (order);
    window.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * i / n);
    ring.assign ((std::size_t) n, 0.0);
    frame.assign ((std::size_t) n, 0.0);
    bins.assign ((std::size_t) n / 2 + 1, {});
    const double binHz = fs / n;
    for (int b = 0; b < kBands; ++b)
    {
        // Bin k covers [(k - 1/2), (k + 1/2)] binHz; its weight is the fraction of that interval inside the band.
        const double f = bandCentre (b), lo = f * std::pow (10.0, -0.05) / binHz, hi = f * std::pow (10.0, 0.05) / binHz;
        const int k1 = std::max (1, (int) std::floor (lo + 0.5)), k2 = std::min (n / 2 - 1, (int) std::ceil (hi - 0.5));
        binLo[(std::size_t) b] = k1;
        binHi[(std::size_t) b] = std::max (k1, k2);
        auto& w = binWeight[(std::size_t) b];
        w.assign ((std::size_t) (binHi[(std::size_t) b] - k1 + 1), 0.0);
        for (int k = k1; k <= binHi[(std::size_t) b]; ++k)
            w[(std::size_t) (k - k1)] = std::max (0.0, std::min (hi, k + 0.5) - std::max (lo, k - 0.5));
    }
    leak = std::exp (-(double) hop / (kLeakSeconds * fs));
    reset();
}

void ProblemFinder::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0);
    power.fill (0.0);
    levelDb.fill (kFloorDb);
    trend.fill (kFloorDb);
    writePos = sinceFrame = 0;
    analysed = weight = slope = intercept = 0.0;
}

int ProblemFinder::push (const float* samples, int count)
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

void ProblemFinder::analyseFrame()
{
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = ring[(std::size_t) ((writePos + i) % n)];
        energy += v * v;
        frame[(std::size_t) i] = v * window[(std::size_t) i];
    }
    if (energy / n <= 1.0e-7) // about -70 dBFS: silence and fades do not dilute the estimate
        return;
    fft->forward (frame.data(), bins.data());
    for (int b = 0; b < kBands; ++b)
    {
        if (bandCentre (b) >= 0.45 * fs)
            continue;
        double s = 0.0;
        const auto& w = binWeight[(std::size_t) b];
        for (int k = binLo[(std::size_t) b]; k <= binHi[(std::size_t) b]; ++k)
            s += w[(std::size_t) (k - binLo[(std::size_t) b])] * std::norm (bins[(std::size_t) k]);
        auto& p = power[(std::size_t) b];
        p = s + leak * (p - s);
    }
    weight = 1.0 + leak * (weight - 1.0); // normaliser of the leaky sums (start-up)
    analysed += (double) hop / fs;
}

void ProblemFinder::fitLine (double excludeLo, double excludeHi, double& outSlope, double& outIntercept) const
{
    // Theil-Sen in (log2 f, dB) over 50 Hz .. 12.5 kHz, without the bands in [excludeLo, excludeHi]:
    // median pairwise slope, median intercept.
    std::array<double, kBands> xs {}, ys {};
    int m = 0;
    for (int b = 0; b < kBands; ++b)
    {
        const double f = bandCentre (b);
        if (f >= 49.0 && f <= 12600.0 && f < 0.45 * fs && levelDb[(std::size_t) b] > kFloorDb + 1.0 && ! (f >= excludeLo && f <= excludeHi))
        {
            xs[(std::size_t) m] = std::log2 (f / 1000.0);
            ys[(std::size_t) m] = levelDb[(std::size_t) b];
            ++m;
        }
    }
    if (m < 4)
    {
        outSlope = 0.0;
        outIntercept = m > 0 ? ys[0] : kFloorDb;
        return;
    }
    auto theilSen = [&] (int count, double& s, double& c) {
        std::array<double, kBands * (kBands - 1) / 2> slopes {};
        int k = 0;
        for (int i = 0; i < count; ++i)
            for (int j = i + 1; j < count; ++j)
                slopes[(std::size_t) k++] = (ys[(std::size_t) j] - ys[(std::size_t) i]) / (xs[(std::size_t) j] - xs[(std::size_t) i]);
        std::nth_element (slopes.begin(), slopes.begin() + k / 2, slopes.begin() + k);
        s = slopes[(std::size_t) (k / 2)];
        std::array<double, kBands> offsets {};
        for (int i = 0; i < count; ++i)
            offsets[(std::size_t) i] = ys[(std::size_t) i] - s * xs[(std::size_t) i];
        std::nth_element (offsets.begin(), offsets.begin() + count / 2, offsets.begin() + count);
        c = offsets[(std::size_t) (count / 2)];
    };
    theilSen (m, outSlope, outIntercept);
    // Second pass without the bands more than 3 dB away from the first line (other features in the
    // remaining bands would otherwise tilt the line, which matters most when it is extrapolated).
    int kept = 0;
    for (int i = 0; i < m; ++i)
        if (std::abs (ys[(std::size_t) i] - (outIntercept + outSlope * xs[(std::size_t) i])) <= 3.0)
        {
            xs[(std::size_t) kept] = xs[(std::size_t) i];
            ys[(std::size_t) kept] = ys[(std::size_t) i];
            ++kept;
        }
    if (kept >= 4 && kept < m)
        theilSen (kept, outSlope, outIntercept);
}

void ProblemFinder::fitTrend() const
{
    for (int b = 0; b < kBands; ++b)
        levelDb[(std::size_t) b] = weight > 0.0 && bandCentre (b) < 0.45 * fs ? powerToDb (power[(std::size_t) b] / weight) : kFloorDb;
    fitLine (0.0, 0.0, slope, intercept);
    for (int b = 0; b < kBands; ++b)
        trend[(std::size_t) b] = intercept + slope * std::log2 (bandCentre (b) / 1000.0);
}
std::vector<ProblemFinder::Finding> ProblemFinder::findings (double minConfidence) const
{
    std::vector<Finding> out;
    if (analysed < kMinAnalysedSeconds)
        return out;
    fitTrend();
    const double activity = std::min (1.0, analysed / kFullConfidenceSeconds);
    auto usable = [this] (int b) { return bandCentre (b) < 0.45 * fs && levelDb[(std::size_t) b] > kFloorDb + 1.0; };

    for (const auto& r : kRegions)
    {
        // The trend of everything else (one guard band on either side): a broad feature cannot bend the
        // line it is measured against.
        double s = 0.0, c = 0.0;
        fitLine (r.lo / 1.26, r.hi * 1.26, s, c);
        double sum = 0.0, best = 0.0, bestHz = 0.0;
        int count = 0;
        for (int b = 0; b < kBands; ++b)
        {
            const double f = bandCentre (b);
            if (f < r.lo * 0.99 || f > r.hi * 1.01 || ! usable (b))
                continue;
            const double d = levelDb[(std::size_t) b] - (c + s * std::log2 (f / 1000.0));
            sum += d;
            ++count;
            if ((r.threshold > 0.0 && d > best) || (r.threshold < 0.0 && d < best) || count == 1)
            {
                best = d;
                bestHz = f;
            }
        }
        if (count == 0)
            continue;
        const double mean = sum / count;
        const double excess = r.threshold > 0.0 ? mean : -mean, threshold = std::abs (r.threshold);
        if (excess < threshold)
            continue;
        Finding f;
        f.kind = r.kind;
        f.lowHz = r.lo;
        f.highHz = r.hi;
        f.centreHz = bestHz;
        f.deviationDb = mean;
        f.confidence = smoothstep (excess, threshold - 1.5, threshold + 2.5) * activity;
        f.title = r.title;
        f.explanation = r.explanation;
        f.suggestion = r.suggestion;
        if (f.confidence >= minConfidence)
            out.push_back (f);
    }

    // Narrow emphasis: one band 4 dB above both neighbours (the resonance detector looks closer).
    for (int b = 1; b + 1 < kBands; ++b)
    {
        if (! usable (b - 1) || ! usable (b) || ! usable (b + 1))
            continue;
        const double l = levelDb[(std::size_t) b];
        const double above = std::min (l - levelDb[(std::size_t) (b - 1)], l - levelDb[(std::size_t) (b + 1)]);
        if (above < 4.0)
            continue;
        Finding f;
        f.kind = Kind::NarrowPeak;
        f.centreHz = bandCentre (b);
        f.lowHz = f.centreHz * std::pow (10.0, -0.05);
        f.highHz = f.centreHz * std::pow (10.0, 0.05);
        f.deviationDb = above;
        f.confidence = smoothstep (above, 2.5, 6.5) * activity;
        f.title = "Narrow emphasis";
        f.explanation = "One third-octave band stands at least 4 dB above both neighbours: a resonance, a strong held note or a "
                        "tonal noise (hum, whine). The resonance detector can tell a fixed resonance from note partials.";
        f.suggestion = "Audition the band; if it rings at a fixed frequency, cut it narrowly or use an adaptive band.";
        if (f.confidence >= minConfidence)
            out.push_back (f);
    }
    std::sort (out.begin(), out.end(), [] (const Finding& a, const Finding& b) { return a.confidence > b.confidence; });
    return out;
}

} // namespace zygote::eq::dsp
