cmake_minimum_required(VERSION 3.22)

project(T8ME VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime: the .vst3 then loads in FL Studio without needing a
# separate Visual C++ redistributable on the machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(T8ME_BUILD_TESTS "Build the offline DSP test-suite (no JUCE needed)" ON)

# ---------------------------------------------------------------------------
# JUCE: use a local checkout if given (-DJUCE_DIR=C:/path/to/JUCE), otherwise download it.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.14
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
set(T8ME_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND T8ME_FORMATS AU) # FL Studio on macOS can also load AU
endif()

# The V/O/I/D logo (the hand-drawn one from Thesia), in two sizes for normal and high-DPI screens
juce_add_binary_data(T8MEAssets SOURCES assets/logo_1x.png assets/logo_2x.png)

juce_add_plugin(T8ME
    COMPANY_NAME                "V.O.I.D"
    BUNDLE_ID                   com.void.t8me
    # These two codes are the plugin's identity in DAWs: never change them
    PLUGIN_MANUFACTURER_CODE    Smta
    PLUGIN_CODE                 T8me
    FORMATS                     ${T8ME_FORMATS}
    PRODUCT_NAME                "T8ME"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE   # copying into Program Files needs admin rights; see README
    VST3_CATEGORIES             Fx Delay Dynamics
    AU_MAIN_TYPE                kAudioUnitType_Effect)

target_sources(T8ME PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Widgets.cpp)

target_include_directories(T8ME PRIVATE Source)

target_compile_definitions(T8ME PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(T8ME
    PRIVATE
        T8MEAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
if(T8ME_BUILD_TESTS)
    add_executable(t8me_dsp_tests tests/test_engine.cpp)
    target_include_directories(t8me_dsp_tests PRIVATE Source)
    enable_testing()
    add_test(NAME t8me_dsp_tests COMMAND t8me_dsp_tests)
endif()

# ---------------------------------------------------------------------------
# Whole-plugin tests (JUCE): every parameter, sample rate and block size, latency and bypass,
# automation, presets, save / recall, the editor (with screenshots), and the built VST3 loaded
# the way a DAW loads it. The GitHub build runs them on Linux.
option(T8ME_BUILD_HOST_TESTS "Build the whole-plugin and hosted-VST3 tests" OFF)
if(T8ME_BUILD_HOST_TESTS)
    juce_add_console_app(T8MEHostTests PRODUCT_NAME "T8MEHostTests")
    target_sources(T8MEHostTests PRIVATE
        tests/PluginHostTests.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/Widgets.cpp)
    target_include_directories(T8MEHostTests PRIVATE Source)
    target_compile_definitions(T8MEHostTests PRIVATE
        "JucePlugin_Name=\"T8ME\""
        JUCE_PLUGINHOST_VST3=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(T8MEHostTests
        PRIVATE T8MEAssets juce::juce_audio_utils
        PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
