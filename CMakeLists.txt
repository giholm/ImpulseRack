# ==============================================================================
#  ImpulseRack — Dual IR Loader + 5-Slot VST Host
#  CMake build script (no Projucer required)
#
#  JUCE lookup order:
#    1. -DJUCE_DIR=/path/to/JUCE        (a JUCE *source* checkout)
#    2. ../JUCE                          (sibling of this project folder)
#    3. ~/JUCE  (or %USERPROFILE%\JUCE on Windows)
#    4. find_package(JUCE CONFIG)        (an *installed* JUCE; JUCE_DIR may point
#                                         at the folder containing JUCEConfig.cmake)
#    5. -DIMPULSERACK_FETCH_JUCE=ON      (download JUCE 8.0.15 via FetchContent)
#
#  Legacy option names RACKPLUGIN_FETCH_JUCE / RACKPLUGIN_COPY_AFTER_BUILD are
#  still accepted as aliases (older CI workflows pass them).
#  If none of these succeed, configuration stops with a helpful message.
# ==============================================================================
cmake_minimum_required(VERSION 3.22)

# Must be set before project() to take effect on macOS.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

project(ImpulseRack VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(IMPULSERACK_FETCH_JUCE "Download JUCE 8.0.15 with FetchContent if no local JUCE is found" OFF)
option(IMPULSERACK_COPY_AFTER_BUILD "Copy the built plugin into the system plugin folders" OFF)

# Backwards-compatible aliases (pre-rename name of the project). If the legacy
# variable is set on the command line it overrides the new option.
foreach(_opt FETCH_JUCE COPY_AFTER_BUILD)
    if(DEFINED RACKPLUGIN_${_opt})
        message(STATUS "ImpulseRack: RACKPLUGIN_${_opt} is deprecated, use IMPULSERACK_${_opt}")
        set(IMPULSERACK_${_opt} ${RACKPLUGIN_${_opt}} CACHE BOOL "" FORCE)
    endif()
endforeach()

set(JUCE_DIR "" CACHE PATH "Path to a JUCE source checkout (or to an installed JUCE's CMake config folder)")

# ------------------------------------------------------------------------------
#  Locate JUCE
# ------------------------------------------------------------------------------
set(IMPULSERACK_JUCE_FOUND FALSE)

set(_rack_juce_candidates
    "${JUCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE"
    "$ENV{HOME}/JUCE"
    "$ENV{USERPROFILE}/JUCE")

foreach(_cand IN LISTS _rack_juce_candidates)
    if(_cand AND EXISTS "${_cand}/CMakeLists.txt" AND EXISTS "${_cand}/modules/juce_core")
        get_filename_component(_cand_abs "${_cand}" ABSOLUTE)
        message(STATUS "ImpulseRack: using JUCE source tree at ${_cand_abs}")
        add_subdirectory("${_cand_abs}" "${CMAKE_BINARY_DIR}/JUCE")
        set(IMPULSERACK_JUCE_FOUND TRUE)
        break()
    endif()
endforeach()

if(NOT IMPULSERACK_JUCE_FOUND)
    find_package(JUCE CONFIG QUIET)
    if(JUCE_FOUND)
        message(STATUS "ImpulseRack: using installed JUCE package (${JUCE_VERSION})")
        set(IMPULSERACK_JUCE_FOUND TRUE)
    endif()
endif()

if(NOT IMPULSERACK_JUCE_FOUND AND IMPULSERACK_FETCH_JUCE)
    include(FetchContent)
    message(STATUS "ImpulseRack: fetching JUCE 8.0.15 from GitHub (this can take a while)...")
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.15
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
    set(IMPULSERACK_JUCE_FOUND TRUE)
endif()

if(NOT IMPULSERACK_JUCE_FOUND)
    message(FATAL_ERROR
        "\nImpulseRack: JUCE was not found.\n"
        "Do ONE of the following and re-run CMake:\n"
        "  * Clone JUCE 8:  git clone --branch 8.0.15 https://github.com/juce-framework/JUCE.git\n"
        "    and pass its location:   cmake -B build -DJUCE_DIR=/path/to/JUCE\n"
        "  * Place the JUCE checkout next to this project (../JUCE) or in your home folder (~/JUCE)\n"
        "  * Let CMake download it:   cmake -B build -DIMPULSERACK_FETCH_JUCE=ON\n")
endif()

# ------------------------------------------------------------------------------
#  Plugin target
# ------------------------------------------------------------------------------
# Formats not supported on the current platform (e.g. AU on Windows/Linux) are
# skipped automatically by JUCE's CMake API.
# Plugin identity: PLUGIN_MANUFACTURER_CODE + PLUGIN_CODE (Myst / RKPL) define the
# VST3 class ID and the AU component (aufx RKPL Myst). They must never change, so
# DAW sessions saved with the former "RackPlugin" name still find this plugin.
juce_add_plugin(ImpulseRack
    PRODUCT_NAME                "ImpulseRack"
    COMPANY_NAME                "MyStudio"
    BUNDLE_ID                   "com.mystudio.impulserack"
    PLUGIN_MANUFACTURER_CODE    Myst
    PLUGIN_CODE                 RKPL
    FORMATS                     VST3 AU
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE      # forwarded to hosted plugins
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    NEEDS_CURL                  FALSE
    NEEDS_WEB_BROWSER           FALSE
    VST3_CATEGORIES             Fx
    AU_MAIN_TYPE                kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD     ${IMPULSERACK_COPY_AFTER_BUILD})

target_sources(ImpulseRack
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/IRSection.cpp
        Source/VSTHostSection.cpp
        Source/RackLookAndFeel.cpp
        Source/IRSlotComponent.cpp
        Source/PluginSlotComponent.cpp
        Source/PluginLibraryMenu.cpp)

target_compile_definitions(ImpulseRack
    PUBLIC
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        # Enable hosting of VST3 plugins (and AudioUnits on macOS).
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>)

target_link_libraries(ImpulseRack
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ------------------------------------------------------------------------------
#  ImpulseRack Lite — IR loader only (no VST hosting / scanning).
#  Same sources as the full plugin minus the host code, built with IMPULSERACK_LITE=1.
#  Own identity (Myst / IRLt), so it installs side by side with the full version.
# ------------------------------------------------------------------------------
juce_add_plugin(ImpulseRackLite
    PRODUCT_NAME                "ImpulseRack Lite"
    COMPANY_NAME                "MyStudio"
    BUNDLE_ID                   "com.mystudio.impulseracklite"
    PLUGIN_MANUFACTURER_CODE    Myst
    PLUGIN_CODE                 IRLt
    FORMATS                     VST3 AU
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    NEEDS_CURL                  FALSE
    NEEDS_WEB_BROWSER           FALSE
    VST3_CATEGORIES             Fx
    AU_MAIN_TYPE                kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD     ${IMPULSERACK_COPY_AFTER_BUILD})

target_sources(ImpulseRackLite
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/IRSection.cpp
        Source/RackLookAndFeel.cpp
        Source/IRSlotComponent.cpp
        Source/EqSection.cpp
        Source/EqPanel.cpp
        Source/CompSection.cpp
        Source/CompPanel.cpp
        Source/GarianTheme.cpp)

# GARIAN Digital Audio brand assets (Lite GUI): logo lockup + OFL fonts, embedded as BinaryData.
juce_add_binary_data(ImpulseRackLiteAssets
    HEADER_NAME GarianAssets.h
    NAMESPACE   GarianAssets
    SOURCES
        assets/garian/garian_horizontal_dark.png
        assets/fonts/Michroma-Regular.ttf
        assets/fonts/IBMPlexMono-Regular.ttf
        assets/fonts/IBMPlexMono-Medium.ttf
        assets/fonts/DMSerifDisplay-Regular.ttf)

target_compile_definitions(ImpulseRackLite
    PUBLIC
        IMPULSERACK_LITE=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0)

target_link_libraries(ImpulseRackLite
    PRIVATE
        ImpulseRackLiteAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
