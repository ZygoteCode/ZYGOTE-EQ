#include "DSP/Metering/LoudnessMeter.h"

#include <algorithm>
#include <cmath>

#if defined(_M_X64) || defined(_M_AMD64) || defined(__SSE2__)
 #include <emmintrin.h>
#endif

namespace zygote::eq::dsp
{
std::array<BiquadCoefficients, 2> LoudnessMeter::kWeighting (double sampleRate) noexcept
{
    // Analog prototype of BS.1770 K-weighting as in libebur128 (formulas transcribed in the research
    // note; verified by the tests against the 48 kHz coefficients of the standard).
    std::array<BiquadCoefficients, 2> k {};
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (kPi * f0 / sampleRate);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        k[0] = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (kPi * f0 / sampleRate);
        const double d = 1.0 + K / Q + K * K;
        k[1] = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / d, (1.0 - K / Q + K * K) / d };
    }
    return k;
}

double LoudnessMeter::toLufs (double energy) noexcept
{
    return energy > 0.0 ? -0.691 + 10.0 * std::log10 (energy) : -120.0;
}

void LoudnessMeter::prepare (double sampleRate, int numChannels)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    const auto k = kWeighting (fs);
    for (auto& ch : filters)
    {
        ch[0].setCoefficients (k[0]);
        ch[1].setCoefficients (k[1]);
    }
    subLength = std::max (1, (int) std::lround (0.1 * fs));
    const auto bins = (std::size_t) std::lround ((kHistHigh - kHistLow) / kHistStep) + 1;
    histEnergy.assign (bins, 0.0);
    histCount.assign (bins, 0);
    reset();
}

void LoudnessMeter::reset() noexcept
{
    for (auto& ch : filters)
        for (auto& f : ch)
            f.reset();
    subPos = 0;
    subEnergy = 0.0;
    ring.fill (0.0);
    ringPos = ringCount = 0;
    momentary = shortTerm = maxMomentary = maxShortTerm = integrated = -120.0;
    std::fill (histEnergy.begin(), histEnergy.end(), 0.0);
    std::fill (histCount.begin(), histCount.end(), 0);
}

void LoudnessMeter::setChannelWeights (const double* weights, int count) noexcept
{
    for (int c = 0; c < kMaxChannels; ++c)
        weight[(std::size_t) c] = c < count && weights != nullptr && std::isfinite (weights[c]) ? std::clamp (weights[c], 0.0, 2.0) : 1.0;
}

