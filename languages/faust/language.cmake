# Faust comes from tools/setup.py, or from the system (on Linux: the distribution's package).
find_program(HAFEN_FAUST faust HINTS ${HAFEN_TOOLS}/faust/bin REQUIRED)
execute_process(COMMAND ${HAFEN_FAUST} --includedir OUTPUT_VARIABLE _faust_include
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(_gen ${CMAKE_BINARY_DIR}/dsp/faust_gen.c)
# Only Faust's own headers. The system's Faust lives in /usr/include, and putting that on the wasm
# include path pulls in the host's C library.
set(_headers ${CMAKE_BINARY_DIR}/faust-include)
file(MAKE_DIRECTORY ${_headers})
file(CREATE_LINK ${_faust_include}/faust ${_headers}/faust SYMBOLIC COPY_ON_ERROR)
hafen_dsp(faust SOURCES gain.dsp arch.c
    COMMAND ${HAFEN_FAUST} -lang c -a ${CMAKE_CURRENT_LIST_DIR}/arch.c -o ${_gen}
            ${CMAKE_CURRENT_LIST_DIR}/gain.dsp
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -I ${_headers} -o ${DSP_WASM} ${_gen})
