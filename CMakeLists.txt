cmake_minimum_required(VERSION 3.22)

# Release builds pass the CalVer tag (CI does); every other build is the 0.1.0 dev version.
include(cmake/FractalVersion.cmake)
set(FRACTAL_RELEASE_TAG "" CACHE STRING "Release tag, vYYYY.M.D[.N]; empty for a dev build")
set(FRACTAL_VERSION 0.1.0)
set(FRACTAL_AU_VERSION "")
if(NOT FRACTAL_RELEASE_TAG STREQUAL "")
  fractal_parse_tag("${FRACTAL_RELEASE_TAG}" FRACTAL_VERSION FRACTAL_AU_VERSION tag_error)
  if(tag_error)
    message(FATAL_ERROR "Bad release tag '${FRACTAL_RELEASE_TAG}': ${tag_error}")
  endif()
endif()
project(FractalArp VERSION ${FRACTAL_VERSION} LANGUAGES C CXX)
message(STATUS "Fractal Arp version ${PROJECT_VERSION}")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FRACTAL_BUILD_PLUGIN "Build the JUCE plugin (fetches JUCE)" ON)

# ---- engine tests (no JUCE) ----
enable_testing()
add_executable(FractalEngineTests Tests/FractalEngineTests.cpp)
target_include_directories(FractalEngineTests PRIVATE Source)
if(MSVC)
  target_compile_options(FractalEngineTests PRIVATE /W4 /WX /permissive-)
else()
  target_compile_options(FractalEngineTests PRIVATE -Wall -Wextra)   # MSVC build is the /WX gate
endif()
add_test(NAME FractalEngineTests COMMAND FractalEngineTests)
add_test(NAME FractalVersionTests COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/Tests/VersionTests.cmake)

# ---- plugin ----
if(FRACTAL_BUILD_PLUGIN)
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.8
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)

  set(FRACTAL_FORMATS VST3 Standalone)
  set(FRACTAL_MIDI_FORMATS VST3)
  if(APPLE)
    list(APPEND FRACTAL_FORMATS AU)
    list(APPEND FRACTAL_MIDI_FORMATS AU)   # AU MIDI effect (aumi)
  endif()

  set(FRACTAL_SHARED_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/TimelineComponent.cpp)

  # Settings shared by both plugin targets.
  function(fractal_configure_target tgt midi_fx)
    target_sources(${tgt} PRIVATE ${FRACTAL_SHARED_SOURCES})
    target_include_directories(${tgt} PRIVATE Source)
    target_compile_definitions(${tgt} PUBLIC
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
      JUCE_VST3_CAN_REPLACE_VST2=0
      FRACTAL_MIDI_FX=${midi_fx})
    target_link_libraries(${tgt}
      PRIVATE juce::juce_audio_utils
      PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    if(MSVC)
      target_compile_options(${tgt} PRIVATE /W4 /WX /permissive-)
    endif()
  endfunction()

  # ---- instrument build (unchanged behaviour) ----
  juce_add_plugin(FractalArp
    COMPANY_NAME "FractalArp"
    PLUGIN_MANUFACTURER_CODE Frct
    PLUGIN_CODE Farp
    FORMATS ${FRACTAL_FORMATS}
    PRODUCT_NAME "Fractal Arp"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    PRODUCES_MIDI_OUTPUT TRUE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)
  fractal_configure_target(FractalArp 0)

  # ---- MIDI note effect build: no audio buses, no synth/delay ----
  juce_add_plugin(FractalArpMidi
    COMPANY_NAME "FractalArp"
    PLUGIN_MANUFACTURER_CODE Frct
    PLUGIN_CODE FarM
    FORMATS ${FRACTAL_MIDI_FORMATS}
    PRODUCT_NAME "Fractal Arp MIDI"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT TRUE
    PRODUCES_MIDI_OUTPUT TRUE
    VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD FALSE)
  fractal_configure_target(FractalArpMidi 1)

  if(APPLE AND FRACTAL_AU_VERSION)
    fractal_set_au_version(FractalArp_AU ${FRACTAL_AU_VERSION})
    fractal_set_au_version(FractalArpMidi_AU ${FRACTAL_AU_VERSION})
  endif()

  # ---- processor tests (one per variant) ----
  foreach(variant IN ITEMS 0 1)
    set(tname FractalProcessorTests${variant})
    add_executable(${tname} Tests/ProcessorTests.cpp Source/PluginProcessor.cpp)
    target_include_directories(${tname} PRIVATE Source)
    target_compile_definitions(${tname} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1 FRACTAL_NO_EDITOR=1 FRACTAL_MIDI_FX=${variant})
    target_link_libraries(${tname} PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    if(MSVC)
      target_compile_options(${tname} PRIVATE /W4 /WX /permissive-)
    endif()
    add_test(NAME ${tname} COMMAND ${tname})
  endforeach()
endif()
