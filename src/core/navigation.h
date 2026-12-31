#pragma once

#include <cstddef>
#include <optional>

namespace dnd {

// Навигация по спискам стола (сцены, файлы кампаний): вынесена из App, чтобы
// крайние случаи проверялись тестами без окна.

// Соседний индекс по кругу. Пустой список — 0.
[[nodiscard]] auto WrapIndex(std::size_t current, int delta, std::size_t count)
    -> std::size_t;

// Соседний индекс без перехода через край: стрелка на первом/последнем
// элементе ничего не меняет.
[[nodiscard]] auto StepIndex(std::size_t current, int delta, std::size_t count)
    -> std::size_t;

// Что открыть после удаления элемента removed, если осталось remaining.
// Удалённая первая сцена заменяется следующей, иначе открывается предыдущая.
[[nodiscard]] auto IndexAfterDelete(std::size_t removed, std::size_t remaining)
    -> std::size_t;

// Индекс по цифре 1–9; nullopt, если такого элемента нет.
[[nodiscard]] auto IndexForDigit(int digit, std::size_t count)
    -> std::optional<std::size_t>;

// Начало окна списка после прокрутки на delta строк. Окно не выходит за
// границы списка: прокрутка вверх упирается в первую строку, вниз — так,
// чтобы последняя строка списка осталась видимой. Короткий список — 0.
[[nodiscard]] auto ScrollWindow(std::size_t first, int delta, std::size_t count,
                                std::size_t visible) -> std::size_t;

// Начало окна так, чтобы строка row была видна: шаг за край прокручивает окно
// ровно на одну строку. Короткий список — 0.
[[nodiscard]] auto FollowRow(std::size_t row, std::size_t first,
                             std::size_t count, std::size_t visible)
    -> std::size_t;

// Начало окна, где строка row стоит по центру (сцены, состав боя); окно не
// выходит за края списка. Короткий список — 0.
[[nodiscard]] auto CenterWindow(std::size_t row, std::size_t count,
                                std::size_t visible) -> std::size_t;

// Начало окна, в котором строка row остаётся видимой при листании окнами
// (состояния): окно прижимается к концу списка. Короткий список — 0.
[[nodiscard]] auto FollowWindow(std::size_t row, std::size_t count,
                                std::size_t visible) -> std::size_t;

// Подтягивает выбор внутрь окна [first, first + visible): после прокрутки
// полосы выбранная строка остаётся видимой.
[[nodiscard]] auto ClampRowToWindow(std::size_t row, std::size_t first,
                                    std::size_t count, std::size_t visible)
    -> std::size_t;

}  // namespace dnd
