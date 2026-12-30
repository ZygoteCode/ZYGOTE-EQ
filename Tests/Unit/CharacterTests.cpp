// Character modes (0.6.0): half-band oversampling, curves, unity small-signal gain, harmonics, aliasing.
#include "DSP/Character/Saturator.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/EqProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

using namespace zygote::eq::dsp;
using Catch::Approx;

namespace
{
std::complex<double> dft (const std::vector<double>& x, double f, double fs)
{
    std::complex<double> acc;
    const std::complex<double> step = std::polar (1.0, -kTwoPi * f / fs);
    std::complex<double> w = 1.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        acc += x[i] * w;
        w *= step;
        if ((i & 1023) == 1023)
            w = std::polar (1.0, -kTwoPi * f * (double) (i + 1) / fs);
    }
    return acc;
}

/** Runs a sine of `amplitude` at `f` through a saturator; returns the last `keep` samples of the left output. */
std::vector<double> runSine (Saturator& s, double fs, double f, double amplitude, int total, int keep)
{
    std::vector<double> out;
    out.reserve ((size_t) keep);
    for (int n = 0; n < total; ++n)
    {
        double l = amplitude * std::sin (kTwoPi * f * n / fs), r = l;
        s.process (l, r, 2);
        if (n >= total - keep)
            out.push_back (l);
    }
    return out;
}
} // namespace

TEST_CASE ("Half-band design: elliptic attenuation and a flat pass band", "[character]")
{
    for (double t : { 0.0833, 0.2917, 0.396 })
    {
        int count = 1;
        while (count < HalfBandDesign::kMaxCoefficients && HalfBandDesign::attenuationDb (count, t) < 110.0)
            ++count;
        const auto d = HalfBandDesign::make (count, t);
        for (int i = 0; i < d.count; ++i)
        {
            CHECK (d.coef[(size_t) i] > 0.0);
            CHECK (d.coef[(size_t) i] < 1.0);
        }
        // Impulse response of the 2x interpolator (twice the half-band), then its response.
        HalfBandUp up;
        up.setDesign (d);
        std::vector<double> h;
        for (int n = 0; n < 4096; ++n)
        {
            double a = 0.0, b = 0.0;
            up.process (n == 0 ? 1.0 : 0.0, a, b);
            h.push_back (a);
            h.push_back (b);
        }
        double passWorst = 0.0, stopWorst = -400.0;
        for (double f = 0.0; f <= 0.25 - t / 2.0; f += 0.002)
            passWorst = std::max (passWorst, std::abs (20.0 * std::log10 (std::abs (dft (h, f, 1.0)) / 2.0)));
        for (double f = 0.25 + t / 2.0 + 1.0e-4; f <= 0.5; f += 0.002)
            stopWorst = std::max (stopWorst, 20.0 * std::log10 (std::abs (dft (h, f, 1.0)) / 2.0 + 1.0e-300));
        UNSCOPED_INFO ("t " << t << ": " << count << " sections, pass band within " << passWorst << " dB, stop band "
                            << stopWorst << " dB (predicted " << HalfBandDesign::attenuationDb (count, t) << ")");
        CHECK (passWorst < 1.0e-4);
        CHECK (stopWorst < -108.0);
    }
}

TEST_CASE ("Character: Clean does nothing; every mode keeps small signals at unity gain", "[character]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Saturator s;
        s.prepare (fs);
        s.set (CharacterMode::Clean, 24.0);
        s.reset();
        CHECK_FALSE (s.active());
        CHECK (s.oversampling() == (fs <= 50000.0 ? 4 : (fs <= 100000.0 ? 2 : 1)));
        for (auto m : { CharacterMode::Subtle, CharacterMode::Warm, CharacterMode::Tape })
        {
            s.set (m, 24.0);
            s.reset();
            CHECK (s.active());
            const int n = (int) fs; // 1 s: whole cycles of 1 kHz
            const auto y = runSine (s, fs, 1000.0, 0.001, n + (int) (fs / 2), n);
            std::vector<double> x ((size_t) n);
            for (int i = 0; i < n; ++i)
                x[(size_t) i] = 0.001 * std::sin (kTwoPi * 1000.0 * (i + fs / 2) / fs);
            const double gainDb = 20.0 * std::log10 (std::abs (dft (y, 1000.0, fs)) / std::abs (dft (x, 1000.0, fs)));
            INFO ("fs " << fs << ", mode " << static_cast<int> (m) << ": small-signal gain " << gainDb << " dB");
            CHECK (std::abs (gainDb) < 0.01);
        }
    }
}

TEST_CASE ("Character: harmonics by mode, growing with the drive", "[character]")
{
    const double fs = 48000.0, f = 1000.0;
    auto harmonics = [&] (CharacterMode m, double drive, double amplitude) {
        Saturator s;
        s.prepare (fs);
        s.set (m, drive);
        s.reset();
        const auto y = runSine (s, fs, f, amplitude, 72000, 48000);
        const double h1 = std::abs (dft (y, f, fs));
        return std::array<double, 3> { 20.0 * std::log10 (std::abs (dft (y, 2 * f, fs)) / h1 + 1.0e-300),
                                       20.0 * std::log10 (std::abs (dft (y, 3 * f, fs)) / h1 + 1.0e-300),
                                       20.0 * std::log10 (std::abs (dft (y, 5 * f, fs)) / h1 + 1.0e-300) };
    };
    const auto subtle = harmonics (CharacterMode::Subtle, 6.0, 0.5);
    const auto warm = harmonics (CharacterMode::Warm, 6.0, 0.5);
    const auto tape = harmonics (CharacterMode::Tape, 6.0, 0.5);
    UNSCOPED_INFO ("-6 dBFS 1 kHz, drive 6 dB: Subtle H2 " << subtle[0] << " H3 " << subtle[1] << " dB; Warm H2 " << warm[0] << " H3 "
                                                         << warm[1] << "; Tape H2 " << tape[0] << " H3 " << tape[1]);
    CHECK (subtle[0] < -100.0); // symmetric: no even harmonics
    CHECK (subtle[1] > -60.0);
    CHECK (warm[0] > warm[1]);  // asymmetric: the second harmonic first
    CHECK (warm[0] > -60.0);
    CHECK (tape[0] < -100.0);
    CHECK (tape[1] > -60.0);
    const auto gentle = harmonics (CharacterMode::Subtle, 0.0, 0.5);
    const auto hard = harmonics (CharacterMode::Subtle, 18.0, 0.5);
    CHECK (gentle[1] < subtle[1]);
    CHECK (hard[1] > subtle[1]);
}

