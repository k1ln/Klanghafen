# Builds every languages/<name>/ DSP into .wasm, tests it against native code and
# hands it to hafen_add_plugin().
set(exe ${CMAKE_EXECUTABLE_SUFFIX})
set(HAFEN_ZIG ${HAFEN_TOOLS}/zig/zig${exe})
# Small wasm stack: the default (16 MB) would be allocated by every plugin instance.
set(HAFEN_WASM_CC_FLAGS -target wasm32-wasi -O3 -mexec-model=reactor -Wl,-z,stack-size=65536)
set(HAFEN_WASM_FLAGS ${HAFEN_WASM_CC_FLAGS} -s -Wl,--no-entry -I ${HAFEN_ROOT}/core)

add_custom_target(bench)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/dsp)

# hafen_dsp(<name> SOURCES <files> [NATIVE <c file>] [NO_GAIN_CHECK] [TRAP] COMMAND <...> [COMMAND <...>])
# The commands must write ${DSP_WASM}. NATIVE is the reference the wasm is compared with.
function(hafen_dsp name)
    # Everything from the first COMMAND on is passed through to add_custom_command.
    list(FIND ARGN COMMAND at)
    list(SUBLIST ARGN 0 ${at} options)
    list(SUBLIST ARGN ${at} -1 commands)
    cmake_parse_arguments(ARG "NO_GAIN_CHECK;TRAP" "NATIVE" "SOURCES" ${options})
    if(NOT ARG_NATIVE)
        set(ARG_NATIVE ${HAFEN_ROOT}/languages/c/gain.c)
    endif()
    list(TRANSFORM ARG_SOURCES PREPEND ${CMAKE_CURRENT_LIST_DIR}/)

    add_custom_command(OUTPUT ${DSP_WASM}
        ${commands}
        COMMAND ${CMAKE_COMMAND} -DWASM=${DSP_WASM} -DWASM2WAT=${HAFEN_TOOLS}/wabt/bin/wasm2wat${CMAKE_EXECUTABLE_SUFFIX}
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
endfunction()

# Four-character Audio Unit codes, one per example.
set(au_c GnC1)
set(au_cpp GnCp)
set(au_rust GnRs)
set(au_zig GnZg)
set(au_assemblyscript GnAs)
set(au_nim GnNm)
set(au_faust GnFs)

foreach(_language IN LISTS HAFEN_LANGUAGES)
    set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/${_language}.wasm)
    include(${HAFEN_ROOT}/languages/${_language}/language.cmake)
    hafen_add_plugin(HafenGain_${_language} WASM ${DSP_WASM} WASM_TARGET wasm_${_language}
        ID org.klanghafen.gain.${_language} NAME "Hafen Gain ${_language}" AU_CODE ${au_${_language}})
endforeach()

# Test-only modules: a heavier CPU kernel, the C gain with SIMD on, and a broken one.
set(CMAKE_CURRENT_LIST_DIR ${HAFEN_ROOT}/core/test)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/filter.wasm)
hafen_dsp(filter SOURCES filter.c NATIVE ${HAFEN_ROOT}/core/test/filter.c NO_GAIN_CHECK
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${HAFEN_ROOT}/core/test/filter.c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/trap.wasm)
hafen_dsp(trap SOURCES trap.c TRAP
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${HAFEN_ROOT}/core/test/trap.c)
set(CMAKE_CURRENT_LIST_DIR ${HAFEN_ROOT}/languages/c)
set(DSP_WASM ${CMAKE_BINARY_DIR}/dsp/simd.wasm)
hafen_dsp(simd SOURCES gain.c
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -msimd128 -o ${DSP_WASM} ${HAFEN_ROOT}/languages/c/gain.c)

# Hot reload: swaps modules under a running watcher.
add_executable(reload_test ${HAFEN_ROOT}/core/test/reload_test.cpp)
target_link_libraries(reload_test PRIVATE hafen_host)
add_dependencies(reload_test wasm_simd wasm_trap)
add_test(NAME reload COMMAND reload_test
    ${CMAKE_BINARY_DIR}/dsp/simd.wasm ${CMAKE_BINARY_DIR}/dsp/trap.wasm
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
