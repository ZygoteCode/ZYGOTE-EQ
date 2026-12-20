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
    add_executable(zygote_eq_ui_snapshot UISnapshot/Main.cpp)
    target_link_libraries(zygote_eq_ui_snapshot PRIVATE zygote_eq_plugin_shared)
    set_target_properties(zygote_eq_ui_snapshot PROPERTIES FOLDER "ZYGOTE EQ")
endif()
