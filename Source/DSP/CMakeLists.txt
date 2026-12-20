# zygote_eq_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline renderer and the tests all link this one library.

add_library(zygote_eq_dsp STATIC
    Core/DspInfo.cpp
    Core/Fft.cpp
    Analysis/SpectrumAnalyzer.cpp
    Filters/BiquadDesign.cpp
    Filters/PassFilters.cpp
    ZPBA/BandLayout.cpp
    ZPBA/GraphicSolver.cpp
    ZPBA/EqDesign.cpp
    EqProcessor.cpp
)

target_include_directories(zygote_eq_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zygote_eq_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zygote_eq_dsp)
set_target_properties(zygote_eq_dsp PROPERTIES FOLDER "ZYGOTE EQ")

# Advanced features under development (M6); enabled in a separate build until they ship.
if (ZYGOTE_EQ_M6)
    target_sources(zygote_eq_dsp PRIVATE Metering/LoudnessMeter.cpp PhaseEngine/PartitionedConvolver.cpp PhaseEngine/FirDesigner.cpp AdaptiveEQ/AdaptiveBand.cpp GainCompensation/GainCompensator.cpp Analysis/ResonanceDetector.cpp)
endif()
