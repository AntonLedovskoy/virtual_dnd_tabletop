#pragma once

#include <random>

#include "core/dice.h"
#include "core/equipment.h"
#include "core/token.h"

namespace dnd {

// Итог проверки атаки по правилам 2024: 20 на d20 всегда попадает и
// удваивает кости урона, 1 всегда промахивается.
struct AttackCheck {
  bool hit = false;
  bool critical = false;
};

auto CheckAttack(int d20, int attack_bonus, int ac) -> AttackCheck;

// Досягаемость атаки в клетках: ближний бой (0) — одна клетка, дальнобойная —
// двойная обычная дистанция (за ней — автоматический промах). Старый путь без
// профиля оружия; досягаемость и дистанции оружия — в перегрузках ниже.
[[nodiscard]] auto AttackReachCells(int attack_range) -> int;

[[nodiscard]] auto IsAttackInReach(int attack_range, int distance_cells)
    -> bool;

// Досягаемость с учётом выбранного оружия: Reach даёт вторую клетку, у
// дальнобойного оружия предел — длинная дистанция.
[[nodiscard]] auto AttackReachCells(const Token& token) -> int;
[[nodiscard]] auto IsAttackInReach(const Token& token, int distance_cells)
    -> bool;
// Верхняя граница, за которой атака невозможна, и обычная дистанция, за
// которой идёт помеха (0 — ближний бой без помехи).
[[nodiscard]] auto AttackLongRangeCells(const Token& token) -> int;
[[nodiscard]] auto AttackNormalRangeCells(const Token& token) -> int;
[[nodiscard]] auto AttackReachCellsFor(const AttackProfile& profile) -> int;

// Бонус атаки: в режиме характеристик — модификатор характеристики оружия
// (для finesse — лучшая из Силы и Ловкости) плюс мастерство и магический
// бонус листа; вне режима — прежний ручной attack_bonus. Истощение
// вычитается всегда.
[[nodiscard]] auto AttackBonusFor(const Token& token) -> int;

// Урон выбранного оружия: кости профиля плюс модификатор характеристики в
// режиме характеристик. Безоружный удар — 1 + мод Силы. Пусто у старого
// ручного режима без damage. bonus_action — вторая атака лёгким оружием:
// положительный модификатор в неё не входит (2024).
struct AttackDamageProfile {
  DiceExpression expression;
  DamageType type = DamageType::kNone;
  bool valid = false;
};
[[nodiscard]] auto AttackDamageFor(const Token& token,
                                   bool bonus_action = false)
    -> AttackDamageProfile;

// Урон атаки: при критическом попадании кости бросаются дважды, а
// модификатор выражения прибавляется один раз.
auto RollAttackDamage(const DiceExpression& damage, bool critical,
                      std::mt19937& rng) -> DiceRollResult;

}  // namespace dnd
