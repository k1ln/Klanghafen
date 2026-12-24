hafen_dsp(cpp SOURCES gain.cpp
    COMMAND ${HAFEN_ZIG} c++ ${HAFEN_WASM_FLAGS} -std=c++20 -fno-exceptions -fno-rtti
            -o ${DSP_WASM} ${CMAKE_CURRENT_LIST_DIR}/gain.cpp)
