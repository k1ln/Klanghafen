# cmake -DDIRS=<folder|folder...> -DOUT=<header> -P EmbedUi.cmake: the files of the UI as byte
# arrays. A file in an earlier folder replaces one of the same name in a later one.
cmake_minimum_required(VERSION 3.25) # a -P script starts with no policies
string(REPLACE "|" ";" DIRS "${DIRS}")
set(arrays "")
set(table "")
set(names "")
set(n 0)
foreach(dir IN LISTS DIRS)
    file(GLOB_RECURSE files RELATIVE ${dir} ${dir}/*)
    list(FILTER files EXCLUDE REGEX "(^|/)\\.")
    list(SORT files)
    foreach(name IN LISTS files)
        if(name IN_LIST names)
            continue()
        endif()
        list(APPEND names ${name})
        file(READ ${dir}/${name} hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
        string(APPEND arrays "static const unsigned char ui_${n}[] = {${bytes}0x00};\n")
        string(APPEND table "    { \"${name}\", ui_${n}, sizeof ui_${n} - 1 },\n")
        math(EXPR n "${n} + 1")
    endforeach()
endforeach()
file(WRITE ${OUT} "// Generated from the UI folders.\n#include <cstddef>\n${arrays}
struct UiFile { const char* path; const unsigned char* data; std::size_t size; };
static const UiFile uiFiles[] = {\n${table}};\n")
