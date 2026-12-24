set(_gen ${CMAKE_BINARY_DIR}/dsp/faust_gen.c)
hafen_dsp(faust SOURCES gain.dsp arch.c
    COMMAND ${HAFEN_TOOLS}/faust/bin/faust -lang c -a ${CMAKE_CURRENT_LIST_DIR}/arch.c
            -o ${_gen} ${CMAKE_CURRENT_LIST_DIR}/gain.dsp
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -I ${HAFEN_TOOLS}/faust/include -o ${DSP_WASM} ${_gen})
