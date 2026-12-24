# C: every .c file of the plugin folder. "hafen_lib.h" is in lib/c.
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.c)
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/c/hafen_lib.h
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -I ${HAFEN_ROOT}/lib/c -o ${DSP_WASM} ${_sources})
