# Nim: the "source" file, and whatever it imports. "import hafen" is lib/nim/hafen.nim.
list(JOIN HAFEN_WASM_CC_FLAGS "|" _flags)
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/nim/hafen.nim ${HAFEN_ROOT}/cmake/BuildNim.cmake
    COMMAND ${CMAKE_COMMAND} -DNIM=${HAFEN_TOOLS}/nim/bin/nim${CMAKE_EXECUTABLE_SUFFIX} -DZIG=${HAFEN_ZIG}
            -DSOURCE=${PLUGIN_DIR}/${PLUGIN_SOURCE} -DLIB=${HAFEN_ROOT}/lib/nim
            -DCACHE=${CMAKE_BINARY_DIR}/nimcache/${PLUGIN_FILE}
            -DOUT=${DSP_WASM} "-DFLAGS=${_flags}|-s" -P ${HAFEN_ROOT}/cmake/BuildNim.cmake)
