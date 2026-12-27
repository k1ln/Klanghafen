# Zig: the "source" file, and whatever it imports. @import("hafen") is lib/zig/hafen.zig.
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/zig/hafen.zig
    COMMAND ${HAFEN_ZIG} build-exe -target wasm32-freestanding -mcpu=generic+simd128
            -fno-entry -rdynamic -O ReleaseFast -fstrip -femit-bin=${DSP_WASM}
            --dep hafen -Mroot=${PLUGIN_DIR}/${PLUGIN_SOURCE} -Mhafen=${HAFEN_ROOT}/lib/zig/hafen.zig)
