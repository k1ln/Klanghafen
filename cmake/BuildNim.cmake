# Nim turns the module into C, zig turns the C into wasm. Done in two steps because
# Nim cannot drive "zig cc" itself on every system.
#   cmake -DNIM= -DZIG= -DSOURCE= -DCACHE= -DOUT= -DFLAGS=a|b|c -P BuildNim.cmake
file(REMOVE_RECURSE ${CACHE})
execute_process(COMMAND ${NIM} c --compileOnly --hints:off --skipUserCfg --skipParentCfg
        --cpu:wasm32 --os:any --cc:clang --mm:arc --threads:off --noMain:on
        -d:danger -d:useMalloc -d:noSignalHandler --panics:on --nimcache:${CACHE} ${SOURCE}
    COMMAND_ERROR_IS_FATAL ANY)
file(GLOB c_files ${CACHE}/*.c)
get_filename_component(bin ${NIM} DIRECTORY)
string(REPLACE "|" ";" flags "${FLAGS}")
foreach(f prepare buffer set_param process)
    list(APPEND flags -Wl,--export=hafen_${f})
endforeach()
execute_process(COMMAND ${ZIG} cc ${flags} -I ${bin}/../lib -o ${OUT} ${c_files} COMMAND_ERROR_IS_FATAL ANY)
