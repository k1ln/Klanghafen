# D (betterC: no runtime, no garbage collector): every .d file of the plugin folder, and lib/d/hafen.d
# for "import hafen". LDC makes an object file, zig links it with the C maths library.
find_program(HAFEN_LDC ldc2 HINTS ${HAFEN_TOOLS}/ldc/bin REQUIRED)
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.d)
set(_object ${CMAKE_BINARY_DIR}/dsp/${PLUGIN_FILE}_d.o)
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/d/hafen.d
    COMMAND ${HAFEN_LDC} -mtriple=wasm32-wasi -mattr=+simd128 -betterC -O3 -release -checkaction=halt -c -I=${HAFEN_ROOT}/lib/d
            -of=${_object} ${_sources} ${HAFEN_ROOT}/lib/d/hafen.d
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_object})
