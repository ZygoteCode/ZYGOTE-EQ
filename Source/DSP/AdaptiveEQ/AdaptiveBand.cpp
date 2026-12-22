#include "DSP/AdaptiveEQ/AdaptiveBand.h"

namespace zygote::eq::dsp
{
void AdaptiveBand::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    design();
    reset();
}

void AdaptiveBand::reset() noexcept
{
    detBand.reset();
    detLow.reset();
    detHigh.reset();
    for (auto& b : audioBand)
        b.reset();
    envBand = envLow = envHigh = lastBand = 0.0;
    gain = 0.0;
    linear = 1.0;
    level = -120.0;
}

void AdaptiveBand::resetAudio (int slot) noexcept
{
    const int s = std::clamp (slot, 0, 1);
    audioBand[(std::size_t) (2 * s)].reset();
    audioBand[(std::size_t) (2 * s + 1)].reset();
}

void AdaptiveBand::setSettings (const Settings& s) noexcept
{
    Settings n = s;
    n.frequency = std::clamp (sanitise (s.frequency), 20.0, 0.45 * fs);
    n.q = std::clamp (sanitise (s.q), 0.5, 20.0);
    n.rangeDb = std::clamp (sanitise (s.rangeDb), 0.0, 24.0);
    n.attackMs = std::clamp (sanitise (s.attackMs), 0.5, 100.0);
    n.releaseMs = std::clamp (sanitise (s.releaseMs), 10.0, 2000.0);
    n.sensitivity = std::clamp (sanitise (s.sensitivity), 0.25, 4.0);
    n.thresholdDb = std::clamp (sanitise (s.thresholdDb), -80.0, 40.0);
    const bool redesign = n.frequency != settings.frequency || n.q != settings.q || n.focused != settings.focused || n.relative != settings.relative;
    settings = n;
    if (redesign)
        design(); // in place: the caller smooths frequency and Q, so the states stay meaningful
    // Attack is not allowed to be shorter than the band filter's own time constant (Q / (pi f)).
    const double minAttack = settings.q / (kPi * settings.frequency);
    const double attack = std::max (settings.attackMs * 1.0e-3, minAttack);
    aAttack = onePoleCoefficient (attack, fs);
    aRelease = onePoleCoefficient (std::max (settings.releaseMs * 1.0e-3, 4.0 * attack), fs);
}

double AdaptiveBand::pinkPower (double q) noexcept
{
    const double a2 = 4.0 * q * q - 1.0;
    if (a2 <= 1.0e-12)
        return 2.0;
    const double a = std::sqrt (a2);
    return 2.0 * std::atan (a) / a;
}

void AdaptiveBand::design() noexcept
{
    const bool focus = settings.focused && settings.relative;
    const double detectorQ = focus ? 2.0 * settings.q : settings.q;
    // Power averaging over about 8 cycles of the detector's bandwidth B = f / Q: the level of band-limited
    // noise measured over T seconds fluctuates with a relative spread of about 1/sqrt(B T), so a fixed
    // short window would trigger narrow low bands on plain noise. 5 ms ... 500 ms.
    aEnv = onePoleCoefficient (std::clamp (8.0 * detectorQ / settings.frequency, 0.005, 0.5), fs);
    // Detector: magnitude-matched band-passes (band shape kept up to Nyquist, phase irrelevant for a level).
    detBand.setCoefficients (design::bandPassMatched (settings.frequency, detectorQ, fs));
    // Flanks spaced by at least the band's own -3 dB bandwidth (2 asinh(1 / 2Q) / ln 2 octaves); focused:
    // twice that and at least an octave, so they stay clear of a resonance's skirts.
    const double bandwidthOctaves = 2.0 * std::asinh (1.0 / (2.0 * settings.q)) / std::log (2.0);
    const double spacing = focus ? std::pow (2.0, std::max (1.0, 2.0 * bandwidthOctaves)) : std::pow (2.0, std::max (0.5, bandwidthOctaves));
    focusCorrectionDb = focus ? 10.0 * std::log10 (pinkPower (settings.q) / pinkPower (detectorQ)) : 0.0;
    detLow.setCoefficients (design::bandPassMatched (std::max (5.0, settings.frequency / spacing), settings.q, fs));
    detHigh.setCoefficients (design::bandPassMatched (std::min (settings.frequency * spacing, 0.45 * fs), settings.q, fs));
    // Audio: exactly 1 at f0 (zero phase), so the parallel form reaches exactly the gain at f0.
    const auto svf = SvfCoefficients::fromBiquad (audioBandPass (settings.frequency, settings.q, fs));
    for (auto& b : audioBand)
        b.setCoefficients (svf);
}

void AdaptiveBand::detect (double x) noexcept
{
    const double v = sanitise (x);
    const double b = detBand.process (v);
    lastBand = b;
    envBand = b * b + aEnv * (envBand - b * b);
    const double absolute = 10.0 * std::log10 (std::max (envBand, 1.0e-20));
    double l = absolute;
    if (settings.relative)
    {
        const double lo = detLow.process (v), hi = detHigh.process (v);
        envLow = lo * lo + aEnv * (envLow - lo * lo);
        envHigh = hi * hi + aEnv * (envHigh - hi * hi);
        l -= 10.0 * std::log10 (std::max (0.5 * (envLow + envHigh), 1.0e-20));
        if (settings.focused)
            l += focusCorrectionDb;
    }
    level = l;

    double target = 0.0;
    if (settings.enabled && settings.rangeDb > 0.0 && absolute > kSilenceDb)
    {
        const double knee = 6.0 / settings.sensitivity;
        target = settings.boost ? settings.rangeDb * clamp01 ((settings.thresholdDb - l) / knee)
                                : -settings.rangeDb * clamp01 ((l - settings.thresholdDb) / knee);
    }
    // Attack = moving away from 0 dB (more action), release = returning.
    const double a = std::abs (target) > std::abs (gain) ? aAttack : aRelease;
    gain = target + a * (gain - target);
    if (target == 0.0 && std::abs (gain) < 1.0e-4)
        gain = 0.0; // lands exactly, so a released band is an exact pass-through again
    linear = dbToAmplitude (gain);
}

double AdaptiveBand::delta (int lane, double x) noexcept
{
    auto& bp = audioBand[(std::size_t) std::clamp (lane, 0, kLanes - 1)];
    const double band = bp.process (x); // always run, so enabling the band is click-free
    return (linear - 1.0) * band;
}

} // namespace zygote::eq::dsp
