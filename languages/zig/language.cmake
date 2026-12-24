hafen_dsp(zig SOURCES gain.zig
    COMMAND ${HAFEN_ZIG} build-exe ${CMAKE_CURRENT_LIST_DIR}/gain.zig -target wasm32-freestanding
            -fno-entry -rdynamic -O ReleaseFast -fstrip -femit-bin=${DSP_WASM})
