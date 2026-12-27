# Builds the plugins: every folder with a plugin.json. Its "language" names the
# languages/<name>/language.cmake that compiles it to .wasm.
#   languages/*/gain, examples/*, plugins/*   built into plugins
#   languages/*/sidechain, synth, pluck,      starters for "hafen new": only compiled and tested
#   effects
set(exe ${CMAKE_EXECUTABLE_SUFFIX})
set(HAFEN_ZIG ${HAFEN_TOOLS}/zig/zig${exe})
# Small wasm stack: the default (16 MB) would be allocated by every plugin instance.
# SIMD (-msimd128 and its like in every language.cmake, and core/compile/): docs/simd.md.
set(HAFEN_WASM_CC_FLAGS -target wasm32-wasi -O3 -msimd128 -mexec-model=reactor -Wl,-z,stack-size=65536)
set(HAFEN_WASM_FLAGS ${HAFEN_WASM_CC_FLAGS} -s -Wl,--no-entry -I ${HAFEN_ROOT}/core)

add_custom_target(bench)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/dsp)

# hafen_dsp(<name> [SOURCES <files>] [NATIVE <c file>] [NO_GAIN_CHECK] [TRAP] COMMAND <...> [COMMAND <...>])
# The commands must write ${DSP_WASM}. Rebuilt when a file in SOURCES or ${PLUGIN_FILES} changes.
# Unless DSP_TEST is off, the module is compared with NATIVE, the reference gain by default.
function(hafen_dsp name)
    # Everything from the first COMMAND on is passed through to add_custom_command.
    list(FIND ARGN COMMAND at)
    list(SUBLIST ARGN 0 ${at} options)
    list(SUBLIST ARGN ${at} -1 commands)
    cmake_parse_arguments(ARG "NO_GAIN_CHECK;TRAP" "NATIVE" "SOURCES" "${options}")
    if(NOT ARG_NATIVE)
        set(ARG_NATIVE ${HAFEN_ROOT}/languages/c/gain/gain.c)
    endif()

    add_custom_command(OUTPUT ${DSP_WASM}
        ${commands}
        COMMAND ${CMAKE_COMMAND} -DWASM=${DSP_WASM} -DWASM2WAT=${HAFEN_TOOLS}/wabt/bin/wasm2wat${CMAKE_EXECUTABLE_SUFFIX}
                -P ${HAFEN_ROOT}/cmake/CheckDsp.cmake
        DEPENDS ${ARG_SOURCES} ${PLUGIN_FILES} ${HAFEN_ROOT}/core/hafen_dsp.h
        COMMENT "${name}: building wasm" VERBATIM)
    # One target owns the command, so parallel builds run it once.
    add_custom_target(wasm_${name} ALL DEPENDS ${DSP_WASM})
    if(DEFINED DSP_TEST AND NOT DSP_TEST)
        return()
    endif()

    add_executable(dsp_test_${name} ${HAFEN_ROOT}/core/test/dsp_test.cpp
        ${HAFEN_ROOT}/core/host/engine_native.cpp ${ARG_NATIVE})
    add_dependencies(dsp_test_${name} wasm_${name})
    target_link_libraries(dsp_test_${name} PRIVATE hafen_host)

    set(flags --gain)
    if(ARG_NO_GAIN_CHECK)
        set(flags "")
    endif()
    if(ARG_TRAP)
        set(flags --trap)
    endif()
    add_test(NAME dsp_${name} COMMAND dsp_test_${name} ${DSP_WASM} ${flags})
    add_custom_target(bench_${name}
        COMMAND ${CMAKE_COMMAND} -E echo "== ${name}"
        COMMAND dsp_test_${name} ${DSP_WASM} ${flags} --bench
        DEPENDS dsp_test_${name} VERBATIM USES_TERMINAL)
    # Benchmarks run one after the other, so they don't disturb each other.
    get_property(previous GLOBAL PROPERTY HAFEN_LAST_BENCH)
    if(previous)
        add_dependencies(bench_${name} ${previous})
    endif()
    set_property(GLOBAL PROPERTY HAFEN_LAST_BENCH bench_${name})
    add_dependencies(bench bench_${name})
endfunction()

find_program(HAFEN_NODE node)

# The same audio test for every language's sidechain compressor and synth. The starters made
# from the library (pluck, effects) are played by what "hafen check" uses.
add_executable(template_test ${HAFEN_ROOT}/core/test/template_test.cpp)
target_link_libraries(template_test PRIVATE hafen_host)

