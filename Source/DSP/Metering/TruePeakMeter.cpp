#include "DSP/Metering/TruePeakMeter.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }
} // namespace

TruePeakMeter::TruePeakMeter()
{
    constexpr int length = kPhases * kTapsPerPhase;
    constexpr double beta = 8.0;
    const double centre = 0.5 * (length - 1);
    std::array<double, length> h {};
    for (int i = 0; i < length; ++i)
    {
        const double t = ((double) i - centre) / kPhases; // in input samples
        const double sinc = std::abs (t) < 1.0e-12 ? 1.0 : std::sin (kPi * t) / (kPi * t);
        const double r = ((double) i - centre) / centre;
        h[(std::size_t) i] = sinc * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
    }
    for (int p = 0; p < kPhases; ++p)
    {
        double sum = 0.0;
        for (int k = 0; k < kTapsPerPhase; ++k)
            sum += h[(std::size_t) (k * kPhases + p)];
        // Reversed, so the dot product runs over the history in time order (oldest first).
        for (int k = 0; k < kTapsPerPhase; ++k)
            coefficients[(std::size_t) p][(std::size_t) (kTapsPerPhase - 1 - k)] = h[(std::size_t) (k * kPhases + p)] / sum;
    }
    dot = simd::bestDot();
    reset();
}

void TruePeakMeter::reset() noexcept
{
    for (auto& h : history)
        h.fill (0.0);
    write = 0;
    peak = 0.0f;
}

void TruePeakMeter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    const int C = std::min (numChannels, kMaxChannels);
    double m = peak;
    for (int n = 0; n < numSamples; ++n)
    {
        for (int c = 0; c < C; ++c)
        {
            auto& h = history[(std::size_t) c];
            const double x = sanitise ((double) channels[c][n]);
            // Doubled ring: the last kTapsPerPhase samples are always contiguous at h[write + 1 ..].
            h[(std::size_t) write] = x;
            h[(std::size_t) (write + kTapsPerPhase)] = x;
            const double* recent = h.data() + write + 1;
            for (int p = 0; p < kPhases; ++p)
                m = std::max (m, std::abs (dot (coefficients[(std::size_t) p].data(), recent, kTapsPerPhase)));
        }
        write = (write + 1) % kTapsPerPhase;
    }
    peak = (float) m;
}

float TruePeakMeter::take() noexcept
{
    const float p = peak;
    peak = 0.0f;
    return p;
}

} // namespace zygote::eq::dsp
