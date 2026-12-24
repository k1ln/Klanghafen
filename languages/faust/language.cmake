# Faust: the "source" program, wrapped by arch.c. An instrument gets 8 voices.
# Faust comes from tools/setup.py, or from the system (on Linux: the distribution's package).
find_program(HAFEN_FAUST faust HINTS ${HAFEN_TOOLS}/faust/bin REQUIRED)
execute_process(COMMAND ${HAFEN_FAUST} --includedir OUTPUT_VARIABLE _faust_include
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(_gen ${CMAKE_BINARY_DIR}/dsp/${PLUGIN_FILE}_faust.c)
# Only Faust's own headers. The system's Faust lives in /usr/include, and putting that on the wasm
# include path pulls in the host's C library.
set(_headers ${CMAKE_BINARY_DIR}/faust-include)
file(MAKE_DIRECTORY ${_headers})
if(NOT EXISTS ${_headers}/faust)
    file(CREATE_LINK ${_faust_include}/faust ${_headers}/faust RESULT _linked SYMBOLIC)
    if(NOT _linked EQUAL 0) # Windows without the right to make links
        file(COPY ${_faust_include}/faust DESTINATION ${_headers})
    endif()
endif()
set(_voices 1)
if(PLUGIN_TYPE STREQUAL "instrument")
    set(_voices 8)
endif()
hafen_dsp(${PLUGIN_FILE} SOURCES ${CMAKE_CURRENT_LIST_DIR}/arch.c
    COMMAND ${HAFEN_FAUST} -lang c -a ${CMAKE_CURRENT_LIST_DIR}/arch.c -o ${_gen} ${PLUGIN_DIR}/${PLUGIN_SOURCE}
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -I ${_headers} -DHAFEN_IN_CHANNELS=${PLUGIN_IN_CHANNELS}
            -DHAFEN_OUT_CHANNELS=${PLUGIN_OUT_CHANNELS} -DHAFEN_VOICES=${_voices} -o ${DSP_WASM} ${_gen})
