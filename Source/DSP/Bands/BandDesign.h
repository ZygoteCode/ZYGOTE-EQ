#pragma once

#include "DSP/Bands/SectionMatch.h"
#include "DSP/EqParameters.h"

namespace zygote::eq::dsp
{
inline constexpr int kMaxBandSections = 8; // order 16: 96 dB/oct

/** The filters of one band (docs/FILTER_DESIGN.md section 2): analog sections from the prototype and
    the digital ones that follow them (matchedSection). count == 0: the band changes nothing. */
struct BandDesign
{
    int count = 0;
    double hz = 1000.0; // frequency the analog sections are normalised to
    StereoMode placement = StereoMode::Stereo;
    std::array<AnalogSection, kMaxBandSections> analog {};
    std::array<BiquadCoefficients, kMaxBandSections> digital {};

    /** |H|^2 of the digital sections, s2 = sin^2(w/2). */
    [[nodiscard]] double digitalPower (double s2) const noexcept
    {
        double p = 1.0;
        for (int i = 0; i < count; ++i)
            p *= digital[(std::size_t) i].magnitudeSquared (s2);
        return p;
    }
    [[nodiscard]] double analogPower (double f) const noexcept
    {
        double p = 1.0;
        for (int i = 0; i < count; ++i)
            p *= analog[(std::size_t) i].magnitudeSquared (f / hz);
        return p;
    }
    [[nodiscard]] std::complex<double> analogResponse (double f) const noexcept
    {
        std::complex<double> h (1.0, 0.0);
        for (int i = 0; i < count; ++i)
            h *= analog[(std::size_t) i].response (f / hz);
        return h;
    }
    [[nodiscard]] std::complex<double> digitalResponse (double w) const noexcept
    {
        std::complex<double> h (1.0, 0.0);
        for (int i = 0; i < count; ++i)
            h *= digital[(std::size_t) i].response (w);
        return h;
    }
};

/** Sections a shape needs at a slope (its structure: it does not depend on frequency, gain or Q). */
[[nodiscard]] int bandSectionCount (BandShape shape, int slope) noexcept;

/** The analog prototype of a shape, sections normalised to the band frequency:

      Bell        order n = slope / 12: low-shelf Butterworth prototype of gain G through s -> Q (s + 1/s);
                  G at the centre, half the gain (dB) at the edges 1 / Q apart, flat top for n > 1;
      shelves     Butterworth shelf of order slope / 6, half the gain (dB) at the frequency, for any Q;
      cuts        Butterworth of order slope / 6, -3 dB at the frequency with Q = 0.707;
      notch, band-pass   Butterworth prototypes through the same band transform;
      tilt        a high shelf of twice the gain, lowered by the gain: 0 dB at the frequency;
      flat tilt   ten first-order pole-zero pairs from 5 Hz to 40 kHz: a constant slope of gain / 5 dB per
                  octave, 0 dB at the frequency;
      all-pass    first order (6 dB/oct setting) or slope / 12 equal second-order sections.

    Q above or below 0.707 changes only the most resonant section of a shelf or cut of higher order.
    Writes the count sections into out and returns the count. */
int analogBand (BandShape shape, int slope, double hz, double q, double gainDb, std::array<AnalogSection, kMaxBandSections>& out) noexcept;

/** Analog and digital sections of a band with a given gain (dB) and Q. A band whose shape has a gain
    and whose gain is 0 dB gets count = 0. */
void designBand (const BandSettings& s, double gainDb, double q, double fs, BandDesign& out) noexcept;

/** The height of the curve of a lone band at its own frequency (where its point sits on the graph):
    the gain of a bell, half the gain of a shelf, 20 log10 (Q) of a cut, 0 dB for the others. */
[[nodiscard]] double pointLevelDb (const BandSettings& s) noexcept;

/** Q of a bell in the Proportional model: bandwidth factor 2 at 0 dB, 1 at 12 dB, 0.75 from 15 dB. */
[[nodiscard]] double proportionalQ (double q, double gainDb) noexcept;

} // namespace zygote::eq::dsp
