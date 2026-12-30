# zygote_eq_render: offline renderer driven by the Python validation harness (Research/Python).
add_executable(zygote_eq_render RenderTool/Main.cpp)
target_link_libraries(zygote_eq_render PRIVATE zygote_eq_dsp)
zygote_apply_compiler_options(zygote_eq_render)
set_target_properties(zygote_eq_render PROPERTIES FOLDER "ZYGOTE EQ")

# zygote_eq_perf: CPU cost of the processing modes.
add_executable(zygote_eq_perf PerfTool/Main.cpp)
target_link_libraries(zygote_eq_perf PRIVATE zygote_eq_dsp)
zygote_apply_compiler_options(zygote_eq_perf)
set_target_properties(zygote_eq_perf PROPERTIES FOLDER "ZYGOTE EQ")

# zygote_eq_ui_snapshot: renders the editor off-screen to a PNG (UI review without a host).
if (ZYGOTE_EQ_HAS_PLUGIN)
    add_executable(zygote_eq_ui_snapshot UISnapshot/Main.cpp UISnapshot/Film.cpp UISnapshot/HiddenDesktop.cpp UISnapshot/RealMouse.cpp)
    target_link_libraries(zygote_eq_ui_snapshot PRIVATE zygote_eq_plugin_shared)
    if (MSVC) # symbols, for the stack it prints when something goes wrong
        target_compile_options(zygote_eq_ui_snapshot PRIVATE /Zi)
        target_link_options(zygote_eq_ui_snapshot PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    endif()
    set_target_properties(zygote_eq_ui_snapshot PROPERTIES FOLDER "ZYGOTE EQ")

    # zygote_eq_bench: comparative measurement of VST3 equalizers through one JUCE host (docs/COMPARISON.md).
    add_executable(zygote_eq_bench CompareBench/Main.cpp CompareBench/Bench.cpp CompareBench/Render.cpp)
    target_compile_definitions(zygote_eq_bench PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(zygote_eq_bench PRIVATE
        zygote_eq_dsp juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
    set_target_properties(zygote_eq_bench PROPERTIES FOLDER "ZYGOTE EQ")
endif()

# zygote_eq_host_check: the built VST3 in a host window on a hidden desktop, worked on with real mouse messages.
if (ZYGOTE_EQ_HAS_PLUGIN AND WIN32)
    add_executable(zygote_eq_host_check HostCheck/Main.cpp UISnapshot/HiddenDesktop.cpp UISnapshot/RealMouse.cpp)
    target_compile_definitions(zygote_eq_host_check PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0)
    target_link_libraries(zygote_eq_host_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
    set_target_properties(zygote_eq_host_check PROPERTIES FOLDER "ZYGOTE EQ")
endif()

# zygote_eq_same_sound: two builds of the VST3 with the same sessions, compared bit for bit (nothing old may change).
if (ZYGOTE_EQ_HAS_PLUGIN)
    add_executable(zygote_eq_same_sound SameSound/Main.cpp)
    target_compile_definitions(zygote_eq_same_sound PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(zygote_eq_same_sound PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
    set_target_properties(zygote_eq_same_sound PROPERTIES FOLDER "ZYGOTE EQ")
endif()
