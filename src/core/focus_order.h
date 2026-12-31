#pragma once

#include <cstdint>

namespace dnd {

// Куда идёт обход виджетов: вперёд по Tab, назад по Shift+Tab.
enum class FocusDirection : std::uint8_t {
  kBackward = 0,
  kForward = 1,
};

// Фокус — индекс виджета в цепочке экрана; -1 — фокуса нет.
inline constexpr int kNoFocus = -1;

// true, если индекс указывает внутрь цепочки: фокус мог остаться на виджете,
// который экран уже убрал.
[[nodiscard]] auto FocusIndexValid(int index, int count) -> bool;

// Следующий виджет по кругу. Из «нет фокуса» обход начинается с края:
// вперёд — первый, назад — последний. Пустая цепочка даёт «нет фокуса».
[[nodiscard]] auto NextFocusIndex(int current, int count,
                                  FocusDirection direction) -> int;

}  // namespace dnd
