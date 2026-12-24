hafen_dsp(assemblyscript SOURCES gain.ts
    COMMAND ${HAFEN_TOOLS}/assemblyscript/node_modules/.bin/asc ${CMAKE_CURRENT_LIST_DIR}/gain.ts
            -o ${DSP_WASM} -O3 --runtime stub --noAssert --use abort=)
