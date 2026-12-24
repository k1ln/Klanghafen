# Zig: the "source" file, and whatever it imports.
hafen_dsp(${PLUGIN_FILE}
    COMMAND ${HAFEN_ZIG} build-exe ${PLUGIN_DIR}/${PLUGIN_SOURCE} -target wasm32-freestanding
            -fno-entry -rdynamic -O ReleaseFast -fstrip -femit-bin=${DSP_WASM})
