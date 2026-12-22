#include "DSP/ZPBA/EqDesign.h"

#include "DSP/Filters/BiquadDesign.h"

namespace zygote::eq::dsp
{
const char* stereoModeName (StereoMode mode) noexcept
{
    switch (mode)
    {
        case StereoMode::Stereo: return "Stereo";
        case StereoMode::Mid:    return "Mid";
        case StereoMode::Side:   return "Side";
        case StereoMode::Left:   return "Left";
        case StereoMode::Right:  return "Right";
        case StereoMode::Count:  break;
    }
    return "Stereo";
}

const char* phaseModeName (PhaseMode mode) noexcept
{
    switch (mode)
    {
        case PhaseMode::Minimum: return "Minimum Phase";
        case PhaseMode::Linear:  return "Linear Phase";
        case PhaseMode::Mixed:   return "Mixed Phase";
        case PhaseMode::Natural: return "Natural Phase";
        case PhaseMode::Count:   break;
    }
    return "Minimum Phase";
}

void EqDesign::computeSections (double fs) noexcept
{
    for (int b = 0; b < bands.numBands; ++b)
        bandSections[(std::size_t) b] = design::peakingMatched (bands.centreHz[(std::size_t) b], bands.q[(std::size_t) b],
                                                                bands.gainDb[(std::size_t) b], fs);
    sampleRate = fs;
}

double EqDesign::bandMagnitudeDb (int b, double f, double fs) const noexcept
{
    const double s2 = BiquadCoefficients::sinHalfSquared (kTwoPi * f / fs);
    return bandSections[(std::size_t) b].magnitudeDb (s2);
}

double EqDesign::bandsMagnitudeDb (double f, double fs) const noexcept
{
    const double s2 = BiquadCoefficients::sinHalfSquared (kTwoPi * f / fs);
    double product = 1.0;
    for (int b = 0; b < bands.numBands; ++b)
        product *= bandSections[(std::size_t) b].magnitudeSquared (s2);
    return 10.0 * std::log10 (std::max (product, 1.0e-300));
}

std::complex<double> EqDesign::analogResponse (double f) const noexcept
{
    const std::complex<double> s (0.0, kTwoPi * f);
    std::complex<double> h (1.0, 0.0);
    for (int b = 0; b < bands.numBands; ++b)
    {
        const double w0 = kTwoPi * bands.centreHz[(std::size_t) b], q = bands.q[(std::size_t) b];
        const double a = std::pow (10.0, bands.gainDb[(std::size_t) b] / 40.0);
        if (a == 1.0)
            continue;
        h *= (s * s + s * (a * w0 / q) + w0 * w0) / (s * s + s * (w0 / (a * q)) + w0 * w0);
    }
    return h * analogPassResponse (f);
}

std::complex<double> EqDesign::digitalResponse (double f, double fs) const noexcept
{
    const double w = kTwoPi * f / fs;
    std::complex<double> h (1.0, 0.0);
    for (int b = 0; b < bands.numBands; ++b)
        h *= bandSections[(std::size_t) b].response (w);
    if (hpOn)
        for (int s = 0; s < hp.count; ++s)
            h *= hp.sections[(std::size_t) s].response (w);
    if (lpOn)
        for (int s = 0; s < lp.count; ++s)
            h *= lp.sections[(std::size_t) s].response (w);
    return h;
}

std::complex<double> EqDesign::analogPassResponse (double f) const noexcept
{
    const std::complex<double> s (0.0, kTwoPi * f);
    std::complex<double> h (1.0, 0.0);
    // Butterworth: poles w_c exp(j pi (2k + n + 1) / (2n)); low-pass w_c^n / prod (s - p_k), high-pass s^n / prod (s - p_k).
    auto butterworth = [&s] (double cutoffHz, int order, bool high) {
        const double wc = kTwoPi * cutoffHz;
        std::complex<double> num (1.0, 0.0), den (1.0, 0.0);
        for (int k = 0; k < order; ++k)
        {
            const auto pole = std::polar (wc, kPi * (2.0 * k + order + 1.0) / (2.0 * order));
            den *= s - pole;
            num *= high ? s : std::complex<double> (wc, 0.0);
        }
        return num / den;
    };
    if (hpOn)
        h *= butterworth (hpHz, hpOrder, true);
    if (lpOn)
        h *= butterworth (lpHz, lpOrder, false);
    return h;
}

double EqDesign::naturalMagnitudeDb (double f, double fs) const noexcept
{
    return bandsMagnitudeDb (f, fs) + 20.0 * std::log10 (std::max (std::abs (analogPassResponse (f)), 1.0e-12));
}

double EqDesign::magnitudeSquared (double s2) const noexcept
{
    double product = 1.0;
    for (int b = 0; b < bands.numBands; ++b)
        product *= bandSections[(std::size_t) b].magnitudeSquared (s2);
    if (hpOn)
        for (int s = 0; s < hp.count; ++s)
            product *= hp.sections[(std::size_t) s].magnitudeSquared (s2);
    if (lpOn)
        for (int s = 0; s < lp.count; ++s)
            product *= lp.sections[(std::size_t) s].magnitudeSquared (s2);
    return product;
}

double EqDesign::magnitudeDb (double f, double fs) const noexcept
{
    const double w = kTwoPi * f / fs;
    const double s2 = BiquadCoefficients::sinHalfSquared (w);
    double db = bandsMagnitudeDb (f, fs);
    if (hpOn)
        for (int s = 0; s < hp.count; ++s)
            db += hp.sections[(std::size_t) s].magnitudeDb (s2);
    if (lpOn)
        for (int s = 0; s < lp.count; ++s)
            db += lp.sections[(std::size_t) s].magnitudeDb (s2);
    return db;
}

EqDesign makeDesign (const EqParameters& p, double fs, GraphicSolver& solver) noexcept
{
    EqDesign d;
    const auto& layout = bandLayout (p.layout);
    std::array<double, kMaxBands> scaled {};
    const auto& g = p.activeGains();
    const double scale = std::clamp (p.scale, 0.0, 2.0);
    for (int b = 0; b < layout.numBands; ++b)
        scaled[(std::size_t) b] = std::clamp (g[(std::size_t) b], -kMaxSliderDb, kMaxSliderDb) * scale;
    d.bands = solver.solve (p.layout, p.mode, scaled.data(), p.width, fs);
    d.hpOn = p.hpOn;
    d.lpOn = p.lpOn;
    d.hp = butterworthHighPass (p.hpFreq, p.hpSlope, fs);
    d.lp = butterworthLowPass (p.lpFreq, p.lpSlope, fs);
    d.hpHz = p.hpFreq;
    d.lpHz = p.lpFreq;
    d.hpOrder = passOrderFromSlope (p.hpSlope);
    d.lpOrder = passOrderFromSlope (p.lpSlope);
    d.computeSections (fs);
    return d;
}

double targetCurveDb (const EqParameters& p, double f) noexcept
{
    const auto& layout = bandLayout (p.layout);
    const int n = layout.numBands;
    const double scale = std::clamp (p.scale, 0.0, 2.0);
    const auto& g = p.activeGains();
    auto y = [&] (int i) { return std::clamp (g[(std::size_t) i], -kMaxSliderDb, kMaxSliderDb) * scale; };
    auto x = [&] (int i) { return std::log2 (layout.centreHz[(std::size_t) i]); };

    const double xf = std::log2 (std::max (f, 1.0e-3));
    if (xf <= x (0))
        return y (0);
    if (xf >= x (n - 1))
        return y (n - 1);
    int k = 0;
    while (k < n - 2 && xf > x (k + 1))
        ++k;

    // Fritsch–Carlson monotone slopes (uniform spacing on the log axis inside a layout).
    auto secant = [&] (int i) { return (y (i + 1) - y (i)) / (x (i + 1) - x (i)); };
    auto slope = [&] (int i) {
        if (i == 0)
            return secant (0);
        if (i == n - 1)
            return secant (n - 2);
        const double d0 = secant (i - 1), d1 = secant (i);
        if (d0 * d1 <= 0.0)
            return 0.0;
        return 2.0 / (1.0 / d0 + 1.0 / d1); // harmonic mean: no overshoot
    };
    const double h = x (k + 1) - x (k);
    const double t = (xf - x (k)) / h;
    const double t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * y (k) + (t3 - 2 * t2 + t) * h * slope (k) + (-2 * t3 + 3 * t2) * y (k + 1)
           + (t3 - t2) * h * slope (k + 1);
}

} // namespace zygote::eq::dsp
