cmake_minimum_required(VERSION 3.22)
project(PhoneVerb VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(PhoneVerb
    PRODUCT_NAME "TrapPhone"
    COMPANY_NAME "Mantiskhan"
    PLUGIN_MANUFACTURER_CODE Phvb
    PLUGIN_CODE Pvb1
    FORMATS VST3 Standalone)
target_sources(PhoneVerb PRIVATE Source/Plugin.cpp)
target_compile_definitions(PhoneVerb PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(PhoneVerb
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)
