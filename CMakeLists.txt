cmake_minimum_required(VERSION 3.22)

project(PhoneVerb VERSION 18.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ==============================================================================
# 1. Auto-Download Microsoft Edge WebView2 SDK on Windows (Zero Manual Setup)
# ==============================================================================
if (WIN32)
    set(WV2_VERSION "1.0.2903.40")
    set(WV2_ROOT    "${CMAKE_BINARY_DIR}/_deps/webview2_pkg")
    set(WV2_PKG_DIR "${WV2_ROOT}/Microsoft.Web.WebView2.${WV2_VERSION}")

    if (NOT EXISTS "${WV2_PKG_DIR}/build/native/include/WebView2.h")
        message(STATUS "Downloading Microsoft.Web.WebView2 ${WV2_VERSION} for Googol Pro Browser...")
        file(MAKE_DIRECTORY "${WV2_PKG_DIR}")
        file(DOWNLOAD
            "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${WV2_VERSION}"
            "${WV2_ROOT}/webview2.nupkg"
            SHOW_PROGRESS
            STATUS WV2_DL_STATUS
        )
        list(GET WV2_DL_STATUS 0 WV2_DL_CODE)
        if (WV2_DL_CODE EQUAL 0)
            file(ARCHIVE_EXTRACT
                INPUT "${WV2_ROOT}/webview2.nupkg"
                DESTINATION "${WV2_PKG_DIR}"
            )
        else()
            message(WARNING "Direct WebView2 download failed (${WV2_DL_STATUS}); trying nuget CLI fallback...")
            execute_process(
                COMMAND nuget install Microsoft.Web.WebView2 -Version ${WV2_VERSION} -OutputDirectory "${WV2_ROOT}"
                RESULT_VARIABLE NUGET_RES
            )
            if (NOT NUGET_RES EQUAL 0)
                message(FATAL_ERROR "Failed to fetch Microsoft.Web.WebView2 NuGet package.")
            endif()
        endif()
    endif()

    set(JUCE_WEBVIEW2_PACKAGE_LOCATION "${WV2_ROOT}" CACHE PATH "WebView2 NuGet root" FORCE)
endif()

# ==============================================================================
# 2. Load JUCE (Uses Local JUCE/ Folder If Present, Otherwise Fetches JUCE 8)
# ==============================================================================
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.6
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

# ==============================================================================
# 3. TrapPhone / PhoneVerb OS 18 VST3 Plugin Target
# ==============================================================================
juce_add_plugin(PhoneVerb
    COMPANY_NAME                "TrapPhone"
    PLUGIN_MANUFACTURER_CODE    TrPh
    PLUGIN_CODE                 PhVb
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    NEEDS_WEBVIEW2              TRUE
    FORMATS                     VST3 Standalone
    PRODUCT_NAME                "PhoneVerb"
)

# Automatically pick up Plugin.cpp (and any additional .cpp files in Source/)
file(GLOB_RECURSE PHONEVERB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
)

target_sources(PhoneVerb PRIVATE ${PHONEVERB_SOURCES})

target_include_directories(PhoneVerb PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
)

target_compile_definitions(PhoneVerb
    PUBLIC
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
        NOMINMAX
)

target_link_libraries(PhoneVerb
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_graphics
        juce::juce_data_structures
        juce::juce_events
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
)

if (WIN32)
    target_link_libraries(PhoneVerb PRIVATE
        mfplat
        mfreadwrite
        mfuuid
        shlwapi
        ole32
        propsys
    )
endif()

if (MSVC)
    target_compile_options(PhoneVerb PRIVATE /bigobj /utf-8)
endif()
