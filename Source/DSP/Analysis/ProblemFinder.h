#pragma once

#include "DSP/Core/Fft.h"

#include <array>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Spectral Problem Finder (docs/MATHEMATICAL_MODEL.md section 9.5).

    Deterministic analysis of the long-term spectrum of the input against the programme's own
    spectral trend. It never compares the programme with a "correct" curve: it reports regions where
    energy departs from the overall tilt of the same material, says by how much (measured), explains
    what that region usually sounds like and suggests a starting move. A finding is a reason to
    listen, not a verdict (a bass instrument is supposed to be strong in the bass).

      spectrum   Hann frames of N samples (about 5.9 Hz bins), hop N/2; frames quieter than -70 dBFS
                 are skipped; power per 1/3-octave band (IEC 61260 base-10 centres, 20 Hz .. 20 kHz)
                 with each bin weighted by its overlap with the band (exact for narrow low bands),
                 averaged with a leaky integrator of 10 s.
      trend      Theil-Sen line of the band levels (dB) against log2 f over 50 Hz .. 12.5 kHz: median of
                 the pairwise slopes, median intercept. For each region the line is fitted without the
                 region and one guard band on either side, so a broad feature cannot bend the line it is
                 measured against, then once more without the bands 3 dB away from that line (other
                 features would tilt it, which matters most where it is extrapolated).
      deviation  D_b = L_b - line_b; a region's deviation is the mean D_b over its bands.
      findings   eight regions (rumble 20-40 Hz, boom 50-125, mud 160-400, boxiness 500-1000,
                 honk 1250-2000, harshness 2500-5000, sibilance 6300-10000, air 12500-20000) with an
                 excess threshold, and three deficits (thin, dull, no air); plus single bands standing
                 4 dB above both neighbours (narrow emphasis). A finding needs |D| >= threshold;
                 confidence = smoothstep(|D|, threshold - 1.5 dB, threshold + 2.5 dB) (0.32 at the
                 threshold, 1 at 2.5 dB beyond) x min(1, analysed seconds / 10).

    The thresholds are design choices documented with the model; they are not calibrated listening
    thresholds. Not thread-safe: the caller serialises push() and findings(). */
class ProblemFinder
{
public:
    static constexpr int kBands = 31;

    enum class Kind : int
    {
        Rumble = 0,
        Boom,
        Mud,
        Boxiness,
        Honk,
        Harshness,
        Sibilance,
        Brittle,
        Thin,
        Dull,
        NoAir,
        NarrowPeak,
        Count
    };

    struct Finding
    {
        Kind kind = Kind::Mud;
        double lowHz = 0.0, highHz = 0.0, centreHz = 0.0;
        double deviationDb = 0.0;    // measured, relative to the programme's trend
        double confidence = 0.0;     // 0 .. 1
        const char* title = "";
        const char* explanation = "";
        const char* suggestion = "";
    };

    void prepare (double sampleRate);
    void reset();

    /** Feeds mono samples; returns the number of analysed frames. */
    int push (const float* samples, int count);

    /** Findings with confidence >= minConfidence, strongest first. */
    [[nodiscard]] std::vector<Finding> findings (double minConfidence = 0.25) const;

    [[nodiscard]] double analysedSeconds() const noexcept { return analysed; }
    [[nodiscard]] double trendSlopeDbPerOctave() const noexcept { return slope; }
    /** Long-term band levels (dB) and the trend at the band centres, refreshed by findings(). */
    [[nodiscard]] const std::array<double, kBands>& bandLevelsDb() const noexcept { return levelDb; }
    [[nodiscard]] const std::array<double, kBands>& trendDb() const noexcept { return trend; }
    [[nodiscard]] static double bandCentreHz (int band) noexcept;

private:
    void analyseFrame();
    void fitTrend() const;
    void fitLine (double excludeLo, double excludeHi, double& outSlope, double& outIntercept) const;

    double fs = 48000.0;
    int n = 8192, hop = 4096;
    std::unique_ptr<RealFft> fft;
    std::vector<double> window, ring, frame;
    std::vector<std::complex<double>> bins;
    std::array<int, kBands> binLo {}, binHi {};
    std::array<std::vector<double>, kBands> binWeight;
    std::array<double, kBands> power {};
    int writePos = 0, sinceFrame = 0;
    double leak = 0.0, analysed = 0.0, weight = 0.0;

    mutable std::array<double, kBands> levelDb {}, trend {};
    mutable double slope = 0.0, intercept = 0.0;
};

} // namespace zygote::eq::dsp
