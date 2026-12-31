include(Catch)

# ------------------------------------------------------------------------------
#  DSP tests: unit, regression and stability tests of the JUCE-independent library
# ------------------------------------------------------------------------------
add_executable(zygote_eq_tests
    Support/AllocationCounter.cpp
    Support/Baseline.cpp
    Unit/SmokeTests.cpp
    Unit/FftTests.cpp
    Unit/FilterTests.cpp
    Unit/MatchedFilterTests.cpp
    Unit/BandDesignTests.cpp
    Unit/BandDynamicsTests.cpp
    Unit/DynamicBandsTests.cpp
    Unit/DynamicsDetailTests.cpp
    Unit/AdviceTests.cpp
    Unit/CurveFitterTests.cpp
    Unit/LiveSpectrumTests.cpp
    Unit/SvfTests.cpp
    Unit/ProcessorTests.cpp
    Unit/LoudnessTests.cpp
    Unit/PhaseEngineTests.cpp
    Unit/FirDesignerTests.cpp
    Unit/LinearPhaseTests.cpp
    Unit/GainCompensationTests.cpp
    Unit/ValidationTests.cpp
    Unit/MatchTests.cpp
    Unit/BaselineTests.cpp
    Unit/CharacterTests.cpp
)
target_compile_definitions(zygote_eq_tests PRIVATE ZYGOTE_EQ_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_include_directories(zygote_eq_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zygote_eq_tests PRIVATE zygote_eq_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zygote_eq_tests)
set_target_properties(zygote_eq_tests PROPERTIES FOLDER "ZYGOTE EQ/Tests")
catch_discover_tests(zygote_eq_tests DISCOVERY_MODE PRE_TEST)

# ------------------------------------------------------------------------------
#  Plugin integration tests: processor, parameters, state, presets (JUCE side)
# ------------------------------------------------------------------------------
if (ZYGOTE_EQ_HAS_PLUGIN)
    add_executable(zygote_eq_plugin_tests
        Integration/PluginProcessorTests.cpp
        Integration/GraphTests.cpp
        Integration/GraphDetailTests.cpp
        Integration/SceneTests.cpp
        Integration/AdviceTests.cpp
        Integration/PresetTests.cpp
        Integration/BaselinePluginTests.cpp
        Integration/FuzzTests.cpp
        Support/Baseline.cpp
    )
    target_compile_definitions(zygote_eq_plugin_tests PRIVATE ZYGOTE_EQ_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_include_directories(zygote_eq_plugin_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(zygote_eq_plugin_tests PRIVATE zygote_eq_plugin_shared Catch2::Catch2WithMain)
    set_target_properties(zygote_eq_plugin_tests PROPERTIES FOLDER "ZYGOTE EQ/Tests")
    catch_discover_tests(zygote_eq_plugin_tests DISCOVERY_MODE PRE_TEST)

    # Real VST3 hosting of the built bundle (JUCE's VST3 host implementation).
    add_executable(zygote_eq_vst3_host_tests Integration/Vst3HostTests.cpp)
    target_compile_definitions(zygote_eq_vst3_host_tests PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
        ZYGOTE_EQ_VST3_PATH="${CMAKE_BINARY_DIR}/Source/ZygoteEQ_artefacts/$<CONFIG>/VST3/ZYGOTE EQ.vst3")
    target_link_libraries(zygote_eq_vst3_host_tests PRIVATE
        juce::juce_audio_processors juce::juce_recommended_config_flags Catch2::Catch2WithMain)
    add_dependencies(zygote_eq_vst3_host_tests ZygoteEQ_VST3)
    set_target_properties(zygote_eq_vst3_host_tests PROPERTIES FOLDER "ZYGOTE EQ/Tests")
    catch_discover_tests(zygote_eq_vst3_host_tests DISCOVERY_MODE PRE_TEST)
endif()
