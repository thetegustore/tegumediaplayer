# Writes a C++ source file that defines a byte array with a file's contents, and its size:
#   extern const uint8_t <NAME>[];
#   extern const size_t <NAME>_size;
#
#   cmake -DINPUT=<file> -DOUTPUT=<source file> -DNAME=<array name> -P embed_file.cmake

file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" hex_length)
math(EXPR size "${hex_length} / 2")

# 32 bytes to a line
string(REPEAT "[0-9a-f]" 64 line_pattern)
string(REGEX REPLACE "(${line_pattern})" "\\1\n" bytes "${hex}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")

file(WRITE "${OUTPUT}" "#include <cstddef>
#include <cstdint>

extern const uint8_t ${NAME}[] = {
${bytes}
};
extern const size_t ${NAME}_size = ${size};
")
