# Compiler options shared by all first-party targets (never applied to JUCE or Catch2 sources).

function(zygote_apply_compiler_options target)
    if (MSVC)
        target_compile_options(${target} PRIVATE
            /W4             # high warning level
            /permissive-    # standards conformance
            /utf-8          # source and execution character sets
            /Zc:__cplusplus # report the real language level
            /Zc:preprocessor
            /fp:precise     # deterministic floating point; no fast-math reassociation
            /bigobj)
        target_compile_definitions(${target} PRIVATE _USE_MATH_DEFINES NOMINMAX)
    else()
        # -ffp-contract=off: no fused multiply-add contractions, so results do not depend on the compiler's choice.
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -ffp-contract=off)
    endif()
endfunction()
