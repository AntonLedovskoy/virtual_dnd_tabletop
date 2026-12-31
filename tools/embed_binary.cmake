# Встраивает бинарный файл (собранный шейдер) в C++-заголовок с массивом байт.
# Вызов из сборки:
#   cmake -DINPUT=<файл> -DOUTPUT=<заголовок> -DSYMBOL=<имя массива>
#          -P tools/embed_binary.cmake
# Заголовок подключается один раз, поэтому массив объявлен inline constexpr.

if(NOT INPUT OR NOT OUTPUT OR NOT SYMBOL)
  message(FATAL_ERROR "embed_binary: нужны -DINPUT, -DOUTPUT и -DSYMBOL")
endif()
if(NOT EXISTS "${INPUT}")
  message(FATAL_ERROR "embed_binary: нет входного файла ${INPUT}")
endif()

file(READ "${INPUT}" hex_data HEX)
string(LENGTH "${hex_data}" hex_length)
math(EXPR byte_count "${hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex_data}")
# Двенадцать байт на строку: файл читается в диффе и не разрастается в одну
# строку на несколько тысяч символов.
string(REGEX REPLACE "((0x..,){12})" "\\1\n" rows "${bytes}")

# std::array вместо C-массива: clang-tidy проекта запрещает C-массивы, а
# раскладку это не меняет — std::array хранит элементы подряд.
set(header "${OUTPUT}.tmp")
file(WRITE "${header}"
  "// Сгенерировано tools/embed_binary.cmake — не править руками.\n")
file(APPEND "${header}"
  "// Источник: src/render/shaders/rounded_rect.frag (SPIR-V, glslangValidator).\n")
file(APPEND "${header}" "#pragma once\n\n#include <array>\n\n")
file(APPEND "${header}" "#define DND_HAVE_SHAPE_SHADER 1\n\n")
file(APPEND "${header}" "namespace dnd {\n\n")
file(APPEND "${header}"
  "inline constexpr std::array<unsigned char, ${byte_count}> ${SYMBOL}{\n")
file(APPEND "${header}" "${rows}\n")
file(APPEND "${header}" "};\n\n}  // namespace dnd\n")

# Сначала пишем во временный файл: параллельная сборка не должна увидеть
# половину заголовка.
file(RENAME "${header}" "${OUTPUT}")
