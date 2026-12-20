#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/ZPBA/BandLayout.h"

#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** Match EQ analysis (docs/MATHEMATICAL_MODEL.md section 11): long-term average spectra (LTAS) of
    a reference and of the programme, and the curve that moves the programme towards the reference.

    Accumulator: Hann frames of about 0.17 s (8192 samples at 44.1-48 kHz, scaled with the rate),
    hop N/2. Frames whose RMS is below -70 dBFS are skipped, so silence does not dilute the
    average. The power of each frame is gathered into 1/24-octave bands from 16 Hz with fractional
    bin weights, normalised so that the band powers of a frame add up to its mean square: band
    powers do not depend on the sample rate or the frame size, so a reference file at another rate
    compares directly with the programme.

    Match curve: both spectra are smoothed in power over a window of W octaves, D = 10 log10 of
    their ratio, D minus its mean over [low, high] (level-neutral), limited to +-range, multiplied
    by the amount and faded to 0 dB over 1/3 octave outside [low, high]. Sliders: the curve at the
    band centres of a layout, smoothed over at least the layout's band spacing (a narrower detail
    cannot be represented by the sliders and would alias); ZPBA (Precision mode) then realises
    exactly these values at the centres. */
class SpectrumMatcher
{
public:
    static constexpr int kBands = 252; // 1/24 octave from 16 Hz to about 23 kHz
    static constexpr double kLowestHz = 16.0;
    static constexpr int kBandsPerOctave = 24;
    static constexpr double kGateDb = -70.0;

    using Spectrum = std::array<double, kBands>;

    [[nodiscard]] static double bandCentreHz (int band) noexcept;

    /** One long-term average spectrum. push() allocates nothing; prepare() allocates. */
    class Accumulator
    {
    public:
        void prepare (double sampleRate);
        void reset() noexcept;
        void push (const float* mono, int count) noexcept;

        /** Seconds of audio that passed the gate. */
        [[nodiscard]] double seconds() const noexcept { return analysedSeconds; }
        [[nodiscard]] bool hasData() const noexcept { return frames > 0; }
        /** Mean power per band (linear mean square); zeros without data or above Nyquist. */
        [[nodiscard]] Spectrum powers() const noexcept;
        /** Restores a spectrum (saved state) as if `secondsAnalysed` had been analysed. */
        void setPowers (const Spectrum& p, double secondsAnalysed) noexcept;
        [[nodiscard]] double sampleRate() const noexcept { return fs; }

    private:
        void analyseFrame() noexcept;

        double fs = 48000.0;
        int n = 8192, hop = 4096;
        std::unique_ptr<RealFft> fft;
        std::vector<double> window, frame, ring;
        std::vector<std::complex<double>> bins;
        std::array<int, kBands> binLo {}, binHi {};
        std::array<std::vector<double>, kBands> binWeight;
        Spectrum sum {};
        long frames = 0;
        double analysedSeconds = 0.0, normalisation = 1.0, gatePower = 1.0e-7;
        int writePos = 0, sinceFrame = 0, filled = 0;
    };

    struct Settings
    {
        double amount = 1.0;                  // 0 .. 1
        double smoothingOctaves = 1.0 / 3.0;  // power smoothing window
        double rangeDb = 12.0;                // limit of the curve
        double lowHz = 30.0, highHz = 18000.0; // matched range (level alignment and fade)
    };

    /** Power smoothing over a window of octaves (rectangular on the log axis); bands without data stay 0. */
    static Spectrum smoothPower (const Spectrum& p, double octaves) noexcept;
    /** Match curve per band, dB. Bands where either spectrum has no energy read 0 dB. */
    static Spectrum matchCurve (const Spectrum& reference, const Spectrum& source, const Settings& s) noexcept;
    /** A per-band curve at frequency f (linear interpolation on the log axis, flat outside). */
    static double curveAt (const Spectrum& curve, double f) noexcept;
    /** Slider values (dB) for a layout. */
    static void slidersFor (const Spectrum& reference, const Spectrum& source, Settings s, LayoutId layout, double* sliders) noexcept;
};

} // namespace zygote::eq::dsp
