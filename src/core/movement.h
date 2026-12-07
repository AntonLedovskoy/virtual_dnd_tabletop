#pragma once

#include <string_view>

#include "core/grid_map.h"
#include "core/token.h"

namespace dnd {

// «Сбит с ног»: можно ползти или встать за половину скорости.
inline constexpr std::string_view kProne = "сбит с ног";

// Длина прыжка: в режиме характеристик — значение Силы с разбега (половина
// без разбега, core/abilities.h JumpDistanceFeet), вне режима — прежние
// 10 футов = две клетки.

// Падение: 1d6 дробящего урона за каждые 10 футов, максимум 20d6.
inline constexpr int kFallFeetPerDie = 10;
inline constexpr int kMaxFallDice = 20;

// Максимальная высота падения в команде DM: дальше кости всё равно
// ограничены kMaxFallDice, но число должно оставаться разумным.
inline constexpr int kMaxFallFeet = 2000;

[[nodiscard]] auto IsProne(const Token& token) -> bool;

// Профиль прохождения клеток из листа: скорость, плавание и лазание.
[[nodiscard]] auto MovementProfileFor(const Token& token) -> MovementProfile;

// Клетки, перекрывающие путь: монстры и NPC, кроме недееспособных — сквозь
// них 2024 разрешает проходить. Свой токен и персонажи путников не блокируют.
[[nodiscard]] auto BlockingCells(const std::vector<Token>& tokens,
                                 TokenId mover) -> std::vector<Cell>;

// Сколько клеток движения стоит встать из «сбит с ног»: половина скорости,
// но не меньше одной клетки. Вне боя вставание не тратит запас.
[[nodiscard]] auto StandUpCostCells(const Token& token) -> int;

// Запас движения на ход с учётом рывка.
[[nodiscard]] auto MovementBudgetCells(const Token& token) -> int;

// Остаток движения в бою: бюджет минус потраченное и цена вставания.
// Именно это значение показывает M и проверяет сервер.
[[nodiscard]] auto RemainingMovementCells(const Token& token) -> int;

// Ползание: каждый фут стоит вдвое дороже.
[[nodiscard]] auto CrawlCostCells(int path_cost) -> int;

// Дистанция прыжка в клетках или 0, если цель не на прямой линии.
[[nodiscard]] auto JumpDistanceCells(Cell from, Cell to) -> int;

// Сколько клеток можно перепрыгнуть: длина прыжка в футах, поделённая на
// 5 футов клетки. Может быть 0 (Слабое существо без разбега).
[[nodiscard]] auto JumpReachCells(const Token& token, bool run_up) -> int;

// Свободна ли линия прыжка от стен. Пропасть, вода и лава прыжку не мешают:
// их можно перепрыгнуть, но приземляться в них нельзя.
[[nodiscard]] auto IsJumpPathClear(const GridMap& map, Cell from, Cell to)
    -> bool;

// Сколько d6 урона даёт падение с указанной высоты.
[[nodiscard]] auto FallDamageDice(int feet) -> int;

}  // namespace dnd
