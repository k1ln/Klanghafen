cmake_minimum_required(VERSION 3.25)
# The oldest macOS the plugins run on. It must be set before project(), or the build machine's
# own version is used.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS the plugins run on")
project(Klanghafen VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJC OBJCXX)
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# 17: clap-wrapper does not compile as 20, the Audio Unit SDK needs at least 17.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(HAFEN_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(HAFEN_TOOLS ${CMAKE_SOURCE_DIR}/build/tools)
set(HAFEN_LANGUAGES "c;cpp;rust;zig;assemblyscript;nim;faust;d;go" CACHE STRING
    "Languages whose plugins are built. Narrow it if you lack a compiler.")
set(HAFEN_PLUGINS "" CACHE STRING
    "Plugin folders to build. Empty: the gains of languages/, and examples/ and plugins/.")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
option(HAFEN_DEV "Development plugins: they reload <build>/live/<name>.wasm when it changes. Never ship them." OFF)

if(NOT EXISTS ${HAFEN_TOOLS}/zig)
    message(FATAL_ERROR "Compilers are missing. Run first: python3 tools/setup.py")
endif()

enable_testing()
add_test(NAME editor COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/core/test/editor_test.py)
# The compiler pack, where one was made (tools/pack.py).
if(EXISTS ${CMAKE_BINARY_DIR}/compilers)
    add_test(NAME compile_pack COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/core/test/compile_test.py
             ${CMAKE_BINARY_DIR}/compilers/hafen-compile${CMAKE_EXECUTABLE_SUFFIX} ${CMAKE_BINARY_DIR}/compilers)
    set_tests_properties(compile_pack PROPERTIES TIMEOUT 1800)
endif()
# Windows: link the C runtime statically, so users need no redistributable. clap-wrapper and the
# VST3 SDK default to different runtimes, and mixing them does not link.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)

# The SDK and wrapper code ends up in shared libraries, which Linux only links if it is
# position independent.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(cmake/Sdks.cmake)
include(cmake/Ui.cmake)
include(cmake/Lv2.cmake)
include(cmake/Plugin.cmake)
include(cmake/Dsp.cmake)
