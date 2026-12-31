#pragma once

#include <string>
#include <string_view>

namespace dnd {

// Разбирает целое со знаком целиком: пустая строка, мусор и хвост — отказ.
[[nodiscard]] auto ParseSignedNumber(std::string_view text, int& value) -> bool;

// Добавляет цифры (и минус в начале, если он разрешён) из text в buffer,
// пропуская всё остальное и не выпуская значение за пределы
// minimum..maximum.
auto AppendBoundedNumber(std::string& buffer, std::string_view text,
                         int minimum, int maximum, bool allow_negative) -> void;

// Проверка кандидата целиком: пустая строка и одинокий минус (когда он
// разрешён) допустимы, остальное — число в границах minimum..maximum.
[[nodiscard]] auto AcceptBoundedNumber(std::string_view candidate, int minimum,
                                       int maximum, bool allow_negative)
    -> bool;

}  // namespace dnd
