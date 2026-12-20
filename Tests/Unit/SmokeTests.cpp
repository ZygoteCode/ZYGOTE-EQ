#include "DSP/Core/DspInfo.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE ("DSP library reports its version", "[smoke]")
{
    CHECK (std::string (zygote::eq::dsp::dspVersion()) == "0.3.0");
}