void LoudnessMeter::process (const float* const* in, int numChannels, int numSamples) noexcept
{
    const int C = std::min ({ numChannels, channels, kMaxChannels });
#if defined(_M_X64) || defined(_M_AMD64) || defined(__SSE2__)
    if (C == 2 && weight[0] == 1.0 && weight[1] == 1.0)
    {
        // Stereo (0.6.0): both channels' K-weighting in one SSE2 register; the same operations in the same
        // order as the scalar loop below, so the readings are identical to the bit.
        const auto& k0 = filters[0][0].coefficients();
        const auto& k1 = filters[0][1].coefficients();
        const __m128d b00 = _mm_set1_pd (k0.b0), b10 = _mm_set1_pd (k0.b1), b20 = _mm_set1_pd (k0.b2);
        const __m128d a10 = _mm_set1_pd (k0.a1), a20 = _mm_set1_pd (k0.a2);
        const __m128d b01 = _mm_set1_pd (k1.b0), b11 = _mm_set1_pd (k1.b1), b21 = _mm_set1_pd (k1.b2);
        const __m128d a11 = _mm_set1_pd (k1.a1), a21 = _mm_set1_pd (k1.a2);
        double l1 = 0.0, l2 = 0.0, r1 = 0.0, r2 = 0.0, m1 = 0.0, m2 = 0.0, n1 = 0.0, n2 = 0.0;
        filters[0][0].getState (l1, l2);
        filters[1][0].getState (r1, r2);
        filters[0][1].getState (m1, m2);
        filters[1][1].getState (n1, n2);
        __m128d s10 = _mm_set_pd (r1, l1), s20 = _mm_set_pd (r2, l2); // lane 0: left
        __m128d s11 = _mm_set_pd (n1, m1), s21 = _mm_set_pd (n2, m2);
        for (int n = 0; n < numSamples; ++n)
        {
            const __m128d x = _mm_set_pd (sanitise ((double) in[1][n]), sanitise ((double) in[0][n]));
            const __m128d y = _mm_add_pd (_mm_mul_pd (b00, x), s10);
            s10 = _mm_add_pd (_mm_sub_pd (_mm_mul_pd (b10, x), _mm_mul_pd (a10, y)), s20);
            s20 = _mm_sub_pd (_mm_mul_pd (b20, x), _mm_mul_pd (a20, y));
            const __m128d z = _mm_add_pd (_mm_mul_pd (b01, y), s11);
            s11 = _mm_add_pd (_mm_sub_pd (_mm_mul_pd (b11, y), _mm_mul_pd (a11, z)), s21);
            s21 = _mm_sub_pd (_mm_mul_pd (b21, y), _mm_mul_pd (a21, z));
            const __m128d e2 = _mm_mul_pd (z, z);
            double lanes[2];
            _mm_storeu_pd (lanes, e2);
            subEnergy += lanes[0] + lanes[1];
            if (++subPos >= subLength)
                endOfSubBlock();
        }
        double st[2];
        _mm_storeu_pd (st, s10); l1 = st[0]; r1 = st[1];
        _mm_storeu_pd (st, s20); l2 = st[0]; r2 = st[1];
        _mm_storeu_pd (st, s11); m1 = st[0]; n1 = st[1];
        _mm_storeu_pd (st, s21); m2 = st[0]; n2 = st[1];
        filters[0][0].setState (l1, l2);
        filters[1][0].setState (r1, r2);
        filters[0][1].setState (m1, m2);
        filters[1][1].setState (n1, n2);
        return;
    }
#endif
    for (int n = 0; n < numSamples; ++n)
    {
        double e = 0.0;
        for (int c = 0; c < C; ++c)
        {
            auto& f = filters[(std::size_t) c];
            const double y = f[1].process (f[0].process (sanitise ((double) in[c][n])));
            e += weight[(std::size_t) c] * (y * y); // BS.1770 channel weight G (1 for left, right, centre)
        }
        subEnergy += e;
        if (++subPos >= subLength)
            endOfSubBlock();
    }
}

void LoudnessMeter::endOfSubBlock() noexcept
{
    ring[(std::size_t) ringPos] = subEnergy / (double) subLength; // mean square (summed over channels)
    ringPos = (ringPos + 1) % (int) ring.size();
    ringCount = std::min (ringCount + 1, (int) ring.size());
    subEnergy = 0.0;
    subPos = 0;

    auto meanOfLast = [this] (int count) {
        double s = 0.0;
        for (int i = 1; i <= count; ++i)
            s += ring[(std::size_t) ((ringPos - i + (int) ring.size()) % (int) ring.size())];
        return s / (double) count;
    };
    if (ringCount >= 4)
    {
        const double blockEnergy = meanOfLast (4);
        momentary = toLufs (blockEnergy);
        maxMomentary = std::max (maxMomentary, momentary);
        if (momentary > kAbsoluteGate)
        {
            const auto bin = (std::size_t) std::clamp ((int) std::floor ((momentary - kHistLow) / kHistStep), 0, (int) histCount.size() - 1);
            histEnergy[bin] += blockEnergy;
            ++histCount[bin];
            integrated = computeIntegrated(); // the only place the histogram changes
        }
    }
    if (ringCount >= 30)
    {
        shortTerm = toLufs (meanOfLast (30));
        maxShortTerm = std::max (maxShortTerm, shortTerm);
    }
}

double LoudnessMeter::computeIntegrated() const noexcept
{
    double energy = 0.0;
    long count = 0;
    for (std::size_t i = 0; i < histCount.size(); ++i)
    {
        energy += histEnergy[i];
        count += histCount[i];
    }
    if (count == 0)
        return -120.0;
    const double relativeThreshold = toLufs (energy / (double) count) + kRelativeGate;
    double gatedEnergy = 0.0;
    long gatedCount = 0;
    for (std::size_t i = 0; i < histCount.size(); ++i)
    {
        const double binLow = kHistLow + kHistStep * (double) i;
        if (binLow + kHistStep <= relativeThreshold)
            continue; // whole bin below the relative gate
        gatedEnergy += histEnergy[i];
        gatedCount += histCount[i];
    }
    return gatedCount > 0 ? toLufs (gatedEnergy / (double) gatedCount) : -120.0;
}

} // namespace zygote::eq::dsp
