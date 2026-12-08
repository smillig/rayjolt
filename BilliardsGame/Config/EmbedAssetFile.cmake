# Pure CMake binary-to-C++ byte array generator
# Usage: cmake -DINPUT_FILE=<path> -DOUTPUT_FILE=<path> -DSYMBOL_NAME=<name> -P EmbedAssetFile.cmake

if(NOT DEFINED INPUT_FILE OR NOT DEFINED OUTPUT_FILE OR NOT DEFINED SYMBOL_NAME)
    message(FATAL_ERROR "EmbedAssetFile.cmake requires INPUT_FILE, OUTPUT_FILE, and SYMBOL_NAME")
endif()

file(SIZE "${INPUT_FILE}" FILE_SIZE)

if(FILE_SIZE EQUAL 0)
    set(BYTE_ARRAY_BODY "    0x00")
else()
    file(READ "${INPUT_FILE}" HEX_DATA HEX)
    # Convert pairs of hex digits into C++ byte literals (0xAB,)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," BYTE_LIST "${HEX_DATA}")
    # Wrap lines every 16 bytes (16 * 5 = 80 chars) for compiler friendliness
    string(REGEX REPLACE "(.{80})" "\\1\n    " BYTE_ARRAY_BODY "${BYTE_LIST}")
    set(BYTE_ARRAY_BODY "    ${BYTE_ARRAY_BODY}")
endif()

file(WRITE "${OUTPUT_FILE}"
"// Auto-generated from ${INPUT_FILE}\n"
"#include <cstddef>\n\n"
"extern const unsigned char g_asset_${SYMBOL_NAME}[] = {\n"
"${BYTE_ARRAY_BODY}\n"
"};\n"
"extern const size_t g_asset_${SYMBOL_NAME}_size = ${FILE_SIZE};\n"
)
