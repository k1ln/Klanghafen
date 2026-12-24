# cmake -DIN=<file> -DOUT=<header> [-DNAME=<array name>] -P Embed.cmake: the file as a byte array.
if(NOT NAME)
    set(NAME dsp_wasm)
endif()
file(READ ${IN} hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE ${OUT} "static const unsigned char ${NAME}[] = { ${bytes} };\n")
