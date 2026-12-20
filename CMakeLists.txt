cmake_minimum_required(VERSION 3.22)

# Universal binary (Apple Silicon + Intel). Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build architectures for macOS")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(ChaosPedals VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#------------------------------------------------------------------------------
# JUCE: use a local checkout if you have one (-DCHAOS_JUCE_DIR=/path/to/JUCE),
# otherwise download it automatically on first configure.
set(CHAOS_JUCE_TAG "8.0.15" CACHE STRING "JUCE git tag to download when CHAOS_JUCE_DIR is not set")
set(CHAOS_JUCE_DIR "" CACHE PATH "Path to an existing JUCE checkout (optional)")

if(CHAOS_JUCE_DIR)
    add_subdirectory(${CHAOS_JUCE_DIR} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${CHAOS_JUCE_TAG}
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
endif()

#------------------------------------------------------------------------------
if(APPLE)
    set(CHAOS_FORMATS AU VST3 Standalone)
else()
    set(CHAOS_FORMATS VST3 Standalone)
endif()

juce_add_plugin(ChaosPedals
    COMPANY_NAME                "ChaosPedals"
    PRODUCT_NAME                "Chaos Pedals"
    BUNDLE_ID                   "com.chaospedals.chaospedals"
    PLUGIN_MANUFACTURER_CODE    Chps
    PLUGIN_CODE                 Chpd
    FORMATS                     ${CHAOS_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    AU_MAIN_TYPE                kAudioUnitType_Effect
    VST3_CATEGORIES             Fx Distortion
    COPY_PLUGIN_AFTER_BUILD     TRUE)      # installs AU / VST3 into ~/Library/Audio/Plug-Ins after each build

target_sources(ChaosPedals PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(ChaosPedals PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ChaosPedals
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

#------------------------------------------------------------------------------
# Optional: JUCE-free DSP tests.   cmake -B build -DCHAOS_BUILD_TESTS=ON && cmake --build build --target dsp_test
option(CHAOS_BUILD_TESTS "Build the standalone DSP tests" OFF)
if(CHAOS_BUILD_TESTS)
    foreach(t dsp_test fuzz_gate_test chaos_test preamp_test)
        add_executable(${t} tests/${t}.cpp)
        target_include_directories(${t} PRIVATE Source/dsp)
    endforeach()

    # Renders the editor to PNG files (one per pedal) without a display.
    add_executable(editor_snapshot tests/editor_snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(editor_snapshot PRIVATE
        JucePlugin_Name="Chaos Pedals"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(editor_snapshot
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags)

    # Loads the real processor and editor without a host (no audio device or display needed).
    add_executable(processor_test tests/processor_test.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(processor_test PRIVATE
        JucePlugin_Name="Chaos Pedals"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(processor_test
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()
