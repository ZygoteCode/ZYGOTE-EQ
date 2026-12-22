#include "DSP/Dynamics/DynamicFaders.h"

#include "DSP/Core/Denormals.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Core/SimdDot.h"
#include "DSP/Filters/BiquadDesign.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    constexpr double kSilenceDb = -120.0;
    constexpr double kSlowSeconds = 3.0;

    double clamp01 (double v) noexcept
    {
        return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
    }

    double coefficient (double seconds, double rate) noexcept
    {
        return std::exp (-1.0 / (std::max (seconds, 1.0e-6) * rate));
    }
} // namespace

double DynamicFaders::bandQ (LayoutId layout) noexcept
{
    const double n = bandLayout (layout).octavesPerBand;
    const double r = std::exp2 (n);
    return std::sqrt (r) / (r - 1.0);
}

void DynamicFaders::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    kernel = simd::hasAvx2() ? &dynamicKernelAvx2 : &dynamicKernelScalar; // identical results
    configured = false;
    reset();
}

void DynamicFaders::reset() noexcept
{
    for (int i = 0; i < DynamicBank::kSlots; ++i)
    {
        bank.s1[i] = bank.s2[i] = bank.env[i] = bank.slow[i] = 0.0;
        bank.kNow[i] = bank.kStep[i] = 0.0;
        for (int lane = 0; lane < kLanes; ++lane)
            bank.t1[lane][i] = bank.t2[lane][i] = 0.0;
    }
    primed.fill (false);
    gain.fill (0.0);
    level.fill (kSilenceDb);
    kTarget.fill (0.0);
    active = false;
}

void DynamicFaders::wake() noexcept
{
    // Coming out of idle: every state starts clean (nothing ran while idle).
    reset();
    active = true;
}

void DynamicFaders::design() noexcept
{
    const auto& bl = bandLayout (layoutId);
    numBands = bl.numBands;
    groups = (numBands + 3) / 4;
    neighbour = std::max (1, (int) std::lround (1.0 / bl.octavesPerBand));
    const double q = bandQ (layoutId), detectorQ = 2.0 * q;
    for (int k = 0; k < DynamicBank::kSlots; ++k)
    {
        if (k >= numBands)
        {
            // Unused slots: zero coefficients, so their states and outputs stay at zero.
            bank.b0[k] = bank.b1[k] = bank.b2[k] = bank.a1[k] = bank.a2[k] = bank.aEnv[k] = 0.0;
            bank.c1[k] = bank.c2[k] = bank.c3[k] = bank.m0[k] = bank.m1[k] = bank.m2[k] = 0.0;
            continue;
        }
        const double f = std::min (bl.centreHz[(std::size_t) k], 0.45 * fs);
        const auto d = design::bandPassMatched (f, detectorQ, fs);
        bank.b0[k] = d.b0;
        bank.b1[k] = d.b1;
        bank.b2[k] = d.b2;
        bank.a1[k] = d.a1;
        bank.a2[k] = d.a2;
        bank.aEnv[k] = coefficient (std::clamp (8.0 * detectorQ / f, 0.005, 0.5), fs);
        const auto svf = SvfCoefficients::fromBiquad (design::bandPassMatchedZeroPhase (f, q, fs));
        bank.c1[k] = svf.c1;
        bank.c2[k] = svf.c2;
        bank.c3[k] = svf.c3;
        bank.m0[k] = svf.m0;
        bank.m1[k] = svf.m1;
        bank.m2[k] = svf.m2;
        // Attack, at the tick rate, never faster than the band filter itself (Q / (pi f)).
        aAttack[(std::size_t) k] = coefficient (std::max (settings.attackMs * 1.0e-3, q / (kPi * f)) / kInterval, fs);
    }
    aRelease = coefficient (std::max (settings.releaseMs * 1.0e-3, 1.0e-3) / kInterval, fs);
    aSlow = coefficient (kSlowSeconds, fs);
}

void DynamicFaders::configure (LayoutId layout, const DynamicSettings& s, const std::array<double, kMaxBands>& rangesDb) noexcept
{
    const bool structure = ! configured || layout != layoutId;
    const bool timing = s.attackMs != settings.attackMs || s.releaseMs != settings.releaseMs;
    settings = s;
    layoutId = layout;
    if (structure)
    {
        reset();
        design();
        configured = true;
    }
    else if (timing)
        design(); // coefficients only; the states stay (same centres and Q)
    enabled = s.enabled;
    bool anyRange = false;
    for (int k = 0; k < kMaxBands; ++k)
    {
        range[(std::size_t) k] = (enabled && k < numBands) ? rangesDb[(std::size_t) k] : 0.0;
        anyRange = anyRange || range[(std::size_t) k] != 0.0;
    }
    if (! active && anyRange)
        wake();
}

void DynamicFaders::tick() noexcept
{
    if (! active)
        return;
    const double knee = 6.0 / std::clamp (settings.sensitivity, 0.25, 4.0);
    bool any = false;
    for (int k = 0; k < numBands; ++k)
    {
        const auto i = (std::size_t) k;
        const double p = std::max (bank.env[k], 1.0e-20);
        const double absolute = 10.0 * std::log10 (p);
        double l = absolute;
        if (settings.detection == DynamicDetection::Relative)
        {
            const int lo = k - neighbour, hi = k + neighbour;
            double sum = 0.0;
            int count = 0;
            if (lo >= 0)
            {
                sum += bank.env[lo];
                ++count;
            }
            if (hi < numBands)
            {
                sum += bank.env[hi];
                ++count;
            }
            l -= 10.0 * std::log10 (std::max (sum / std::max (1, count), 1.0e-20));
        }
        else if (settings.detection == DynamicDetection::Temporal)
        {
            if (! primed[i] && bank.env[k] > 1.0e-12)
            {
                bank.slow[k] = bank.env[k]; // start the long-term level from the first measured level
                primed[i] = true;
            }
            l -= 10.0 * std::log10 (std::max (bank.slow[k], 1.0e-20));
        }
        level[i] = l;

        const double r = range[i];
        const double target = (r != 0.0 && absolute > kSilenceDb) ? r * clamp01 ((l - settings.thresholdDb) / knee) : 0.0;
        const double a = std::abs (target) > std::abs (gain[i]) ? aAttack[i] : aRelease;
        gain[i] = target + a * (gain[i] - target);
        if (target == 0.0 && std::abs (gain[i]) < 1.0e-4)
            gain[i] = 0.0;
        bank.kNow[k] = kTarget[i]; // the previous ramp has ended: land on it exactly
        kTarget[i] = gain[i] == 0.0 ? 0.0 : std::pow (10.0, gain[i] / 20.0) - 1.0;
        bank.kStep[k] = (kTarget[i] - bank.kNow[k]) / kInterval;
        any = any || r != 0.0 || kTarget[i] != 0.0 || bank.kNow[k] != 0.0;
    }
    if (! any)
        active = false; // nothing to do and everything released: idle (states restart clean on waking)
}

void DynamicFaders::process (double det, double* lanes, int numLanes) noexcept
{
    kernel (bank, groups, aSlow, sanitise (det), lanes, std::min (numLanes, kLanes));
}

} // namespace zygote::eq::dsp
