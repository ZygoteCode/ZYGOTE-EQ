#include "DSP/Dynamics/DynamicFaders.h"

#include "DSP/Core/Denormals.h"
#include "DSP/Core/MathUtils.h"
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
    configured = false;
    reset();
}

void DynamicFaders::reset() noexcept
{
    s1.fill (0.0);
    s2.fill (0.0);
    env.fill (0.0);
    slow.fill (0.0);
    primed.fill (false);
    gain.fill (0.0);
    level.fill (kSilenceDb);
    kNow.fill (0.0);
    kStep.fill (0.0);
    kTarget.fill (0.0);
    wasRunning.fill (false);
    for (auto& l : as1)
        l.fill (0.0);
    for (auto& l : as2)
        l.fill (0.0);
    numRunning = 0;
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
    neighbour = std::max (1, (int) std::lround (1.0 / bl.octavesPerBand));
    const double q = bandQ (layoutId), detectorQ = 2.0 * q;
    for (int k = 0; k < numBands; ++k)
    {
        const double f = std::min (bl.centreHz[(std::size_t) k], 0.45 * fs);
        const auto d = design::bandPassMatched (f, detectorQ, fs);
        b0[(std::size_t) k] = d.b0;
        b1[(std::size_t) k] = d.b1;
        b2[(std::size_t) k] = d.b2;
        a1[(std::size_t) k] = d.a1;
        a2[(std::size_t) k] = d.a2;
        aEnv[(std::size_t) k] = coefficient (std::clamp (8.0 * detectorQ / f, 0.005, 0.5), fs);
        const auto svf = SvfCoefficients::fromBiquad (design::bandPassMatchedZeroPhase (f, q, fs));
        c1[(std::size_t) k] = svf.c1;
        c2[(std::size_t) k] = svf.c2;
        c3[(std::size_t) k] = svf.c3;
        m0[(std::size_t) k] = svf.m0;
        m1[(std::size_t) k] = svf.m1;
        m2[(std::size_t) k] = svf.m2;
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
    numRunning = 0;
    bool any = false;
    for (int k = 0; k < numBands; ++k)
    {
        const auto i = (std::size_t) k;
        const double p = std::max (env[i], 1.0e-20);
        const double absolute = 10.0 * std::log10 (p);
        double l = absolute;
        if (settings.detection == DynamicDetection::Relative)
        {
            const int lo = k - neighbour, hi = k + neighbour;
            double sum = 0.0;
            int count = 0;
            if (lo >= 0)
            {
                sum += env[(std::size_t) lo];
                ++count;
            }
            if (hi < numBands)
            {
                sum += env[(std::size_t) hi];
                ++count;
            }
            l -= 10.0 * std::log10 (std::max (sum / std::max (1, count), 1.0e-20));
        }
        else if (settings.detection == DynamicDetection::Temporal)
        {
            if (! primed[i] && env[i] > 1.0e-12)
            {
                slow[i] = env[i]; // start the long-term level from the first measured level
                primed[i] = true;
            }
            l -= 10.0 * std::log10 (std::max (slow[i], 1.0e-20));
        }
        level[i] = l;

        const double r = range[i];
        const double target = (r != 0.0 && absolute > kSilenceDb) ? r * clamp01 ((l - settings.thresholdDb) / knee) : 0.0;
        const double a = std::abs (target) > std::abs (gain[i]) ? aAttack[i] : aRelease;
        gain[i] = target + a * (gain[i] - target);
        if (target == 0.0 && std::abs (gain[i]) < 1.0e-4)
            gain[i] = 0.0;
        kNow[i] = kTarget[i]; // the previous ramp has ended: land on it exactly
        kTarget[i] = gain[i] == 0.0 ? 0.0 : std::pow (10.0, gain[i] / 20.0) - 1.0;
        kStep[i] = (kTarget[i] - kNow[i]) / kInterval;
        const bool run = r != 0.0 || kTarget[i] != 0.0 || kNow[i] != 0.0;
        if (run)
        {
            if (! wasRunning[i])
            {
                for (int lane = 0; lane < kLanes; ++lane)
                    as1[(std::size_t) lane][i] = as2[(std::size_t) lane][i] = 0.0; // no stale state from an earlier run
            }
            running[(std::size_t) numRunning++] = k;
            any = true;
        }
        wasRunning[i] = run;
    }
    if (! any)
        active = false; // nothing to do and everything released: idle (states restart clean on waking)
}

void DynamicFaders::process (double det, double* lanes, int numLanes) noexcept
{
    const double v = sanitise (det);
    for (int k = 0; k < numBands; ++k)
    {
        const auto i = (std::size_t) k;
        const double y = b0[i] * v + s1[i];
        s1[i] = b1[i] * v - a1[i] * y + s2[i];
        s2[i] = b2[i] * v - a2[i] * y;
        const double p = y * y;
        env[i] = p + aEnv[i] * (env[i] - p);
        slow[i] = p + aSlow * (slow[i] - p);
    }
    const int L = std::min (numLanes, kLanes);
    for (int lane = 0; lane < L; ++lane)
    {
        const double x = lanes[lane];
        double delta = 0.0;
        for (int j = 0; j < numRunning; ++j)
        {
            const auto i = (std::size_t) running[(std::size_t) j];
            double& t1 = as1[(std::size_t) lane][i];
            double& t2 = as2[(std::size_t) lane][i];
            // Trapezoidal SVF (as Svf::process).
            const double v3 = x - t2;
            const double v1 = c1[i] * t1 + c2[i] * v3;
            const double v2 = t2 + c2[i] * t1 + c3[i] * v3;
            t1 = 2.0 * v1 - t1;
            t2 = 2.0 * v2 - t2;
            const double bp = m0[i] * x + m1[i] * v1 + m2[i] * v2;
            delta += (kNow[i] + kStep[i]) * bp;
        }
        lanes[lane] = x + delta;
    }
    for (int j = 0; j < numRunning; ++j)
    {
        const auto i = (std::size_t) running[(std::size_t) j];
        kNow[i] += kStep[i];
    }
}

} // namespace zygote::eq::dsp
