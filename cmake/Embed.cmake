# cmake -DIN=<file> -DOUT=<header> -P Embed.cmake: the file as a byte array.
file(READ ${IN} hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE ${OUT} "static const unsigned char dsp_wasm[] = { ${bytes} };\n")
