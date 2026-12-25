# The plugin-format SDKs, pinned. CLAP is the core; clap-wrapper makes the other formats from it.
include(FetchContent)
set(FETCHCONTENT_QUIET TRUE)

FetchContent_Declare(clap
    GIT_REPOSITORY https://github.com/free-audio/clap.git GIT_TAG 1.2.11 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(clap)

# CHOC (ISC license): the system WebView on each platform. Headers only.
FetchContent_Declare(choc
    GIT_REPOSITORY https://github.com/Tracktion/choc.git GIT_TAG 80dac825ed75fc0d44dfe5cf79439f7b5344cbb4
    SOURCE_SUBDIR none)
FetchContent_MakeAvailable(choc)

# VST3 SDK, including Steinberg's validator. The version clap-wrapper is written against:
# 3.8.1 does not compile with it.
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES ON CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
if(APPLE)
    # The SDK asks xcodebuild for a version, which the Command Line Tools don't have.
    execute_process(COMMAND xcodebuild -version RESULT_VARIABLE _no_xcode OUTPUT_QUIET ERROR_QUIET)
    if(_no_xcode)
        set(ENV{XCODE_VERSION} 15)
        set(XCODE_VERSION 15)
    endif()
endif()
FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git GIT_TAG v3.8.0_build_66 GIT_SHALLOW TRUE
    GIT_SUBMODULES base cmake pluginterfaces public.sdk)
FetchContent_MakeAvailable(vst3sdk)
set(VST3_SDK_ROOT ${vst3sdk_SOURCE_DIR})

# LV2: headers only.
FetchContent_Declare(lv2
    GIT_REPOSITORY https://github.com/lv2/lv2.git GIT_TAG v1.18.10 GIT_SHALLOW TRUE SOURCE_SUBDIR none)
FetchContent_MakeAvailable(lv2)

if(APPLE)
    FetchContent_Declare(audiounitsdk
        GIT_REPOSITORY https://github.com/apple/AudioUnitSDK.git GIT_TAG AudioUnitSDK-1.1.0
        GIT_SHALLOW TRUE SOURCE_SUBDIR none) # download only
    FetchContent_MakeAvailable(audiounitsdk)
    set(AUDIOUNIT_SDK_ROOT ${audiounitsdk_SOURCE_DIR})
endif()

# AAX (Pro Tools): off unless asked for, because Avid's SDK is GPL3, or needs Avid's own license.
# See docs/guide.md. -DAAX_SDK_ROOT=<folder> uses your copy of the SDK instead of this one.
option(HAFEN_AAX "Also build AAX for Pro Tools (macOS, and Windows on x64 with MSVC)" OFF)
if(HAFEN_AAX AND NOT (APPLE OR MSVC))
    message(STATUS "hafen: no AAX here, it exists on macOS and Windows (MSVC) only")
elseif(HAFEN_AAX AND NOT AAX_SDK_ROOT)
    FetchContent_Declare(aaxsdk
        GIT_REPOSITORY https://github.com/audiosdk/aax.git GIT_TAG faf5d8e2c339b1c6053d86501465e5679b16314e
        SOURCE_SUBDIR none) # 2.8.1 without the examples; clap-wrapper loses its own download
    FetchContent_MakeAvailable(aaxsdk)
    set(AAX_SDK_ROOT ${aaxsdk_SOURCE_DIR})
endif()

# For the rest (RtAudio and friends, used by the standalone app).
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON CACHE BOOL "")
FetchContent_Declare(clap_wrapper
    GIT_REPOSITORY https://github.com/free-audio/clap-wrapper.git GIT_TAG v0.18.0 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(clap_wrapper)

# Fixes for clap-wrapper 0.18.0, each a small change to its code.
function(hafen_patch_wrapper name old new)
    set(file ${clap_wrapper_SOURCE_DIR}/src/${name})
    file(READ ${file} source)
    string(FIND "${source}" "${new}" done)
    if(done EQUAL -1)
        string(REPLACE "${old}" "${new}" patched "${source}")
        if(patched STREQUAL source)
            message(FATAL_ERROR "hafen: a clap-wrapper fix no longer applies, check cmake/Sdks.cmake")
        endif()
        file(WRITE ${file} "${patched}")
    endif()
endfunction()

# A change made in the plugin's window reaches the VST3 host but is not stored in the parameter,
# so the host reads the old value back.
set(_old "        performEdit(param->getInfo().id, param->asVst3Value(v));")
hafen_patch_wrapper(wrapasvst3.cpp "${_old}"
    "        param->setNormalized(param->asVst3Value(v)); // hafen: hosts read it back\n${_old}")

# The preset list is read on a thread and not waited for, so the first instance of a plugin
# showed an empty one. (The Audio Unit side waits like this.)
set(_old "  const auto presetCount = _presetIndex->isComplete() ? _presetIndex->size() : 0;")
hafen_patch_wrapper(wrapasvst3.cpp "${_old}"
    "  _presetIndex->waitUntilComplete(1000); // hafen: list them from the first instance\n${_old}")

# Which preset a 0..1 value means: VST3's rule for a list, so REAPER's third entry is the third.
hafen_patch_wrapper(detail/vst3/process.cpp
    "const auto index = static_cast<int64_t>(param->asClapValue(value) + 0.5);"
    "const auto index = std::min<int64_t>(param->getInfo().stepCount, static_cast<int64_t>(value * (param->getInfo().stepCount + 1) + 1e-6)); // hafen")

# Knobs renamed while running: the names were read as ASCII (every UTF-8 byte became a character of
# its own), and the short name, which some hosts show, kept the old one.
hafen_patch_wrapper(wrapasvst3.cpp
    "str8ToStr16(p->getInfo().title, info.name, str16BufferSize(p->getInfo().title));"
    "utf8_to_utf16l(info.name, (uint16_t *)p->getInfo().title, str16BufferSize(p->getInfo().title)); // hafen: UTF-8\n        utf8_to_utf16l(info.name, (uint16_t *)p->getInfo().shortTitle, str16BufferSize(p->getInfo().shortTitle));")

# AAX: a plugin without inputs was given an input format that does not exist, and the format of the
# main input was read from the main output.
hafen_patch_wrapper(detail/aax/audioconfig.cpp
    "uint32_t informat = 0, outformat = 0;"
    "uint32_t informat = AAX_eStemFormat_None, outformat = AAX_eStemFormat_None;")
set(_file ${clap_wrapper_SOURCE_DIR}/src/detail/aax/audioconfig.cpp)
file(READ ${_file} _source)
string(REGEX REPLACE "(numinputs > 0\\)[ \t\r\n]*{[ \t\r\n]*ext_aud->get\\(tmpplug, 0, )false" "\\1true" _patched "${_source}")
if(NOT _patched STREQUAL _source)
    file(WRITE ${_file} "${_patched}")
elseif(NOT _source MATCHES "numinputs > 0\\)[ \t\r\n]*{[ \t\r\n]*ext_aud->get\\(tmpplug, 0, true")
    message(FATAL_ERROR "hafen: a clap-wrapper fix no longer applies, check cmake/Sdks.cmake")
endif()
