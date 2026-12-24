hafen_dsp(c SOURCES gain.c
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${CMAKE_CURRENT_LIST_DIR}/gain.c)
