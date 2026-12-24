# Builds every languages/<name>/ DSP into .wasm, then a test program and a CLAP for each.
# Needs the compilers from tools/setup.py. macOS only so far.
set(HAFEN_ZIG ${HAFEN_TOOLS}/zig/zig)
# Small wasm stack: the default (16 MB) would be allocated by every plugin instance.
set(HAFEN_WASM_CC_FLAGS -target wasm32-wasi -O3 -mexec-model=reactor -Wl,-z,stack-size=65536)
set(HAFEN_WASM_FLAGS ${HAFEN_WASM_CC_FLAGS} -s -Wl,--no-entry -I ${HAFEN_ROOT}/core)

# Nim wants a C compiler as a single program.
set(HAFEN_ZIGCC ${CMAKE_BINARY_DIR}/zigcc)
file(WRITE ${HAFEN_ZIGCC} "#!/bin/sh\nexec \"${HAFEN_ZIG}\" cc \"$@\"\n")
file(CHMOD ${HAFEN_ZIGCC} PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

include(FetchContent)
FetchContent_Declare(clap GIT_REPOSITORY https://github.com/free-audio/clap.git GIT_TAG 1.2.11 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(clap)

add_library(hafen_wasmtime STATIC IMPORTED)
set_target_properties(hafen_wasmtime PROPERTIES
    IMPORTED_LOCATION ${HAFEN_TOOLS}/wasmtime/lib/libwasmtime.a
    INTERFACE_INCLUDE_DIRECTORIES ${HAFEN_TOOLS}/wasmtime/include
    INTERFACE_LINK_LIBRARIES "-framework CoreFoundation;-framework Security;iconv")

# The plugin side of the contract, the same for every language.
add_library(hafen_host STATIC ${HAFEN_ROOT}/core/host/engine.cpp ${HAFEN_ROOT}/core/host/engine_wasmtime.cpp)
target_include_directories(hafen_host PUBLIC ${HAFEN_ROOT}/core ${HAFEN_ROOT}/core/host)
target_link_libraries(hafen_host PUBLIC hafen_wasmtime)
target_compile_features(hafen_host PUBLIC cxx_std_20)
set_target_properties(hafen_host PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)

add_custom_target(bench)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/dsp)

# hafen_dsp(<name> SOURCES <files> COMMAND <...> [COMMAND <...>] [NATIVE <c file>] [NO_GAIN_CHECK] [NO_PLUGIN])
# COMMAND must write ${DSP_WASM}. NATIVE is the reference the wasm is compared with.
function(hafen_dsp name)
    # Everything from the first COMMAND on is passed through to add_custom_command.
    list(FIND ARGN COMMAND at)
    list(SUBLIST ARGN 0 ${at} options)
    list(SUBLIST ARGN ${at} -1 commands)
    cmake_parse_arguments(ARG "NO_GAIN_CHECK;NO_PLUGIN;TRAP" "NATIVE" "SOURCES" ${options})
    if(NOT ARG_NATIVE)
        set(ARG_NATIVE ${HAFEN_ROOT}/languages/c/gain.c)
    endif()
    list(TRANSFORM ARG_SOURCES PREPEND ${CMAKE_CURRENT_LIST_DIR}/)

    add_custom_command(OUTPUT ${DSP_WASM}
        ${commands}
        COMMAND ${CMAKE_COMMAND} -DWASM=${DSP_WASM} -DWASM2WAT=${HAFEN_TOOLS}/wabt/bin/wasm2wat
                -P ${HAFEN_ROOT}/cmake/CheckDsp.cmake
        DEPENDS ${ARG_SOURCES} ${HAFEN_ROOT}/core/hafen_dsp.h
        COMMENT "${name}: building wasm" VERBATIM)
    # One target owns the command, so parallel builds run it once.
    add_custom_target(wasm_${name} ALL DEPENDS ${DSP_WASM})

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

    if(NOT ARG_NO_PLUGIN)
        set(plugin HafenGain_${name})
        add_library(${plugin} MODULE ${HAFEN_ROOT}/core/host/clap_plugin.cpp)
        add_dependencies(${plugin} wasm_${name})
        target_link_libraries(${plugin} PRIVATE hafen_host clap)
        target_compile_definitions(${plugin} PRIVATE HAFEN_LANG="${name}")
        set_target_properties(${plugin} PROPERTIES LINK_DEPENDS ${DSP_WASM})
        target_link_options(${plugin} PRIVATE -Wl,-exported_symbol,_clap_entry)
        set_target_properties(${plugin} PROPERTIES
            BUNDLE TRUE BUNDLE_EXTENSION clap CXX_VISIBILITY_PRESET hidden
            MACOSX_BUNDLE_GUI_IDENTIFIER org.klanghafen.gain.${name}
            LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/CLAP)
        add_custom_command(TARGET ${plugin} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_BUNDLE_CONTENT_DIR:${plugin}>/Resources
            COMMAND ${CMAKE_COMMAND} -E copy ${DSP_WASM} $<TARGET_BUNDLE_CONTENT_DIR:${plugin}>/Resources/dsp.wasm
            COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:${plugin}>
            VERBATIM)
    endif()
endfunction()

foreach(_language c cpp rust zig assemblyscript nim faust)
    set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/${_language}.wasm)
    include(${HAFEN_ROOT}/languages/${_language}/language.cmake)
endforeach()

# Test-only modules: a heavier CPU kernel, and the C gain with SIMD on.
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/filter.wasm)
set(CMAKE_CURRENT_LIST_DIR ${HAFEN_ROOT}/core/test)
hafen_dsp(filter SOURCES filter.c NATIVE ${HAFEN_ROOT}/core/test/filter.c NO_GAIN_CHECK NO_PLUGIN
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${HAFEN_ROOT}/core/test/filter.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/simd.wasm)
set(CMAKE_CURRENT_LIST_DIR ${HAFEN_ROOT}/languages/c)
hafen_dsp(simd SOURCES gain.c NO_PLUGIN
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -msimd128 -o ${DSP_WASM} ${HAFEN_ROOT}/languages/c/gain.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/trap.wasm)
set(CMAKE_CURRENT_LIST_DIR ${HAFEN_ROOT}/core/test)
hafen_dsp(trap SOURCES trap.c NATIVE ${HAFEN_ROOT}/core/test/trap.c TRAP NO_PLUGIN
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${HAFEN_ROOT}/core/test/trap.c)
