cmake_minimum_required(VERSION 3.22)

# must be set before project()
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

project(INVERSO VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(INVERSO_BUILD_TESTS "Build the command line tests" OFF)

# JUCE: use a local copy in ./JUCE if present, otherwise download it.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(INVERSO_FORMATS VST3 AU)
else()
    set(INVERSO_FORMATS VST3)
endif()

juce_add_plugin(Inverso
    COMPANY_NAME                "HEMPTOTE"
    COMPANY_WEBSITE             "https://soundcloud.com/hemptote"
    BUNDLE_ID                   com.hemptote.inverso
    PLUGIN_MANUFACTURER_CODE    Hmpt
    PLUGIN_CODE                 Invr
    PRODUCT_NAME                "INVERSO"
    FORMATS                     ${INVERSO_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Reverb
    AU_MAIN_TYPE                kAudioUnitType_Effect)

target_sources(Inverso PRIVATE
    Source/Renderer.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/WaveformView.cpp)

target_compile_definitions(Inverso PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_FLAC=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Inverso
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(INVERSO_BUILD_TESTS)
    juce_add_console_app(InversoTests PRODUCT_NAME "InversoTests")
    target_sources(InversoTests PRIVATE tests/TestMain.cpp Source/Renderer.cpp)
    target_include_directories(InversoTests PRIVATE Source)
    target_compile_definitions(InversoTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(InversoTests PRIVATE juce::juce_dsp juce::juce_audio_basics
        PUBLIC juce::juce_recommended_config_flags)
endif()

if(INVERSO_BUILD_TESTS)
    juce_add_gui_app(InversoHostTest PRODUCT_NAME "InversoHostTest")
    target_sources(InversoHostTest PRIVATE tests/HostTest.cpp
        Source/Renderer.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/WaveformView.cpp)
    target_include_directories(InversoHostTest PRIVATE Source)
    target_compile_definitions(InversoHostTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_USE_FLAC=1 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(InversoHostTest PRIVATE juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
endif()
