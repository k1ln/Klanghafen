# Nim: the "source" file, and whatever it imports.
list(JOIN HAFEN_WASM_CC_FLAGS "|" _flags)
hafen_dsp(${PLUGIN_FILE}
    COMMAND ${CMAKE_COMMAND} -DNIM=${HAFEN_TOOLS}/nim/bin/nim${CMAKE_EXECUTABLE_SUFFIX} -DZIG=${HAFEN_ZIG}
            -DSOURCE=${PLUGIN_DIR}/${PLUGIN_SOURCE} -DCACHE=${CMAKE_BINARY_DIR}/nimcache/${PLUGIN_FILE}
            -DOUT=${DSP_WASM} "-DFLAGS=${_flags}|-s" -P ${HAFEN_ROOT}/cmake/BuildNim.cmake)
