# D (betterC: no runtime, no garbage collector): every .d file of the plugin folder. LDC makes an
# object file, zig links it with the C maths library.
find_program(HAFEN_LDC ldc2 HINTS ${HAFEN_TOOLS}/ldc/bin REQUIRED)
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.d)
set(_object ${CMAKE_BINARY_DIR}/dsp/${PLUGIN_FILE}_d.o)
hafen_dsp(${PLUGIN_FILE}
    COMMAND ${HAFEN_LDC} -mtriple=wasm32-wasi -betterC -O3 -release -checkaction=halt -c -of=${_object} ${_sources}
    COMMAND ${HAFEN_ZIG} cc ${HAFEN_WASM_FLAGS} -o ${DSP_WASM} ${_object})
