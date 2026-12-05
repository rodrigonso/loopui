if(NOT DEFINED INPUT OR NOT DEFINED OUTPUT OR NOT DEFINED SYMBOL)
    message(FATAL_ERROR "embed_viewer.cmake requires -DINPUT=... -DOUTPUT=... -DSYMBOL=...")
endif()

file(READ "${INPUT}" _hex HEX)
string(LENGTH "${_hex}" _hex_len)
math(EXPR _byte_len "${_hex_len} / 2")

string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){16})" "\\1\n    " _formatted "${_bytes}")

get_filename_component(_out_dir "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

file(WRITE "${OUTPUT}"
"#pragma once\n"
"#include <cstddef>\n"
"#include <string_view>\n"
"\n"
"namespace LoopUIArch\n"
"{\n"
"    inline constexpr unsigned char ${SYMBOL}_Bytes[] = {\n"
"    ${_formatted}\n"
"    0x00\n"
"    };\n"
"    inline constexpr std::size_t ${SYMBOL}_Size = ${_byte_len};\n"
"    inline std::string_view ${SYMBOL}()\n"
"    {\n"
"        return std::string_view(reinterpret_cast<const char*>(${SYMBOL}_Bytes), ${SYMBOL}_Size);\n"
"    }\n"
"}\n")
