cmake_minimum_required(VERSION 3.22)
project(FractalArp VERSION 0.1.0 LANGUAGES C CXX)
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
  target_compile_options(FractalEngineTests PRIVATE -Wall -Wextra -Werror)
endif()
add_test(NAME FractalEngineTests COMMAND FractalEngineTests)

# ---- plugin ----
if(FRACTAL_BUILD_PLUGIN)
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.8
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)

  set(FRACTAL_FORMATS VST3 Standalone)
  if(APPLE)
    list(APPEND FRACTAL_FORMATS AU)
  endif()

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

  target_sources(FractalArp PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/TimelineComponent.cpp)
  target_include_directories(FractalArp PRIVATE Source)
  target_compile_definitions(FractalArp PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(FractalArp
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
  if(MSVC)
    target_compile_options(FractalArp PRIVATE /W4 /WX /permissive-)
  endif()
endif()
