#include "DSP/GainCompensation/GainCompensator.h"

#include "DSP/Filters/BiquadDesign.h"
#include "DSP/Metering/LoudnessMeter.h"

namespace zygote::eq::dsp
{
void GainCompensator::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    const auto k = LoudnessMeter::kWeighting (fs);
    const double q = design::qFromOctaves (1.0 / 3.0);
    for (int b = 0; b < kBands; ++b)
    {
        const double f = 1000.0 * std::pow (10.0, (b - 17) / 10.0);
        centre[(std::size_t) b] = f;
        const bool usable = f < 0.45 * fs;
        const auto bp = design::bandPass (std::min (f, 0.45 * fs), q, fs);
        bank[(std::size_t) b].setCoefficients (bp);
        // Pink-noise (equal power per octave) gain of this band-pass relative to an ideal one-third-octave
        // band: near Nyquist the bilinear band-pass is squeezed and would under-read its band.
        double e = 0.0;
        const int steps = 4000;
        const double lo = std::log (5.0), hi = std::log (0.4999 * fs);
        for (int i = 0; i < steps; ++i)
        {
            const double fi = std::exp (lo + (hi - lo) * (i + 0.5) / steps);
            e += bp.magnitudeSquared (BiquadCoefficients::sinHalfSquared (kTwoPi * fi / fs)) * (hi - lo) / steps;
        }
        calibration[(std::size_t) b] = e > 0.0 ? (std::log (2.0) / 3.0) / e : 0.0;
        // Reference: density f^-1.5 integrated over a one-third-octave band (width proportional to f)
        // gives band power proportional to f^-0.5; 60 Hz second-order Butterworth high-pass.
        const double hp = 1.0 / (1.0 + std::pow (60.0 / f, 4.0));
        reference[(std::size_t) b] = usable ? std::pow (f, -0.5) * hp : 0.0;
        // Integration points spread evenly (in log frequency) across the band.
        for (int j = 0; j < kPointsPerBand; ++j)
        {
            const double pf = f * std::exp2 ((((double) j + 0.5) / kPointsPerBand - 0.5) / 3.0);
            const double fp = std::min (pf, 0.49 * fs);
            pointHz[(std::size_t) b][(std::size_t) j] = fp;
            const double s = BiquadCoefficients::sinHalfSquared (kTwoPi * fp / fs);
            pointK[(std::size_t) b][(std::size_t) j] = usable ? k[0].magnitudeSquared (s) * k[1].magnitudeSquared (s) : 0.0;
            pointH[(std::size_t) b][(std::size_t) j] = 1.0;
        }
    }
    aMeasure = onePoleCoefficient (5.0, fs);
    aInput = onePoleCoefficient (0.4, fs);
    reset();
}

void GainCompensator::reset() noexcept
{
    for (auto& f : bank)
        f.reset();
    measured.fill (0.0);
    inputEnergy = 0.0;
    frozenCount = 0;
}

void GainCompensator::setMode (Mode m, bool k) noexcept
{
    mode = m;
    kWeighted = k;
}

void GainCompensator::setDesign (const EqDesign& d) noexcept
{
    for (int b = 0; b < kBands; ++b)
        for (int j = 0; j < kPointsPerBand; ++j)
            pointH[(std::size_t) b][(std::size_t) j] = centre[(std::size_t) b] < 0.45 * fs
                                                           ? std::pow (10.0, d.magnitudeDb (pointHz[(std::size_t) b][(std::size_t) j], fs) / 10.0)
                                                           : 1.0;
}

void GainCompensator::analyse (double x) noexcept
{
    if (mode != Mode::Program)
        return;
    const double v = sanitise (x);
    inputEnergy = v * v + aInput * (inputEnergy - v * v);
    const bool active = inputEnergy > 1.0e-7; // about -70 dBFS: silence does not erase the estimate
    for (int b = 0; b < kBands; ++b)
    {
        const double y = bank[(std::size_t) b].process (v);
        if (active)
            measured[(std::size_t) b] = y * y + aMeasure * (measured[(std::size_t) b] - y * y);
    }
}

double GainCompensator::predictedChangeDb() const noexcept
{
    double num = 0.0, den = 0.0;
    for (int b = 0; b < kBands; ++b)
    {
        if (centre[(std::size_t) b] >= 0.45 * fs)
            continue;
        const double spectrum = mode == Mode::Program ? measured[(std::size_t) b] * calibration[(std::size_t) b] : reference[(std::size_t) b];
        double wn = 0.0, wd = 0.0;
        for (int j = 0; j < kPointsPerBand; ++j)
        {
            const double kw = kWeighted ? pointK[(std::size_t) b][(std::size_t) j] : 1.0;
            wn += kw * pointH[(std::size_t) b][(std::size_t) j];
            wd += kw;
        }
        num += spectrum * wn;
        den += spectrum * wd;
    }
    return den > 1.0e-30 ? 10.0 * std::log10 (num / den) : 0.0;
}

double GainCompensator::compensationDb() const noexcept
{
    return mode == Mode::Off ? 0.0 : -predictedChangeDb();
}

} // namespace zygote::eq::dsp