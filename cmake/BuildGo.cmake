# cmake -DTOOLS= -DSOURCE=<plugin folder> -DEXTRA=<libm.go> -DLIB=<lib/go> -DBUILD= -DNAME= -DOUT= -P BuildGo.cmake
# TinyGo builds a package, so one is put together in the build folder: the plugin's files and
# libm.go, and Klanghafen's library as the sub-package "hafen". Its module is "hafenplugin", unless the plugin brings its own go.mod.
cmake_minimum_required(VERSION 3.25) # a -P script starts with no policies
if(CMAKE_HOST_WIN32)
    set(exe .exe)
endif()

set(package ${BUILD}/go-src/${NAME})
file(REMOVE_RECURSE ${package})
file(GLOB_RECURSE sources RELATIVE ${SOURCE} ${SOURCE}/*.go ${SOURCE}/go.mod ${SOURCE}/go.sum)
foreach(source IN LISTS sources)
    configure_file(${SOURCE}/${source} ${package}/${source} COPYONLY)
endforeach()
configure_file(${EXTRA} ${package}/hafen_libm.go COPYONLY)
if(NOT EXISTS ${SOURCE}/hafen) # a plugin's own folder of that name wins
    configure_file(${LIB}/hafen.go ${package}/hafen/hafen.go COPYONLY)
endif()
if(NOT EXISTS ${package}/go.mod)
    file(WRITE ${package}/go.mod "module hafenplugin\n\ngo 1.26\n")
endif()

set(ENV{GOROOT} ${TOOLS}/go)
set(ENV{GOTOOLCHAIN} local) # never download another Go
set(ENV{GOPATH} ${BUILD}/go)
set(ENV{GOCACHE} ${BUILD}/go-cache)
set(ENV{WASMOPT} ${TOOLS}/binaryen/bin/wasm-opt${exe})
if(CMAKE_HOST_WIN32)
    set(ENV{PATH} "${TOOLS}/go/bin;$ENV{PATH}")
else()
    set(ENV{PATH} "${TOOLS}/go/bin:$ENV{PATH}")
endif()
execute_process(COMMAND ${TOOLS}/tinygo/bin/tinygo${exe} build -target=wasm-unknown -opt=2 -no-debug -panic=trap
        -o ${OUT} . WORKING_DIRECTORY ${package} COMMAND_ERROR_IS_FATAL ANY)

# TinyGo's runtime wants _initialize called first. The hosts only call the functions of
# core/hafen_dsp.h, so it becomes the module's start function, which runs when it is loaded.
set(wabt ${TOOLS}/wabt/bin)
execute_process(COMMAND ${wabt}/wasm2wat${exe} ${OUT} -o ${OUT}.wat COMMAND_ERROR_IS_FATAL ANY)
file(READ ${OUT}.wat text)
if(NOT text MATCHES "\\(export \"_initialize\" \\(func ([^)]+)\\)\\)")
    message(FATAL_ERROR "${OUT} has no _initialize")
endif()
set(function ${CMAKE_MATCH_1})
string(STRIP "${text}" text)
string(REGEX REPLACE "\\)$" "\n  (start ${function}))\n" text "${text}")
file(WRITE ${OUT}.wat "${text}")
execute_process(COMMAND ${wabt}/wat2wasm${exe} ${OUT}.wat -o ${OUT} COMMAND_ERROR_IS_FATAL ANY)
file(REMOVE ${OUT}.wat)
