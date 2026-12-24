# C++20 without exceptions and RTTI: every .cpp file of the plugin folder. "hafen_lib.hpp" is in lib/cpp.
file(GLOB_RECURSE _sources CONFIGURE_DEPENDS ${PLUGIN_DIR}/*.cpp)
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/c/hafen_lib.h ${HAFEN_ROOT}/lib/cpp/hafen_lib.hpp
    COMMAND ${HAFEN_ZIG} c++ ${HAFEN_WASM_FLAGS} -std=c++20 -fno-exceptions -fno-rtti
            -I ${HAFEN_ROOT}/lib/c -I ${HAFEN_ROOT}/lib/cpp -o ${DSP_WASM} ${_sources})
