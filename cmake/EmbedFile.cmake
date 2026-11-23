# embed_file(<entrada> <salida.cpp> <simbolo>)
# Genera un .cpp con `extern const unsigned char <simbolo>[]` y `<simbolo>_size`.
function(embed_file INPUT OUTPUT SYMBOL)
  file(READ "${INPUT}" _hex HEX)
  string(LENGTH "${_hex}" _len)
  math(EXPR _size "${_len} / 2")
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _arr "${_hex}")
  file(WRITE "${OUTPUT}"
    "// Generado por cmake/EmbedFile.cmake desde ${INPUT}\n"
    "extern const unsigned char ${SYMBOL}[];\n"
    "extern const unsigned long long ${SYMBOL}_size;\n"
    "const unsigned char ${SYMBOL}[] = {${_arr}0};\n"
    "const unsigned long long ${SYMBOL}_size = ${_size};\n")
endfunction()
