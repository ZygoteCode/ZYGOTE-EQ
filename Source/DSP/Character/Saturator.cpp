#include "DSP/Character/Saturator.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::eq::dsp
{
namespace
{
    double powInt (double x, int n) noexcept
    {
        double r = 1.0;
        for (int i = 0; i < n && r != 0.0; ++i)
            r *= x;
        return r;
    }

    /** Elliptic selectivity k and nome q of a half-band with transition t (closed form, series of the nome). */
    void transitionParameters (double t, double& k, double& q) noexcept
    {
        k = std::tan ((1.0 - 2.0 * t) * kPi / 4.0);
        k *= k;
        const double kksqrt = std::pow (1.0 - k * k, 0.25);
        const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
        const double e4 = e * e * e * e;
        q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    }

    /** The fewest sections (at most the maximum) reaching `wantDb` of stop-band attenuation. */
    int sectionsFor (double transition, double wantDb) noexcept
    {
        for (int n = 1; n < HalfBandDesign::kMaxCoefficients; ++n)
            if (HalfBandDesign::attenuationDb (n, transition) >= wantDb)
                return n;
        return HalfBandDesign::kMaxCoefficients;
    }

    constexpr double kWarmBias = 0.25;
    constexpr double kTapeShelfDb = 4.0, kTapeShelfHz = 2000.0;
    constexpr double kFadeSeconds = 0.02, kDriveSeconds = 0.02;
    constexpr double kStopBandDb = 110.0;
} // namespace

HalfBandDesign HalfBandDesign::make (int count, double transition) noexcept
{
    HalfBandDesign d;
    d.count = std::clamp (count, 1, kMaxCoefficients);
    double k = 0.0, q = 0.0;
    transitionParameters (std::clamp (transition, 1.0e-4, 0.4999), k, q);
    const int order = 2 * d.count + 1;
    for (int index = 0; index < d.count; ++index)
    {
        const int c = index + 1;
        double num = 0.0, den = 0.0, term = 0.0;
        int i = 0, sign = 1;
        do
        {
            term = powInt (q, i * (i + 1)) * std::sin ((2 * i + 1) * c * kPi / order) * sign;
            num += term;
            sign = -sign;
            ++i;
        } while (std::abs (term) > 1.0e-100 && i < 64);
        i = 1;
        sign = -1;
        do
        {
            term = powInt (q, i * i) * std::cos (2 * i * c * kPi / order) * sign;
            den += term;
            sign = -sign;
            ++i;
        } while (std::abs (term) > 1.0e-100 && i < 64);
        num *= std::pow (q, 0.25);
        den += 0.5;
        const double ww = num / den, wwsq = ww * ww;
        const double x = std::sqrt ((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        d.coef[(std::size_t) index] = (1.0 - x) / (1.0 + x);
    }
    return d;
}

double HalfBandDesign::attenuationDb (int count, double transition) noexcept
{
    double k = 0.0, q = 0.0;
    transitionParameters (std::clamp (transition, 1.0e-4, 0.4999), k, q);
    const int order = 2 * std::clamp (count, 1, kMaxCoefficients) + 1;
    const double a = 4.0 * std::pow (q, 0.5 * order); // q^order = a^2 / 16
    return -10.0 * std::log10 (a / (1.0 + a));
}

void HalfBandUp::process (double in, double& out0, double& out1) noexcept
{
    double even = in, odd = in;
    const int n = design.count;
    int i = 0;
    for (; i + 1 < n; i += 2)
    {
        const double t0 = (even - y[(std::size_t) i]) * design.coef[(std::size_t) i] + x[(std::size_t) i];
        const double t1 = (odd - y[(std::size_t) i + 1]) * design.coef[(std::size_t) i + 1] + x[(std::size_t) i + 1];
        x[(std::size_t) i] = even;
        x[(std::size_t) i + 1] = odd;
        y[(std::size_t) i] = t0;
        y[(std::size_t) i + 1] = t1;
        even = t0;
        odd = t1;
    }
    if (i < n)
    {
        const double t0 = (even - y[(std::size_t) i]) * design.coef[(std::size_t) i] + x[(std::size_t) i];
        x[(std::size_t) i] = even;
        y[(std::size_t) i] = t0;
        even = t0;
    }
    out0 = even;
    out1 = odd;
}

double HalfBandDown::process (double in0, double in1) noexcept
{
    double a = in1, b = in0; // the later sample runs through the even path
    const int n = design.count;
    int i = 0;
    for (; i + 1 < n; i += 2)
    {
        const double t0 = (a - y[(std::size_t) i]) * design.coef[(std::size_t) i] + x[(std::size_t) i];
        const double t1 = (b - y[(std::size_t) i + 1]) * design.coef[(std::size_t) i + 1] + x[(std::size_t) i + 1];
        x[(std::size_t) i] = a;
        x[(std::size_t) i + 1] = b;
        y[(std::size_t) i] = t0;
        y[(std::size_t) i + 1] = t1;
        a = t0;
        b = t1;
    }
    if (i < n)
    {
        const double t0 = (a - y[(std::size_t) i]) * design.coef[(std::size_t) i] + x[(std::size_t) i];
        x[(std::size_t) i] = a;
        y[(std::size_t) i] = t0;
        a = t0;
    }
    return 0.5 * (a + b);
}

double Saturator::curve (CharacterMode m, double u) noexcept
{
    switch (m)
    {
        case CharacterMode::Subtle: return std::tanh (u);
        case CharacterMode::Warm:
        {
            const double tb = std::tanh (kWarmBias);
            return (std::tanh (u + kWarmBias) - tb) / (1.0 - tb * tb); // unity slope and zero at u = 0
        }
        case CharacterMode::Tape:   return (2.0 / kPi) * std::atan (0.5 * kPi * u);
        case CharacterMode::Clean:
        case CharacterMode::Count:
        default: return u;
    }
}

double Saturator::inputScale (CharacterMode m) noexcept
{
    switch (m)
    {
        case CharacterMode::Subtle: return 0.5;
        case CharacterMode::Warm:
        case CharacterMode::Tape:   return 0.6;
        case CharacterMode::Clean:
        case CharacterMode::Count:
        default: return 1.0;
    }
}

void Saturator::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    stages = fs <= 50000.0 ? 2 : (fs <= 100000.0 ? 1 : 0); // the curve runs at 176.4 kHz or more
    factor = 1 << stages;
    // Each stage passes 0 to 20 kHz (0.43 fs at 44.1 kHz) and stops, at 110 dB, what would fold into that band:
    // stage k runs at 2^(k+1) fs, transition t = 0.5 - edge / (2^k fs).
    const double edge = std::min (20000.0, 0.43 * fs);
    for (int k = 0; k < stages; ++k)
    {
        const double t = 0.5 - edge / (std::ldexp (1.0, k) * fs);
        const auto d = HalfBandDesign::make (sectionsFor (t, kStopBandDb), t);
        for (auto& ch : channels)
        {
            ch.up[(std::size_t) k].setDesign (d);
            ch.down[(std::size_t) k].setDesign (d);
        }
    }
    mixStep = 1.0 / (kFadeSeconds * fs);
    driveCoef = std::exp (-1.0 / (kDriveSeconds * fs));
    dcR = std::exp (-kTwoPi * 1.0 / fs);
    // Tape pre-emphasis: first-order shelf, zero at kTapeShelfHz, pole kTapeShelfDb higher, unity at DC.
    const double wz = kTwoPi * kTapeShelfHz, wp = wz * std::pow (10.0, kTapeShelfDb / 20.0);
    const double K = wz / std::tan (wz / (2.0 * fs)); // bilinear, matched at the zero
    const double g = wp / wz;
    shelfB0 = g * (K + wz) / (K + wp);
    shelfB1 = g * (wz - K) / (K + wp);
    shelfA1 = (wp - K) / (K + wp);
    reset();
}

void Saturator::resetChannel (Channel& ch) noexcept
{
    for (auto& u : ch.up)
        u.reset();
    for (auto& d : ch.down)
        d.reset();
    ch.dcX = ch.dcY = 0.0;
    ch.preX = ch.preY = ch.postX = ch.postY = 0.0;
}

void Saturator::reset() noexcept
{
    for (auto& ch : channels)
        resetChannel (ch);
    mode = pending;
    mix = mode == CharacterMode::Clean ? 0.0 : 1.0;
    drive = pendingDrive;
    scale = inputScale (mode) * drive;
    invScale = 1.0 / scale;
}

void Saturator::set (CharacterMode m, double driveDb) noexcept
{
    const int mi = static_cast<int> (m);
    pending = (mi >= 0 && mi < kNumCharacterModes) ? m : CharacterMode::Clean;
    pendingDrive = std::pow (10.0, std::clamp (std::isfinite (driveDb) ? driveDb : 0.0, 0.0, 24.0) / 20.0);
}

double Saturator::oversampled (Channel& ch, int stage, double x) noexcept
{
    if (stage >= stages)
        return curve (mode, x);
    double a = 0.0, b = 0.0;
    ch.up[(std::size_t) stage].process (x, a, b);
    const double ya = oversampled (ch, stage + 1, a);
    const double yb = oversampled (ch, stage + 1, b);
    return ch.down[(std::size_t) stage].process (ya, yb);
}

double Saturator::shape (Channel& ch, double x) noexcept
{
    double v = x * scale;
    if (mode == CharacterMode::Tape)
    {
        const double e = shelfB0 * v + shelfB1 * ch.preX - shelfA1 * ch.preY;
        ch.preX = v;
        ch.preY = e;
        v = e;
    }
    double y = oversampled (ch, 0, v);
    if (mode == CharacterMode::Tape)
    {
        // De-emphasis: the exact inverse of the shelf, (1 + a1 z^-1) / (b0 + b1 z^-1).
        const double d = (y + shelfA1 * ch.postX - shelfB1 * ch.postY) / shelfB0;
        ch.postX = y;
        ch.postY = d;
        y = d;
    }
    if (mode == CharacterMode::Warm)
    {
        const double d = y - ch.dcX + dcR * ch.dcY; // 1 Hz high-pass: the DC of the asymmetry
        ch.dcX = y;
        ch.dcY = d;
        y = d;
    }
    return y * invScale;
}

void Saturator::process (double& l, double& r, int C) noexcept
{
    if (mode != pending)
    {
        mix = std::max (0.0, mix - mixStep);
        if (mix <= 0.0)
        {
            // Silent: switch the curve, start its filters from rest.
            mode = pending;
            for (auto& ch : channels)
                resetChannel (ch);
        }
    }
    else if (mode != CharacterMode::Clean && mix < 1.0)
        mix = std::min (1.0, mix + mixStep);
    if (mode == CharacterMode::Clean && mix <= 0.0)
        return;
    if (drive != pendingDrive)
    {
        drive = pendingDrive + driveCoef * (drive - pendingDrive);
        if (std::abs (drive - pendingDrive) < 1.0e-9 * pendingDrive)
            drive = pendingDrive;
    }
    scale = inputScale (mode) * drive;
    invScale = 1.0 / scale;
    const double sl = shape (channels[0], l);
    l += mix * (sl - l);
    if (C > 1)
    {
        const double sr = shape (channels[1], r);
        r += mix * (sr - r);
    }
}

} // namespace zygote::eq::dsp
