# AssemblyScript: the "source" file, and whatever it imports.
find_program(HAFEN_NODE node REQUIRED)
hafen_dsp(${PLUGIN_FILE}
    COMMAND ${HAFEN_NODE} ${HAFEN_TOOLS}/assemblyscript/node_modules/assemblyscript/bin/asc.js
            ${PLUGIN_DIR}/${PLUGIN_SOURCE} -o ${DSP_WASM} -O3 --runtime stub --noAssert --use abort=)
