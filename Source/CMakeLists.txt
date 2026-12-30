# ------------------------------------------------------------------------------
#  Shared plugin code
#  An INTERFACE library holding the processor, editor, parameter and preset sources, so that the
#  plugin target, the tools and the integration tests compile exactly the same code.
# ------------------------------------------------------------------------------
add_library(zygote_eq_plugin_shared INTERFACE)

# Factory presets are embedded in the binary so the plugin never depends on installed files.
file(GLOB_RECURSE ZYGOTE_EQ_FACTORY_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/Resources/Presets/Factory/*.json")
if (ZYGOTE_EQ_FACTORY_PRESET_FILES)
    juce_add_binary_data(zygote_eq_factory_presets
        HEADER_NAME ZygoteEqFactoryPresets.h
        NAMESPACE ZygoteEqFactoryPresets
        SOURCES ${ZYGOTE_EQ_FACTORY_PRESET_FILES})
    set_target_properties(zygote_eq_factory_presets PROPERTIES FOLDER "ZYGOTE EQ")
    target_link_libraries(zygote_eq_plugin_shared INTERFACE zygote_eq_factory_presets)
endif()

target_sources(zygote_eq_plugin_shared INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor/PluginProcessor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor/MaskingRegistry.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor/AdviceService.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginEditor/PluginEditor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters/ParameterLayout.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters/ValueText.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters/LegacyState.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Presets/PresetManager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Utilities/PreciseSleep.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/Atlas.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/DrawList.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/GlRenderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/SoftwareRenderer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphScene.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphSceneDraw.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphSceneHud.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphInteraction.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphAdvice.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphSceneAdvice.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/GraphView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/BarButton.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/MorphStrip.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/PresetBar.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/PresetBrowser.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/ZygoteLookAndFeel.cpp"
)

target_include_directories(zygote_eq_plugin_shared INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(zygote_eq_plugin_shared INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    ZYGOTE_EQ_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(zygote_eq_plugin_shared INTERFACE
    zygote_eq_dsp
    juce::juce_audio_utils
    juce::juce_opengl
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ------------------------------------------------------------------------------
#  Plugin target
# ------------------------------------------------------------------------------
juce_add_plugin(ZygoteEQ
    COMPANY_NAME                "ZygoteCode"
    COMPANY_WEBSITE             "https://github.com/ZygoteCode/ZYGOTE-EQ"
    BUNDLE_ID                   "com.zygotecode.zygoteeq"
    PLUGIN_MANUFACTURER_CODE    Zygt
    PLUGIN_CODE                 ZgEq
    PRODUCT_NAME                "ZYGOTE EQ"
    PLUGIN_NAME                 "ZYGOTE EQ"
    DESCRIPTION                 "Equalizer played on the graph"
    VERSION                     "${PROJECT_VERSION}"
    FORMATS                     VST3 Standalone
    VST3_CATEGORIES             Fx EQ
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE   # MIDI learn (controllers only; the audio path ignores notes)
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     ${ZYGOTE_EQ_COPY_PLUGIN}
    VST3_AUTO_MANIFEST          TRUE
)

target_link_libraries(ZygoteEQ PRIVATE zygote_eq_plugin_shared)
set_target_properties(ZygoteEQ PROPERTIES FOLDER "ZYGOTE EQ")
