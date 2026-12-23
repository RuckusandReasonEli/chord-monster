cmake_minimum_required(VERSION 3.22)

# Must come before project(), or CMake ignores it and the plug-in
# only loads on the macOS version it was built on.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS supported")
project(ChordMonster VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is downloaded at configure time unless a local copy is given with -DJUCE_DIR=...
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

option(CM_BUILD_TESTS "Build the offline render test" OFF)

# The panel and its fonts, served to the plug-in window from memory.
file(GLOB CM_UI_FILES CONFIGURE_DEPENDS ui/index.html ui/fonts/*.woff2)
juce_add_binary_data(ChordMonsterUI SOURCES ${CM_UI_FILES})

juce_add_plugin(ChordMonster
    COMPANY_NAME "Eli Lie Labs"
    COMPANY_WEBSITE "https://eliliemusic.com"
    BUNDLE_ID com.elilielabs.chordmonster
    PRODUCT_NAME "Chord Monster"
    PLUGIN_MANUFACTURER_CODE Elil
    PLUGIN_CODE Chmo
    FORMATS AU VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    NEEDS_WEB_BROWSER TRUE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(ChordMonster PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(ChordMonster PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ChordMonster
    PRIVATE
        ChordMonsterUI
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(CM_BUILD_TESTS)
    juce_add_console_app(RenderTest PRODUCT_NAME "RenderTest")
    target_sources(RenderTest PRIVATE tests/RenderTest.cpp Source/PluginProcessor.cpp)
    target_include_directories(RenderTest PRIVATE Source)
    target_compile_definitions(RenderTest PRIVATE CM_HEADLESS=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(RenderTest PRIVATE
        juce::juce_audio_utils juce::juce_dsp juce::juce_audio_formats
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