TEST_CASE ("Character: aliasing in the audible band", "[character]")
{
    const double fs = 48000.0;
    const int n = 48000;
    for (double f : { 7000.0, 11000.0 })
        for (double drive : { 6.0, 12.0, 24.0 })
        {
            Saturator s;
            s.prepare (fs);
            s.set (CharacterMode::Subtle, drive);
            s.reset();
            const auto y = runSine (s, fs, f, 0.5, n + 24000, n);
            const double h1 = std::abs (dft (y, f, fs));
            // Whole cycles in 1 s: every harmonic n f folds onto a multiple of gcd (f, fs) = 1000 Hz. Check those bins
            // (the harmonics themselves excepted) up to 20 kHz.
            double worst = -400.0;
            for (double fk = 1000.0; fk <= 20000.0; fk += 1000.0)
            {
                if (std::fmod (fk, f) == 0.0)
                    continue;
                worst = std::max (worst, 20.0 * std::log10 (std::abs (dft (y, fk, fs)) / h1 + 1.0e-300));
            }
            UNSCOPED_INFO ("Subtle, " << f << " Hz at -6 dBFS, drive " << drive << " dB: worst component outside the harmonics "
                                      << worst << " dB");
            if (drive <= 12.0)
                CHECK (worst < -100.0);
        }
}

TEST_CASE ("Character: a mode change fades through the clean signal, no step", "[character]")
{
    const double fs = 48000.0;
    Saturator s;
    s.prepare (fs);
    s.set (CharacterMode::Subtle, 12.0);
    s.reset();
    double prev = 0.0, worstStep = 0.0, normalStep = 0.0;
    for (int n = 0; n < 48000; ++n)
    {
        if (n == 24000)
            s.set (CharacterMode::Warm, 12.0);
        double l = 0.7 * std::sin (kTwoPi * 100.0 * n / fs), r = l;
        s.process (l, r, 2);
        const double step = std::abs (l - prev);
        prev = l;
        if (n > 1000 && n < 23000)
            normalStep = std::max (normalStep, step);
        if (n >= 24000)
            worstStep = std::max (worstStep, step);
    }
    INFO ("largest step while switching " << worstStep << ", in steady state " << normalStep);
    CHECK (worstStep < 1.5 * normalStep);
}

TEST_CASE ("Character in the processor: Clean leaves the output bit-exact, Warm bends only loud signals", "[character][processor]")
{
    auto render = [] (CharacterMode m, double drive, float amplitude) {
        EqProcessor eq;
        EqParameters p;
        p.bands[0].used = true;
        p.bands[0].frequency = 1250.0;
        p.bands[0].gainDb = 4.0;
        p.character = m;
        p.driveDb = drive;
        eq.setParameters (p);
        eq.prepare (48000.0, 256, 2);
        std::vector<float> l (48000), r (48000);
        for (size_t i = 0; i < l.size(); ++i)
            l[i] = r[i] = amplitude * (float) std::sin (kTwoPi * 997.0 * (double) i / 48000.0);
        for (size_t s = 0; s < l.size(); s += 256)
        {
            float* ch[2] = { l.data() + s, r.data() + s };
            eq.process (ch, 2, (int) std::min<size_t> (256, l.size() - s));
        }
        return l;
    };
    const auto clean = render (CharacterMode::Clean, 0.0, 0.5f);
    const auto cleanDrive = render (CharacterMode::Clean, 24.0, 0.5f); // drive does nothing in Clean
    CHECK (clean == cleanDrive);
    const auto quietClean = render (CharacterMode::Clean, 0.0, 0.001f);
    const auto quietWarm = render (CharacterMode::Warm, 12.0, 0.001f);
    std::vector<double> qc (quietClean.begin() + 24000, quietClean.end()), qw (quietWarm.begin() + 24000, quietWarm.end());
    const auto hc = dft (qc, 997.0, 48000.0), hw = dft (qw, 997.0, 48000.0);
    const double levelDb = 20.0 * std::log10 (std::abs (hw) / std::abs (hc));
    const double delaySamples = -std::arg (hw / hc) / (kTwoPi * 997.0 / 48000.0);
    UNSCOPED_INFO ("quiet signal, Warm 12 dB vs Clean at 997 Hz: level " << levelDb << " dB, delay of the oversampling filters "
                                                                       << delaySamples << " samples");
    CHECK (std::abs (levelDb) < 0.01);
    CHECK (std::abs (delaySamples) < 8.0);
    const auto loudWarm = render (CharacterMode::Warm, 12.0, 0.5f);
    double diff = 0.0;
    for (size_t i = 24000; i < clean.size(); ++i)
        diff = std::max (diff, (double) std::abs (loudWarm[i] - clean[i]));
    CHECK (diff > 0.01);
}
