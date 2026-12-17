# Writes a C++ header holding a file's bytes: cmake -DSOURCE=<file> -DOUTPUT=<header> -DSYMBOL=<name> -P embed.cmake
# (after SafeHouse's cmake/embed-image.cmake)
file(READ "${SOURCE}" bytes HEX)
string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
file(WRITE "${OUTPUT}" "#pragma once\n// Generated from ${SOURCE}\ninline const unsigned char ${SYMBOL}[] = {${bytes}};\n")
