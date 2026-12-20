include(Catch)

# ------------------------------------------------------------------------------
#  DSP tests: unit, regression and stability tests of the JUCE-independent library
# ------------------------------------------------------------------------------
add_executable(zygote_eq_tests
    Support/AllocationCounter.cpp
    Unit/SmokeTests.cpp
    Unit/FftTests.cpp
    Unit/FilterTests.cpp
    Unit/LayoutTests.cpp
    Unit/MatchedFilterTests.cpp
    Unit/ZpbaTests.cpp
    Unit/SvfTests.cpp
    Unit/ProcessorTests.cpp
)
target_include_directories(zygote_eq_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zygote_eq_tests PRIVATE zygote_eq_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zygote_eq_tests)
set_target_properties(zygote_eq_tests PROPERTIES FOLDER "ZYGOTE EQ/Tests")
catch_discover_tests(zygote_eq_tests DISCOVERY_MODE PRE_TEST)