# One folder with a plugin.json: its .wasm, and unless it is a starter its plugin in every format.
function(hafen_plugin_folder dir starter)
    file(RELATIVE_PATH relative ${HAFEN_ROOT} ${dir})
    string(MAKE_C_IDENTIFIER "${relative}" key)
    set(gen ${CMAKE_BINARY_DIR}/generated/plugins/${key})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dir}/plugin.json ${HAFEN_ROOT}/tools/manifest.py)
    execute_process(COMMAND ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/manifest.py ${dir}
        ${gen}/plugin_manifest.h ${gen}/plugin.cmake RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "hafen: cannot use ${dir}")
    endif()
    include(${gen}/plugin.cmake) # PLUGIN_ID, PLUGIN_FILE, PLUGIN_LANGUAGE, ...
    if(NOT PLUGIN_LANGUAGE IN_LIST HAFEN_LANGUAGES)
        return()
    endif()

    set(PLUGIN_DIR ${dir})
    set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/${PLUGIN_FILE}.wasm)
    file(GLOB_RECURSE PLUGIN_FILES CONFIGURE_DEPENDS ${dir}/*)
    list(FILTER PLUGIN_FILES EXCLUDE REGEX "/target/|/ui/|/\\.")
    # The gain plugins are compared with native code. Others have their own tests.
    set(DSP_TEST FALSE)
    if(relative MATCHES "^languages/[^/]+/gain$")
        set(DSP_TEST TRUE)
    endif()
    include(${HAFEN_ROOT}/languages/${PLUGIN_LANGUAGE}/language.cmake)

    if(starter)
        get_filename_component(kind ${dir} NAME) # sidechain, synth, pluck or effects
        if(kind STREQUAL "sidechain" OR kind STREQUAL "synth")
            add_dependencies(template_test wasm_${PLUGIN_FILE})
            add_test(NAME ${kind}_${PLUGIN_LANGUAGE} COMMAND template_test ${DSP_WASM} ${kind})
        elseif(HAFEN_NODE)
            add_test(NAME ${kind}_${PLUGIN_LANGUAGE}
                COMMAND ${HAFEN_NODE} ${HAFEN_ROOT}/tools/check.mjs ${DSP_WASM} --plugin ${gen}/manifest.json)
        endif()
        return()
    endif()
    hafen_add_plugin(${PLUGIN_FILE} WASM ${DSP_WASM} WASM_TARGET wasm_${PLUGIN_FILE}
        ID "${PLUGIN_ID}" NAME "${PLUGIN_NAME}" AU_CODE ${PLUGIN_AU_CODE} AU_TYPE ${PLUGIN_AU_TYPE}
        DIR ${dir} GENERATED ${gen} POOL ${PLUGIN_POOL}
        VERSION ${PLUGIN_VERSION} AU_MANUFACTURER ${PLUGIN_AU_MANUFACTURER}
        AU_MANUFACTURER_NAME "${PLUGIN_AU_MANUFACTURER_NAME}" OUTPUT_NAME "${PLUGIN_OUTPUT_NAME}"
        NATIVE ${PLUGIN_NATIVE} JUCE ${PLUGIN_JUCE} UI ${PLUGIN_UI} NOTICES ${PLUGIN_NOTICES})
    file(APPEND ${CMAKE_BINARY_DIR}/au_plugins.txt "${PLUGIN_AU_TYPE} ${PLUGIN_AU_CODE}\n") # for auval
endfunction()

# The folders among the arguments (patterns below the root) that hold a plugin.json.
function(hafen_find_plugins out)
    set(found "")
    foreach(pattern IN LISTS ARGN)
        file(GLOB manifests CONFIGURE_DEPENDS ${HAFEN_ROOT}/${pattern}/plugin.json)
        foreach(manifest IN LISTS manifests)
            get_filename_component(folder ${manifest} DIRECTORY)
            list(APPEND found ${folder})
        endforeach()
    endforeach()
    set(${out} "${found}" PARENT_SCOPE)
endfunction()

file(WRITE ${CMAKE_BINARY_DIR}/au_plugins.txt "")
set(_folders ${HAFEN_PLUGINS})
set(_starters "")
if(NOT _folders)
    hafen_find_plugins(_folders languages/*/gain examples/* plugins/* core/test/probe core/test/pool)
    hafen_find_plugins(_starters languages/*/sidechain languages/*/synth languages/*/pluck languages/*/effects)
endif()
foreach(_folder IN LISTS _folders)
    get_filename_component(_folder ${_folder} ABSOLUTE BASE_DIR ${HAFEN_ROOT})
    hafen_plugin_folder(${_folder} FALSE)
endforeach()
foreach(_folder IN LISTS _starters)
    hafen_plugin_folder(${_folder} TRUE)
endforeach()

# The library in lib/: a module per language plays every block, and each one is compared with C's.
if(NOT HAFEN_PLUGINS AND HAFEN_NODE)
    foreach(_case "c:kit.c" "cpp:kit.cpp" "rust:src/lib.rs" "zig:kit.zig" "nim:kit.nim" "d:kit.d" "go:kit.go"
                  "assemblyscript:kit.ts")
        string(REPLACE ":" ";" _case ${_case})
        list(GET _case 0 _language)
        list(GET _case 1 PLUGIN_SOURCE)
        if(NOT _language STREQUAL "c" AND NOT _language IN_LIST HAFEN_LANGUAGES) # C is the reference
            continue()
        endif()
        set(PLUGIN_DIR ${HAFEN_ROOT}/core/test/library/${_language})
        set(PLUGIN_FILE Library_${_language})
        set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/${PLUGIN_FILE}.wasm)
        file(GLOB_RECURSE PLUGIN_FILES CONFIGURE_DEPENDS ${PLUGIN_DIR}/*)
        set(DSP_TEST FALSE)
        include(${HAFEN_ROOT}/languages/${_language}/language.cmake)
        if(NOT _language STREQUAL "c")
            add_test(NAME library_${_language} COMMAND ${HAFEN_NODE} ${HAFEN_ROOT}/core/test/library_test.mjs
                ${CMAKE_BINARY_DIR}/dsp/Library_c.wasm ${DSP_WASM})
        endif()
    endforeach()
endif()

# Test-only modules: a heavier CPU kernel, a second build of the C gain, and a broken one.
set(_test ${HAFEN_ROOT}/core/test)
set(_gain ${HAFEN_ROOT}/languages/c/gain/gain.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/filter.wasm)
hafen_dsp(filter SOURCES ${_test}/filter.c NATIVE ${_test}/filter.c NO_GAIN_CHECK
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_test}/filter.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/trap.wasm)
hafen_dsp(trap SOURCES ${_test}/trap.c TRAP
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_test}/trap.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/simd.wasm)
hafen_dsp(simd SOURCES ${_gain}
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_gain})

# Hot reload: swaps modules under a running watcher.
add_executable(reload_test ${HAFEN_ROOT}/core/test/reload_test.cpp)
target_link_libraries(reload_test PRIVATE hafen_host)
add_dependencies(reload_test wasm_simd wasm_trap)
add_test(NAME reload COMMAND reload_test
    ${CMAKE_BINARY_DIR}/dsp/simd.wasm ${CMAKE_BINARY_DIR}/dsp/trap.wasm
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# The presets a user saves.
add_executable(preset_test ${HAFEN_ROOT}/core/test/preset_test.cpp ${HAFEN_ROOT}/core/host/user_presets.cpp)
target_include_directories(preset_test PRIVATE ${HAFEN_ROOT}/core/host)
add_test(NAME user_presets COMMAND preset_test)
set_tests_properties(user_presets PROPERTIES ENVIRONMENT HAFEN_PRESET_DIR=${CMAKE_BINARY_DIR}/preset-test)

# The LV2 plugins, the same way; and the LV2 window, inside a real window of its own.
if(HAFEN_LV2 AND NOT HAFEN_DEV)
    hafen_lv2_tests()
endif()

# The built plugins, loaded as a DAW would and given audio and events.
if(TARGET HafenPool_clap) # and a second module, to load into the one with a pool
    set(_other ${CMAKE_BINARY_DIR}/dsp/pool_other.wasm)
    add_custom_command(OUTPUT ${_other} DEPENDS ${_test}/pool_other/other.c ${HAFEN_ROOT}/core/hafen_dsp.h
        COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${_other} ${_test}/pool_other/other.c VERBATIM)
    add_custom_target(wasm_pool_other ALL DEPENDS ${_other})
endif()
add_executable(plugin_test ${HAFEN_ROOT}/core/test/plugin_test.cpp)
target_include_directories(plugin_test PRIVATE ${choc_SOURCE_DIR} ${clap_wrapper_SOURCE_DIR}/include)
target_link_libraries(plugin_test PRIVATE clap ${CMAKE_DL_LIBS})
foreach(_case "HafenGain_c:gain" "HafenCompressor:compressor" "HafenSynth:synth" "HafenProbe:probe")
    string(REPLACE ":" ";" _case ${_case})
    list(GET _case 0 _target)
    list(GET _case 1 _scenario)
    if(TARGET ${_target}_clap)
        add_dependencies(plugin_test ${_target}_clap)
        add_test(NAME plugin_${_scenario} COMMAND plugin_test $<TARGET_FILE:${_target}_clap> ${_scenario})
    endif()
endforeach()
if(TARGET HafenPool_clap)
    add_dependencies(plugin_test HafenPool_clap wasm_pool_other)
    add_test(NAME plugin_pool COMMAND plugin_test $<TARGET_FILE:HafenPool_clap> pool ${_other})
    # The same from the plugin's own window, in a real WebView. Linux needs a display (xvfb-run).
    add_executable(pool_ui_test ${HAFEN_ROOT}/core/test/pool_ui_test.cpp)
    target_include_directories(pool_ui_test PRIVATE ${choc_SOURCE_DIR})
    target_link_libraries(pool_ui_test PRIVATE clap ${CMAKE_DL_LIBS})
    if(APPLE)
        target_link_libraries(pool_ui_test PRIVATE "-framework Cocoa" "-framework WebKit")
    elseif(UNIX)
        target_link_libraries(pool_ui_test PRIVATE PkgConfig::HAFEN_GTK PkgConfig::HAFEN_WEBKIT)
    endif()
    add_dependencies(pool_ui_test HafenPool_clap)
    add_test(NAME pool_window COMMAND pool_ui_test $<TARGET_FILE:HafenPool_clap>)
    set_tests_properties(pool_window PROPERTIES TIMEOUT 200)
endif()
