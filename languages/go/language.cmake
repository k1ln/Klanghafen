# Go, compiled by TinyGo: the plugin folder is one main package (it may have packages below it).
# The import "hafenplugin/hafen" is lib/go.
# TinyGo, the Go it needs and wasm-opt all come from tools/setup.py.
hafen_dsp(${PLUGIN_FILE} SOURCES ${CMAKE_CURRENT_LIST_DIR}/libm.go ${HAFEN_ROOT}/cmake/BuildGo.cmake ${HAFEN_ROOT}/lib/go/hafen.go
    COMMAND ${CMAKE_COMMAND} -DTOOLS=${HAFEN_TOOLS} -DSOURCE=${PLUGIN_DIR} -DEXTRA=${CMAKE_CURRENT_LIST_DIR}/libm.go
            -DLIB=${HAFEN_ROOT}/lib/go
            -DBUILD=${CMAKE_BINARY_DIR} -DNAME=${PLUGIN_FILE} -DOUT=${DSP_WASM} -P ${HAFEN_ROOT}/cmake/BuildGo.cmake)
