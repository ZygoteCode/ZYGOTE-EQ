# zygote_eq_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline renderer and the tests all link this one library.

add_library(zygote_eq_dsp STATIC
    Core/DspInfo.cpp
    Core/Fft.cpp
    Core/SimdDot.cpp
    Core/SimdDotAvx2.cpp
    Core/SvfBlock.cpp
    Core/SvfBlockAvx2.cpp
    Analysis/SpectrumAnalyzer.cpp
    Analysis/LiveSpectrum.cpp
    Analysis/ResonanceDetector.cpp
    Analysis/ProblemFinder.cpp
    Analysis/SpectrumMatcher.cpp
    Bands/SectionMatch.cpp
    Bands/BandDesign.cpp
    Bands/EqDesign.cpp
    Bands/BandDynamics.cpp
    Bands/CurveFitter.cpp
    Advice/LevelMap.cpp
    Advice/Advisor.cpp
    Advice/Signature.cpp
    Advice/Duel.cpp
    Dynamics/DynamicBands.cpp
    Dynamics/SpectralBands.cpp
    Legacy/BandLayout.cpp
    Legacy/GraphicSolver.cpp
    Legacy/LegacyImport.cpp
    GainCompensation/GainCompensator.cpp
    Metering/LoudnessMeter.cpp
    Metering/TruePeakMeter.cpp
    Character/Saturator.cpp
    PhaseEngine/PartitionedConvolver.cpp
    PhaseEngine/FirDesigner.cpp
    PhaseEngine/LinearPhaseEngine.cpp
    Filters/BiquadDesign.cpp
    Filters/PassFilters.cpp
    EqProcessor.cpp
)

target_include_directories(zygote_eq_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zygote_eq_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zygote_eq_dsp)

# The AVX2 kernel is compiled for AVX2 and called only where the CPU and the OS support it (runtime check);
# every other file targets the baseline instruction set.
if (CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64|X86_64|amd64")
    if (MSVC)
        set_source_files_properties(Core/SimdDotAvx2.cpp Core/SvfBlockAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(Core/SimdDotAvx2.cpp Core/SvfBlockAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2")
    endif()
endif()
set_target_properties(zygote_eq_dsp PROPERTIES FOLDER "ZYGOTE EQ")

