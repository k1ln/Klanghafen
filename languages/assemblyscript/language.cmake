find_program(HAFEN_NODE node REQUIRED)
hafen_dsp(assemblyscript SOURCES gain.ts
    COMMAND ${HAFEN_NODE} ${HAFEN_TOOLS}/assemblyscript/node_modules/assemblyscript/bin/asc.js
            ${CMAKE_CURRENT_LIST_DIR}/gain.ts -o ${DSP_WASM} -O3 --runtime stub --noAssert --use abort=)
