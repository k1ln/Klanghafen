# Nim turns the module into C, zig turns the C into wasm. Done in two steps because
# Nim cannot drive "zig cc" itself on every system.
#   cmake -DNIM= -DZIG= -DSOURCE= -DLIB=<lib/nim> -DCACHE= -DOUT= -DFLAGS=a|b|c -P BuildNim.cmake
cmake_minimum_required(VERSION 3.25) # a -P script starts with no policies
file(REMOVE_RECURSE ${CACHE})
execute_process(COMMAND ${NIM} c --compileOnly --hints:off --skipUserCfg --skipParentCfg
        --cpu:wasm32 --os:any --cc:clang --mm:arc --threads:off --noMain:on
        -d:danger -d:useMalloc -d:noSignalHandler --panics:on --path:${LIB} --nimcache:${CACHE} ${SOURCE}
    COMMAND_ERROR_IS_FATAL ANY)
file(GLOB c_files ${CACHE}/*.c)
get_filename_component(bin ${NIM} DIRECTORY)
string(REPLACE "|" ";" flags "${FLAGS}")
# The functions of core/hafen_dsp.h that the module has. Zig's linker must be told each by name.
set(code "")
foreach(file ${c_files})
    file(READ ${file} text)
    string(APPEND code "${text}")
endforeach()
foreach(f prepare input output set_param process reset note_on note_off note_expression midi midi_out
          transport set_offline latency tail)
    if(code MATCHES ", hafen_${f}\\)")
        list(APPEND flags -Wl,--export=hafen_${f})
    endif()
endforeach()
execute_process(COMMAND ${ZIG} cc ${flags} -I ${bin}/../lib -o ${OUT} ${c_files} COMMAND_ERROR_IS_FATAL ANY)
