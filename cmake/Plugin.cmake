# hafen_add_plugin() turns one .wasm module into every plugin format.
# CLAP, VST3, LV2 and WebCLAP everywhere, AUv2 on macOS, a standalone app where it can be built.
# Results land in build/plugins/.

# Drop what a plugin does not need. On Linux also hide Wasmtime's symbols, so two plugins
# that both carry it cannot clash inside one DAW.
if(APPLE)
    set(CMAKE_MODULE_LINKER_FLAGS_RELEASE "-Wl,-dead_strip -Wl,-x")
elseif(UNIX)
    set(CMAKE_MODULE_LINKER_FLAGS_RELEASE "-Wl,--gc-sections -Wl,-s -Wl,--exclude-libs,libwasmtime.a")
endif()

# Wasmtime, linked statically so a plugin is self-contained.
set(_wasmtime ${HAFEN_TOOLS}/wasmtime)
add_library(hafen_wasmtime INTERFACE)
target_include_directories(hafen_wasmtime INTERFACE ${_wasmtime}/include)
if(WIN32)
    target_compile_definitions(hafen_wasmtime INTERFACE WASM_API_EXTERN= WASI_API_EXTERN=)
    target_link_libraries(hafen_wasmtime INTERFACE ${_wasmtime}/lib/wasmtime.lib
        ws2_32 advapi32 userenv ntdll shell32 ole32 bcrypt)
elseif(APPLE)
    # load_hidden: Wasmtime's symbols are not exported by the plugin.
    target_link_options(hafen_wasmtime INTERFACE "SHELL:-Wl,-load_hidden,${_wasmtime}/lib/libwasmtime.a")
    target_link_libraries(hafen_wasmtime INTERFACE "-framework CoreFoundation" "-framework Security" iconv)
else()
    target_link_libraries(hafen_wasmtime INTERFACE ${_wasmtime}/lib/libwasmtime.a pthread dl m)
endif()

# The plugin side of the contract, the same for every language.
add_library(hafen_host STATIC ${HAFEN_ROOT}/core/host/engine.cpp ${HAFEN_ROOT}/core/host/engine_wasmtime.cpp
    ${HAFEN_ROOT}/core/host/reload.cpp)
target_include_directories(hafen_host PUBLIC ${HAFEN_ROOT}/core ${HAFEN_ROOT}/core/host)
target_link_libraries(hafen_host PUBLIC hafen_wasmtime)
target_compile_features(hafen_host PRIVATE cxx_std_20) # private: it must not reach the wrappers
set_target_properties(hafen_host PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)

option(HAFEN_WCLAP "Also build every plugin as a WebCLAP" ON)

# The macOS standalone app needs ibtool, which only full Xcode has.
set(HAFEN_STANDALONE ON)
if(APPLE)
    execute_process(COMMAND xcrun --find ibtool RESULT_VARIABLE _no_ibtool OUTPUT_QUIET ERROR_QUIET)
    if(_no_ibtool)
        set(HAFEN_STANDALONE OFF)
        message(STATUS "hafen: no standalone apps, they need full Xcode (ibtool)")
    endif()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/Exports.cmake)

