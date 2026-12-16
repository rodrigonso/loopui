if(NOT DEFINED INPUT OR NOT DEFINED OUTPUT OR NOT DEFINED SYMBOL)
    message(FATAL_ERROR "embed_binary.cmake requires -DINPUT=... -DOUTPUT=... -DSYMBOL=...")
endif()

file(READ "${INPUT}" _hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){16})" "\\1\n    " _formatted "${_bytes}")

get_filename_component(_out_dir "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

file(WRITE "${OUTPUT}"
"#pragma once\n"
"\n"
"inline constexpr unsigned char ${SYMBOL}[] = {\n"
"    ${_formatted}\n"
"};\n")

if(DEFINED IMAGE_SHADER)
    file(SHA256 "${INPUT}" _hash)
    string(SUBSTRING "${_hash}" 0 16 _key)
    file(APPEND "${OUTPUT}"
        "#include \"loopui/platform/renderer/types.h\"\n"
        "namespace ImageShaders {\n"
        "inline constexpr Renderer::ImageShader ${IMAGE_SHADER}{ ${SYMBOL}, sizeof(${SYMBOL}), 0x${_key}ULL };\n"
        "}\n")
endif()
