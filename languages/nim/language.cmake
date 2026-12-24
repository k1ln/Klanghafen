list(JOIN HAFEN_WASM_CC_FLAGS "|" _flags)
hafen_dsp(nim SOURCES gain.nim
    COMMAND ${CMAKE_COMMAND} -DNIM=${HAFEN_TOOLS}/nim/bin/nim${CMAKE_EXECUTABLE_SUFFIX} -DZIG=${HAFEN_ZIG}
            -DSOURCE=${CMAKE_CURRENT_LIST_DIR}/gain.nim -DCACHE=${CMAKE_BINARY_DIR}/nimcache
            -DOUT=${DSP_WASM} "-DFLAGS=${_flags}|-s" -P ${HAFEN_ROOT}/cmake/BuildNim.cmake)
