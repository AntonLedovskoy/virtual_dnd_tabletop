#pragma once

#include <array>
#include <utility>

namespace dnd {

// Кнопки масштаба интерфейса: 100%, 125%, 150%, 200%.
inline constexpr std::array<float, 4> kUiScales{1.0F, 1.25F, 1.5F, 2.0F};
// Минимум логического экрана под панель меню 640x660 с полями: масштаб
// выше 100% разрешён, только если панель влезает целиком.
inline constexpr float kMenuMinWidthLogical = 680.0F;
inline constexpr float kMenuMinHeightLogical = 720.0F;

// Влезает ли панель меню при масштабе requested в окно width×height.
[[nodiscard]] auto UiScaleFits(float requested, int width, int height) -> bool;

// Масштаб, который реально применится: requested, если панель влезает,
// иначе 100%.
[[nodiscard]] auto EffectiveUiScale(float requested, int width, int height)
    -> float;

// Соседний индекс масштаба в пределах таблицы: шаг steps со сжатием к краю.
[[nodiscard]] auto StepUiScaleIndex(int index, int steps) -> int;

// Проценты для строки лога: 100, 125, 150, 200.
[[nodiscard]] auto UiScalePercent(int index) -> int;

// Минимальный размер окна, при котором панель меню влезает при масштабе
// requested.
[[nodiscard]] auto UiScaleWindowMinimum(float requested) -> std::pair<int, int>;

// Логическое разрешение под масштабом: размер окна, делённый на масштаб.
[[nodiscard]] auto UiScaleLogicalSize(int width, int height, float scale)
    -> std::pair<int, int>;

}  // namespace dnd
