# cmake -DWASM=<file> -DWASM2WAT=<tool> -P CheckDsp.cmake
# Fails the build if a module breaks the contract in core/hafen_dsp.h.
cmake_minimum_required(VERSION 3.25) # a -P script starts with no policies
execute_process(COMMAND ${WASM2WAT} ${WASM} OUTPUT_VARIABLE wat COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "\\(import [^\n]*" import "${wat}")
if(import)
    message(FATAL_ERROR "${WASM} must not import anything, but has: ${import}")
endif()
foreach(name memory hafen_prepare hafen_output hafen_set_param hafen_process)
    if(NOT wat MATCHES "\\(export \"${name}\"")
        message(FATAL_ERROR "${WASM} does not export ${name}")
    endif()
endforeach()
