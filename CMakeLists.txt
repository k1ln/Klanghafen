cmake_minimum_required(VERSION 3.25)
project(Klanghafen VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(HAFEN_BUILD_EXAMPLES "Build the example plugins" ${PROJECT_IS_TOP_LEVEL})

set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES ON CACHE BOOL "" FORCE)  # for the validator
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)           # never install behind your back
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)

# The VST3 SDK asks xcodebuild for a version, which the Command Line Tools
# don't ship. They compile the plugins fine, so answer the check ourselves.
if(APPLE)
    execute_process(COMMAND xcodebuild -version RESULT_VARIABLE _no_xcode OUTPUT_QUIET ERROR_QUIET)
    if(_no_xcode)
        set(ENV{XCODE_VERSION} 15)
        set(XCODE_VERSION 15)
    endif()
endif()

include(FetchContent)
FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG        v3.8.1_build_84
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES base cmake pluginterfaces public.sdk)
FetchContent_MakeAvailable(vst3sdk)

set(HAFEN_ROOT ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "")
include(cmake/HafenPlugin.cmake)
smtg_enable_vst3_sdk()

if(HAFEN_BUILD_EXAMPLES)
    add_subdirectory(examples/gain)
endif()

# Audio code as wasm, in every supported language (see core/hafen_dsp.h).
enable_testing()
set(HAFEN_TOOLS ${CMAKE_SOURCE_DIR}/build/tools)
if(APPLE AND EXISTS ${HAFEN_TOOLS}/zig/zig)
    include(cmake/Dsp.cmake)
else()
    message(STATUS "hafen: wasm DSP builds skipped (run: python3 tools/setup.py; macOS only so far)")
endif()
