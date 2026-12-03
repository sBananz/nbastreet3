# embed_file.cmake -DIN=<file> -DOUT=<file.c> -DNAME=<symbol>
# Writes OUT defining `const unsigned char NAME[]` and `const unsigned int
# NAME_len` with IN's bytes (assets/pro_controller.png, src/button_icons.c).
# A missing IN gives an empty array (length 0).
if(EXISTS "${IN}")
    file(READ "${IN}" _hex HEX)
    string(LENGTH "${_hex}" _n)
    math(EXPR _len "${_n} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
    string(REGEX REPLACE "((0x..,){32})" "\\1\n" _bytes "${_bytes}")
else()
    set(_len 0)
    set(_bytes "0")
endif()
file(WRITE "${OUT}.new"
    "/* Generated from ${IN} by cmake/embed_file.cmake. */\n"
    "const unsigned char ${NAME}[] = {\n${_bytes}\n};\n"
    "const unsigned int ${NAME}_len = ${_len};\n")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OUT}.new" "${OUT}")
file(REMOVE "${OUT}.new")
