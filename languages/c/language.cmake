# C: every .c file of the plugin folder.
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.c)
hafen_dsp(${PLUGIN_FILE} COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_sources})
