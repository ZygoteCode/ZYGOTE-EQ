#include "DSP/ZPBA/Stability.h"

#include "DSP/GainCompensation/GainCompensator.h"

#include <algorithm>

namespace zygote::eq::dsp
{
StabilityReport analyseStability (const EqDesign& design, const EqParameters& p, double thresholdDb) noexcept
{
    StabilityReport r;
    const double fs = design.sampleRate;
    const auto& layout = bandLayout (p.layout);
    const double scale = std::clamp (p.scale, 0.0, 2.0);
    const auto& g = p.activeGains();
    r.sliderMaxDb = -1.0e9;
    for (int b = 0; b < layout.numBands; ++b)
        r.sliderMaxDb = std::max (r.sliderMaxDb, std::clamp (g[(std::size_t) b], -kMaxSliderDb, kMaxSliderDb) * scale);

    constexpr int kPerOctave = 48;
    constexpr int kMerge = kPerOctave / 6;
    const double fHi = std::min (20000.0, 0.45 * fs);
    const int points = (int) std::floor (std::log2 (fHi / 20.0) * kPerOctave) + 1;
    struct Candidate
    {
        int index;
        StabilityReport::Peak peak;
    };
    std::array<Candidate, 64> found {};
    int numFound = 0;
    double ePrev2 = 0.0, ePrev = 0.0, lPrev = 0.0;
    r.curveMaxDb = -1.0e9;
    r.curveMinDb = 1.0e9;
    r.maxExcessDb = -1.0e9;
    for (int i = 0; i < points; ++i)
    {
        const double f = 20.0 * std::pow (2.0, (double) i / kPerOctave);
        const double whole = design.magnitudeDb (f, fs);
        if (whole > r.curveMaxDb)
        {
            r.curveMaxDb = whole;
            r.curveMaxHz = f;
        }
        if (whole < r.curveMinDb)
        {
            r.curveMinDb = whole;
            r.curveMinHz = f;
        }
        const double level = design.bandsMagnitudeDb (f, fs);
        const double e = level - targetCurveDb (p, f);
        r.maxExcessDb = std::max (r.maxExcessDb, e);
        // A local maximum at i - 1 (plateaus count once, at their first point).
        if (i >= 2 && ePrev > thresholdDb && ePrev >= ePrev2 && ePrev > e)
        {
            const StabilityReport::Peak peak { 20.0 * std::pow (2.0, (double) (i - 1) / kPerOctave), ePrev, lPrev };
            if (numFound > 0 && (i - 1) - found[(std::size_t) numFound - 1].index < kMerge)
            {
                if (peak.excessDb > found[(std::size_t) numFound - 1].peak.excessDb)
                    found[(std::size_t) numFound - 1] = { i - 1, peak };
            }
            else if (numFound < (int) found.size())
                found[(std::size_t) numFound++] = { i - 1, peak };
        }
        ePrev2 = ePrev;
        ePrev = e;
        lPrev = level;
    }
    std::sort (found.begin(), found.begin() + numFound,
               [] (const Candidate& a, const Candidate& b) { return a.peak.excessDb > b.peak.excessDb; });
    r.numPeaks = std::min (numFound, StabilityReport::kMaxPeaks);
    for (int k = 0; k < r.numPeaks; ++k)
        r.peaks[(std::size_t) k] = found[(std::size_t) k].peak;
    return r;
}

double levelChangeDb (const EqDesign& design, const double* bandLevelsDb, const double* centresHz, int numBands) noexcept
{
    const double fs = design.sampleRate;
    double num = 0.0, den = 0.0;
    for (int b = 0; b < numBands; ++b)
    {
        const double fc = centresHz[b];
        if (fc * std::pow (2.0, 1.0 / 9.0) > 0.45 * fs || ! (bandLevelsDb[b] > -150.0))
            continue;
        const double power = std::pow (10.0, bandLevelsDb[b] / 10.0);
        double h2 = 0.0;
        for (double k : { -1.0, 0.0, 1.0 })
        {
            const double f = fc * std::pow (2.0, k / 9.0);
            const double s = std::sin (kPi * f / fs);
            h2 += design.magnitudeSquared (s * s) / 3.0;
        }
        num += power * h2;
        den += power;
    }
    return den > 0.0 ? 10.0 * std::log10 (std::max (num, 1.0e-300) / den) : 0.0;
}

double referenceLevelChangeDb (const EqDesign& design) noexcept
{
    GainCompensator gc;
    gc.prepare (design.sampleRate);
    gc.setMode (GainCompensator::Mode::Curve, false);
    gc.setDesign (design);
    return gc.predictedChangeDb();
}

} // namespace zygote::eq::dsp