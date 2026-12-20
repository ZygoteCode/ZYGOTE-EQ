#include "DSP/ZPBA/BandLayout.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

using namespace zygote::eq::dsp;
using Catch::Approx;

TEST_CASE ("Band layouts use base-10 centres with ISO 266 nominal labels", "[layout]")
{
    const auto& third = bandLayout (LayoutId::Third31);
    REQUIRE (third.numBands == 31);
    CHECK (third.centreHz[0] == Approx (19.9526).margin (1.0e-3));
    CHECK (third.centreHz[17] == Approx (1000.0).margin (1.0e-9));
    CHECK (third.centreHz[30] == Approx (19952.6).margin (0.1));
    CHECK (std::string (third.label[0]) == "20");
    CHECK (std::string (third.label[2]) == "31.5");
    CHECK (std::string (third.label[17]) == "1k");
    CHECK (std::string (third.label[30]) == "20k");

    const auto& oct = bandLayout (LayoutId::Octave10);
    REQUIRE (oct.numBands == 10);
    CHECK (std::string (oct.label[0]) == "31.5");
    CHECK (std::string (oct.label[9]) == "16k");
    for (int b = 1; b < oct.numBands; ++b)
        CHECK (oct.centreHz[(std::size_t) b] / oct.centreHz[(std::size_t) b - 1] == Approx (std::pow (10.0, 0.3)).epsilon (1.0e-12));

    const auto& two = bandLayout (LayoutId::TwoThirds15);
    REQUIRE (two.numBands == 15);
    CHECK (std::string (two.label[0]) == "25");
    CHECK (std::string (two.label[8]) == "1k");
    CHECK (std::string (two.label[14]) == "16k");

    // Nominal labels stay within 1.3 % of the exact centres.
    for (const auto* l : { &third, &oct, &two })
        for (int b = 0; b < l->numBands; ++b)
        {
            std::string s = l->label[(std::size_t) b];
            double nominal = std::stod (s);
            if (s.back() == 'k')
                nominal *= 1000.0;
            CHECK (std::abs (nominal / l->centreHz[(std::size_t) b] - 1.0) < 0.013);
        }
}
