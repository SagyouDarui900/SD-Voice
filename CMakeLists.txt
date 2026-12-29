cmake_minimum_required(VERSION 3.22)
project(SD-Voice VERSION 0.2.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
)
FetchContent_MakeAvailable(JUCE)

option(SD_VOICE_COPY_AFTER_BUILD "Copy VST3 plugin after build" OFF)

juce_add_plugin(SD-Voice
    COMPANY_NAME "SD-Audio"
    VERSION 0.2.3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${SD_VOICE_COPY_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE SgDr
    PLUGIN_CODE SdVo
    FORMATS VST3
    PRODUCT_NAME "SD-Voice"
)

# Y2K fonts (Audiowide / ShareTechMono), embedded as BinaryData
# and loaded by the editor (audit fix 2026-12-22; SD-EQ pattern).
# The OFL licence texts stay in Resources/Fonts/ beside the TTFs.
juce_add_binary_data(SD_Voice_Assets SOURCES
    Resources/Fonts/Audiowide-Regular.ttf
    Resources/Fonts/ShareTechMono-Regular.ttf
)

target_sources(SD-Voice PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/VoiceEngine.h
    Source/ui/SDBgaUI.h
    Source/ui/SDCommonUI.h
)

target_compile_definitions(SD-Voice PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

if (MSVC)
    target_compile_options(SD-Voice PRIVATE /utf-8)
endif()

target_link_libraries(SD-Voice PRIVATE
    SD_Voice_Assets
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

# ------------------------------------------------------------------------------
# DSP engine test (plain C++ executable, no JUCE dependency)
# ------------------------------------------------------------------------------
add_executable(VoiceEngineTest Tests/VoiceEngineTest.cpp)
target_include_directories(VoiceEngineTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_compile_features(VoiceEngineTest PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(VoiceEngineTest PRIVATE /W4)
else()
    target_compile_options(VoiceEngineTest PRIVATE -Wall -Wextra)
endif()
add_test(NAME VoiceEngineTest COMMAND VoiceEngineTest)

# ------------------------------------------------------------------------------
# CPU measurement (plain C++ executable, no JUCE dependency).
# Prints per-configuration processing times; always passes (the
# acceptance values are measured on the target PC in REAPER).
# ------------------------------------------------------------------------------
add_executable(VoicePerfTest Tests/VoicePerfTest.cpp)
target_include_directories(VoicePerfTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_compile_features(VoicePerfTest PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(VoicePerfTest PRIVATE /W4)
else()
    target_compile_options(VoicePerfTest PRIVATE -Wall -Wextra)
endif()
add_test(NAME VoicePerfTest COMMAND VoicePerfTest)
set_tests_properties(VoicePerfTest PROPERTIES LABELS "perf")

# ------------------------------------------------------------------------------
# Processor Test (full SDVoiceAudioProcessor end-to-end verification,
# same pattern as SD-Duck / SD-Verb / SD-Blast)
# ------------------------------------------------------------------------------
juce_add_console_app(ProcessorTest PRODUCT_NAME "SDVoice_ProcessorTest")

target_sources(ProcessorTest PRIVATE
    Tests/ProcessorTest.cpp
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/VoiceEngine.h
    Source/ui/SDBgaUI.h
    Source/ui/SDCommonUI.h
)

target_include_directories(ProcessorTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(ProcessorTest PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JucePlugin_Name="SD-Voice"
    JucePlugin_VersionString="${PROJECT_VERSION}"
)

if (MSVC)
    target_compile_options(ProcessorTest PRIVATE /utf-8)
endif()

target_link_libraries(ProcessorTest
    PRIVATE
        SD_Voice_Assets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

add_test(NAME ProcessorTest COMMAND ProcessorTest)
