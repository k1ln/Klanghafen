# C++20 without exceptions and RTTI: every .cpp file of the plugin folder.
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.cpp)
hafen_dsp(${PLUGIN_FILE} COMMAND ${HAFEN_ZIG} c++ ${HAFEN_WASM_FLAGS} -std=c++20 -fno-exceptions -fno-rtti
    -o ${DSP_WASM} ${_sources})
