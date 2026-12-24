set(_link "")
foreach(_f prepare buffer set_param process)
    list(APPEND _link --passL:-Wl,--export=hafen_${_f})
endforeach()
list(JOIN HAFEN_WASM_CC_FLAGS " " _cflags)
hafen_dsp(nim SOURCES gain.nim
    COMMAND ${HAFEN_TOOLS}/nim/bin/nim c --hints:off --skipUserCfg --skipParentCfg
            --cpu:wasm32 --os:any --cc:clang --clang.exe:${HAFEN_ZIGCC} --clang.linkerexe:${HAFEN_ZIGCC}
            --mm:arc --threads:off --noMain:on -d:danger -d:useMalloc -d:noSignalHandler --panics:on
            "--passC:${_cflags}" "--passL:${_cflags} -s" ${_link}
            --nimcache:${CMAKE_BINARY_DIR}/nimcache -o:${DSP_WASM} ${CMAKE_CURRENT_LIST_DIR}/gain.nim)
