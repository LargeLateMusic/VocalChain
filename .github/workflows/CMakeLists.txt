cmake_minimum_required(VERSION 3.22)
project(LateReactzVocalChain VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com
    GIT_TAG 8.0.4
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(LateReactzVocalChain
    COMPANY_NAME "Late Reactz"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE Lrtz
    PLUGIN_CODE Vchn
    FORMATS VST3 AU
    PRODUCT_NAME "Late Reactz Vocal Chain"
)

juce_generate_juce_header(LateReactzVocalChain)

target_sources(LateReactzVocalChain
    PRIVATE
        PluginProcessor.cpp
        PluginEditor.cpp
)

target_compile_definitions(LateReactzVocalChain
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_WINDOWS_CONTENT=0
)

target_link_libraries(LateReactzVocalChain
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
