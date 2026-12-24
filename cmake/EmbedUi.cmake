# cmake -DDIR=<ui folder> -DOUT=<header> -P EmbedUi.cmake: every file of ui/ as a byte array.
file(GLOB_RECURSE files RELATIVE ${DIR} ${DIR}/*)
list(FILTER files EXCLUDE REGEX "(^|/)\\.")
list(SORT files)
set(arrays "")
set(table "")
set(n 0)
foreach(name IN LISTS files)
    file(READ ${DIR}/${name} hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    string(APPEND arrays "static const unsigned char ui_${n}[] = {${bytes}0x00};\n")
    string(APPEND table "    { \"${name}\", ui_${n}, sizeof ui_${n} - 1 },\n")
    math(EXPR n "${n} + 1")
endforeach()
file(WRITE ${OUT} "// Generated from ui/.\n#include <cstddef>\n${arrays}
struct UiFile { const char* path; const unsigned char* data; std::size_t size; };
static const UiFile uiFiles[] = {\n${table}};\n")