# hafen_add_plugin(<target> WASM <file> WASM_TARGET <target> ID <clap id> NAME <name> AU_CODE <4 chars>
#                  AU_TYPE <aufx|aumf|aumu> DIR <plugin folder> GENERATED <folder with plugin_manifest.h>
#                  [POOL <n>]) n > 0: replaceable code; CLAP, VST3, AU and AAX only
function(hafen_add_plugin target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG ""
        "WASM;WASM_TARGET;ID;NAME;AU_CODE;AU_TYPE;DIR;GENERATED;POOL;VERSION;AU_MANUFACTURER;AU_MANUFACTURER_NAME;OUTPUT_NAME;JUCE"
        "NATIVE;UI;NOTICES")
    if(NOT ARG_OUTPUT_NAME)
        set(ARG_OUTPUT_NAME ${target})
    endif()

    # The module is compiled into the binary: a .clap on Windows and Linux is a single file.
    set(gen ${ARG_GENERATED})
    add_custom_command(OUTPUT ${gen}/dsp_wasm.h
        COMMAND ${CMAKE_COMMAND} -DIN=${ARG_WASM} -DOUT=${gen}/dsp_wasm.h -P ${HAFEN_ROOT}/cmake/Embed.cmake
        DEPENDS ${ARG_WASM} ${HAFEN_ROOT}/cmake/Embed.cmake VERBATIM)

    set(host ${HAFEN_ROOT}/core/host)
    add_library(${target}_impl STATIC ${host}/clap_plugin.cpp ${host}/process.cpp ${host}/ports.cpp ${host}/gui.cpp
        ${host}/presets.cpp ${host}/user_presets.cpp ${host}/pool.cpp ${host}/services.cpp ${host}/product.cpp
        ${host}/dialog.cpp ${host}/menu.cpp
        ${gen}/dsp_wasm.h)
    hafen_ui_files(${target}_impl ${ARG_DIR} ${gen} ${ARG_UI})
    if(MSVC) # names in plugin.json may be any language
        target_compile_options(${target}_impl PRIVATE /utf-8)
    endif()
    add_dependencies(${target}_impl ${ARG_WASM_TARGET})
    target_include_directories(${target}_impl PRIVATE ${gen} ${clap_wrapper_SOURCE_DIR}/include) # clapwrapper/vst3.h
    target_link_libraries(${target}_impl PUBLIC hafen_host hafen_ui clap)
    if(HAFEN_DEV)
        cmake_path(GET ARG_WASM FILENAME live)
        target_compile_definitions(${target}_impl PRIVATE HAFEN_DEV_WASM="${CMAKE_BINARY_DIR}/live/${live}")
    endif()
    set_target_properties(${target}_impl PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
    if(ARG_NATIVE) # the plugin's own C++ (core/host/app.h)
        foreach(source IN LISTS ARG_NATIVE)
            target_sources(${target}_impl PRIVATE ${ARG_DIR}/${source})
        endforeach()
        target_compile_definitions(${target}_impl PRIVATE HAFEN_APP)
        target_include_directories(${target}_impl PRIVATE ${choc_SOURCE_DIR})
    endif()

    # The license texts of everything in the plugin, to go into each bundle.
    set(notices ${gen}/THIRD_PARTY_LICENSES.txt)
    set(texts "Klanghafen=${HAFEN_ROOT}/LICENSE.md")
    foreach(file IN LISTS ARG_NOTICES) # the plugin's own
        cmake_path(ABSOLUTE_PATH file BASE_DIRECTORY ${ARG_DIR} NORMALIZE)
        cmake_path(GET file FILENAME name)
        list(APPEND texts "${ARG_NAME}: ${name}=${file}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
    endforeach()
    list(APPEND texts
        "Wasmtime=${_wasmtime}/LICENSE"
        "CLAP=${clap_SOURCE_DIR}/LICENSE"
        "clap-wrapper=${clap_wrapper_SOURCE_DIR}/LICENSE"
        "VST3 SDK=${vst3sdk_SOURCE_DIR}/LICENSE.txt"
        "choc=${choc_SOURCE_DIR}/LICENSE.md"
        "Synthesis ToolKit (parts of the sound library)=${HAFEN_ROOT}/lib/LICENSE-STK.txt"
        "LV2=${lv2_SOURCE_DIR}/COPYING"
        "Microsoft WebView2 loader (Windows)=${choc_SOURCE_DIR}/choc/gui/choc_WebView.h")
    if(APPLE)
        list(APPEND texts "AudioUnitSDK=${audiounitsdk_SOURCE_DIR}/LICENSE.txt")
    endif()
    execute_process(COMMAND ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/notices.py ${notices} ${texts}
        COMMAND_ERROR_IS_FATAL ANY)

    set(formats CLAP VST3)
    if(APPLE)
        list(APPEND formats AUV2)
    endif()
    if(HAFEN_AAX AND NOT HAFEN_DEV AND DEFINED AAX_SDK_ROOT)
        # What clap-wrapper can describe to Pro Tools: a mono or stereo main bus, one output bus.
        if(PLUGIN_IN_CHANNELS MATCHES "^[012](,|$)" AND PLUGIN_OUT_CHANNELS MATCHES "^[12]$")
            list(APPEND formats AAX)
        else()
            message(STATUS "hafen: ${target} gets no AAX, that needs mono or stereo and one output")
        endif()
    endif()
    set(standalone "")
    if(HAFEN_STANDALONE)
        set(standalone STANDALONE_CONFIGURATIONS standalone "${ARG_NAME}" "${ARG_ID}")
    endif()
    make_clapfirst_plugins(
        TARGET_NAME ${target}
        IMPL_TARGET ${target}_impl
        ENTRY_SOURCE ${HAFEN_ROOT}/core/host/entry.cpp
        OUTPUT_NAME "${ARG_OUTPUT_NAME}"
        BUNDLE_IDENTIFIER ${ARG_ID}
        BUNDLE_VERSION ${ARG_VERSION}
        COPY_AFTER_BUILD FALSE # never install behind your back
        WINDOWS_FOLDER_VST3 TRUE
        PLUGIN_FORMATS ${formats}
        ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugins
        AUV2_MANUFACTURER_NAME "${ARG_AU_MANUFACTURER_NAME}"
        AUV2_MANUFACTURER_CODE "${ARG_AU_MANUFACTURER}"
        AUV2_SUBTYPE_CODE "${ARG_AU_CODE}"
        AUV2_INSTRUMENT_TYPE "${ARG_AU_TYPE}"
        ${standalone})

    if(ARG_JUCE AND TARGET ${target}_auv2) # read and write the state where JUCE's Audio Units keep it
        target_compile_definitions(${target}_auv2 PRIVATE DICTIONARY_STREAM_FORMAT_JUCE=1)
    endif()

    if(TARGET ${target}_aax) # as in Lv2.cmake: its import library must not collide with the CLAP's
        set_target_properties(${target}_aax PROPERTIES
            ARCHIVE_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/aax-lib/${target}>")
    endif()

    if(APPLE)
        # clap-wrapper copies the Audio Unit's Info.plist in only when it relinks, and every
        # re-configure resets it. Copy it on each build, or macOS does not see the plugin.
        set(plist $<TARGET_FILE_DIR:${target}_auv2>/../Info.plist)
        add_custom_target(${target}_auv2_plist ALL
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${CMAKE_BINARY_DIR}/${target}_auv2-build-helper-output/auv2_Info.plist ${plist}
            COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:${target}_auv2>
            VERBATIM)
        add_dependencies(${target}_auv2_plist ${target}_auv2)
        add_test(NAME au_plist_${target}
            COMMAND plutil -extract AudioComponents.0.subtype raw ${plist})
        set_tests_properties(au_plist_${target} PROPERTIES PASS_REGULAR_EXPRESSION "^${ARG_AU_CODE}")
    endif()

    if(ARG_POOL AND NOT HAFEN_DEV)
        hafen_one_program(${target} ${ARG_DIR} ${gen} "${ARG_NAME}")
    endif()

    if(NOT HAFEN_DEV)
        set(folders "")
        set(bundles "")
        set(built "")
        foreach(format clap vst3 auv2 aax standalone)
            set(t ${target}_${format})
            if(NOT TARGET ${t})
                continue()
            endif()
            list(APPEND built ${t})
            if(APPLE)
                list(APPEND folders $<TARGET_BUNDLE_CONTENT_DIR:${t}>/Resources)
                list(APPEND bundles $<TARGET_BUNDLE_DIR:${t}>)
            elseif(format STREQUAL "vst3" OR format STREQUAL "aax") # a folder: Contents/<system>/binary
                list(APPEND folders $<PATH:GET_PARENT_PATH,$<TARGET_FILE_DIR:${t}>>/Resources)
            elseif(format STREQUAL "clap") # one file: the licenses lie beside it
                add_custom_command(TARGET ${t} POST_BUILD VERBATIM COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${notices} "$<TARGET_FILE_DIR:${t}>/${ARG_OUTPUT_NAME}.clap.LICENSES.txt")
            else()
                list(APPEND folders $<TARGET_FILE_DIR:${t}>)
            endif()
        endforeach()
        add_custom_target(${target}_notices ALL VERBATIM
            COMMAND ${CMAKE_COMMAND} -DFILE=${notices} "-DFOLDERS=${folders}" "-DSIGN=${bundles}"
                    -P ${HAFEN_ROOT}/cmake/Notices.cmake)
        add_dependencies(${target}_notices ${built})
        if(TARGET ${target}_auv2_plist) # it signs the Audio Unit too: not both at once
            add_dependencies(${target}_notices ${target}_auv2_plist)
        endif()
        if(${target}_exports) # the programs and files must be in place before the bundles are sealed
            add_dependencies(${target}_notices ${${target}_exports})
        endif()
    endif()

    # Nothing refers to the entry points in the VST3 SDK's static library, so ask for them.
    if(UNIX AND NOT APPLE)
        target_link_options(${target}_vst3 PRIVATE "-Wl,-u,ModuleEntry" "-Wl,-u,ModuleExit")
    endif()

    if(HAFEN_WCLAP AND NOT HAFEN_DEV AND NOT ARG_POOL) # "hafen dev" has its own browser preview
        set(wclap ${CMAKE_BINARY_DIR}/plugins/WCLAP/${target}.wclap)
        file(GLOB sources CONFIGURE_DEPENDS ${host}/*.cpp ${host}/*.h ${HAFEN_ROOT}/core/ui/files.* ${HAFEN_ROOT}/core/*.h)
        add_custom_command(OUTPUT ${wclap}/module.wasm ${wclap}.tar.gz
            COMMAND ${CMAKE_COMMAND} -E env HAFEN_TOOLS=${HAFEN_TOOLS}
                    ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/wclap.py --dsp ${ARG_WASM} --generated ${gen}
                    --out ${wclap} --work ${CMAKE_BINARY_DIR}/wclap/${target} --notices ${notices}
                    --include ${clap_SOURCE_DIR}/include --include ${clap_wrapper_SOURCE_DIR}/include
            DEPENDS ${ARG_WASM} ${gen}/plugin_manifest.h ${gen}/ui_files.h ${notices} ${sources} ${HAFEN_ROOT}/tools/wclap.py
            COMMENT "${target}: building WebCLAP" VERBATIM)
        add_custom_target(${target}_wclap ALL DEPENDS ${wclap}/module.wasm)
        add_dependencies(${target}_wclap ${target}_impl) # makes ui_files.h; not twice at once
        find_program(HAFEN_NODE node)
        if(HAFEN_NODE)
            set(scenario effect)
            if(ARG_AU_TYPE STREQUAL "aumu")
                set(scenario synth)
            elseif(ARG_DIR MATCHES "/gain$")
                set(scenario gain)
            endif()
            add_test(NAME wclap_${target}
                COMMAND ${HAFEN_NODE} ${HAFEN_ROOT}/core/test/wclap_test.mjs ${wclap}/module.wasm ${scenario})
        endif()
    endif()

    if(HAFEN_LV2 AND NOT HAFEN_DEV AND NOT ARG_POOL)
        hafen_add_lv2(${target} ${ARG_DIR} ${gen})
        add_custom_command(TARGET ${target}_lv2 POST_BUILD VERBATIM COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${notices} ${CMAKE_BINARY_DIR}/plugins/LV2/${target}.lv2/THIRD_PARTY_LICENSES.txt)
    endif()

    # Both official validators, as tests.
    if(APPLE)
        set(clap $<TARGET_BUNDLE_DIR:${target}_clap>)
        set(vst3 $<TARGET_BUNDLE_DIR:${target}_vst3>)
    else()
        set(clap $<TARGET_FILE:${target}_clap>)
        # The bundle folder, two above the binary. The validator rejects "..".
        set(vst3 $<PATH:GET_PARENT_PATH,$<PATH:GET_PARENT_PATH,$<TARGET_FILE_DIR:${target}_vst3>>>)
    endif()
    # Not the preset discovery tests: this validator deadlocks on a plugin with two presets or more.
    # Fixed upstream on 2026-10-23 (91ee840), not released yet. plugin_test covers discovery.
    add_test(NAME clap_${target}
        COMMAND ${HAFEN_TOOLS}/clap-validator/clap-validator${CMAKE_EXECUTABLE_SUFFIX} validate ${clap}
                --exclude preset-discovery)
    set_tests_properties(clap_${target} PROPERTIES TIMEOUT 300)
    add_test(NAME vst3_${target} COMMAND validator ${vst3})
    add_dependencies(${target}_vst3 validator)
endfunction()
