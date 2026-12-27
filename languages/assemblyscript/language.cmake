# AssemblyScript: the "source" file, and whatever it imports. "hafen" is lib/assemblyscript/hafen.
find_program(HAFEN_NODE node REQUIRED)
hafen_dsp(${PLUGIN_FILE} SOURCES ${HAFEN_ROOT}/lib/assemblyscript/hafen/index.ts
    COMMAND ${HAFEN_NODE} ${HAFEN_TOOLS}/assemblyscript/node_modules/assemblyscript/bin/asc.js
            ${PLUGIN_DIR}/${PLUGIN_SOURCE} -o ${DSP_WASM} -O3 --enable simd --runtime stub --noAssert --use abort=
            --path ${HAFEN_ROOT}/lib/assemblyscript)
