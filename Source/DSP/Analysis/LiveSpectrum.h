#pragma once

#include "DSP/Core/Fft.h"

#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace zygote::eq::dsp
{
/** The moving spectrum of the graph (docs/GRAPH_EQ.md section 5): a new measurement for every picture, not
    a picture that moves between a few measurements.

    Every update() transforms the most recent samples with three Hann windows, N for the lows, N/2 for the mids
    and N/4 for the highs (the time a window needs shrinks where the ear and the music are fast), and reads each
    display frequency from the band around it: the power inside f 2^(+-b/2), at least three bins wide, divided by
    the noise bandwidth of the window. So a full-scale sine reads 0 dB at every frequency and noise reads the same
    whatever the window, and the three transforms join without a step (cross-faded over half an octave).
    Rise in about 12 ms, linear fall in dB per second, a peak line that waits a second before it falls.

    Not for the audio thread: the thread that draws pushes and updates. */
class LiveSpectrum
{
public:
    struct Settings
    {
        int order = 13;                   // log2 of N at 44.1 - 48 kHz (scaled with the rate): 11 .. 15
        double smoothingOctaves = 1.0 / 12.0;
        double fallDbPerSecond = 30.0;
        bool operator== (const Settings&) const = default;
    };
    static constexpr double kFloorDb = -140.0;

    void configure (double sampleRate, const Settings& s);
    void setFrequencies (const std::vector<float>& hz);
    void reset() noexcept;
    [[nodiscard]] const Settings& getSettings() const noexcept { return settings; }
    [[nodiscard]] double sampleRate() const noexcept { return fs; }

    void push (const float* samples, int count) noexcept;
    /** dt: seconds since the last call. A transform runs at most every minInterval seconds and only on new samples. */
    void update (double dt, double minInterval = 1.0 / 150.0) noexcept;

    /** dB at the display frequencies: smoothed level and held peaks. */
    [[nodiscard]] const std::vector<float>& levels() const noexcept { return level; }
    [[nodiscard]] const std::vector<float>& peaks() const noexcept { return peak; }
    /** Something above the floor is shown (the picture still moves). */
    [[nodiscard]] bool isAlive() const noexcept { return alive; }

private:
    struct Window
    {
        int n = 0;
        std::unique_ptr<RealFft> fft;
        std::vector<double> window, frame, cumulated; // cumulated[k]: power of the bins below k
        std::vector<std::complex<double>> bins;
        double normalisation = 1.0;
    };
    struct Read // how a display frequency reads the transforms
    {
        float lo[2] {}, hi[2] {}; // band edges in bins of the two windows
        int first = 0;            // window index; the second one is first + 1
        float mix = 0.0f;         // share of the second one
    };

    void transform (Window& w) noexcept;
    [[nodiscard]] static double bandPower (const Window& w, float lo, float hi) noexcept;
    void layout();

    double fs = 48000.0;
    Settings settings;
    std::array<Window, 3> windows;
    std::vector<double> ring;
    std::size_t writeAt = 0;
    int fresh = 0;
    double sinceTransform = 1.0;
    bool alive = false;
    std::vector<float> frequencies, level, peak, target, hold;
    std::vector<Read> reads;
};

} // namespace zygote::eq::dsp
