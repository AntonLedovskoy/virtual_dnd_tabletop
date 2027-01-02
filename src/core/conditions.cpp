#include "core/conditions.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "core/equipment.h"
#include "core/light.h"
#include "core/movement.h"
#include "core/units.h"
#include "core/visibility.h"

namespace dnd {
namespace {

auto Plural(int count, std::string_view one, std::string_view few,
            std::string_view many) -> std::string_view {
  const int last_two = count % 100;
  const int last = count % 10;
  if (last_two >= 11 && last_two <= 14) {
    return many;
  }
  if (last == 1) {
    return one;
  }
  if (last >= 2 && last <= 4) {
    return few;
  }
  return many;
}

auto FormatUnit(int count, std::string_view one, std::string_view few,
                std::string_view many) -> std::string {
  return std::to_string(count) + " " +
         std::string(Plural(count, one, few, many));
}

}  // namespace

auto FormatConditionDuration(int seconds) -> std::string {
  if (seconds <= 0) {
    return "до снятия";
  }
  if (seconds % kSecondsPerHour == 0) {
    return FormatUnit(seconds / kSecondsPerHour, "час", "часа", "часов");
  }
  if (seconds % kSecondsPerMinute == 0) {
    return FormatUnit(seconds / kSecondsPerMinute, "минута", "минуты", "минут");
  }
  if (seconds % kSecondsPerRound == 0) {
    return FormatUnit(seconds / kSecondsPerRound, "ход", "хода", "ходов");
  }
  return FormatUnit(seconds, "секунда", "секунды", "секунд");
}

auto ConcentrationDc(int damage) -> int {
  return std::min(30, std::max(10, damage / 2));
}

auto IsIncapacitatingCondition(std::string_view name) -> bool {
  return name == kUnconscious || name == kIncapacitated || name == kDead ||
         name == "парализован" || name == "оглушён" || name == "окаменел";
}

auto IsIncapacitated(const Token& token) -> bool {
  if (token.hp == 0) {
    return true;
  }
  return std::ranges::any_of(token.conditions,
                             [](const Condition& condition) -> bool {
                               return IsIncapacitatingCondition(condition.name);
                             });
}

auto DefaultConditions() -> const std::vector<std::string>& {
  // Константа названа по стилю проекта (kCamelCase), хотя clang-tidy для
  // локальных констант ждёт lower_case.
  // NOLINTNEXTLINE(readability-identifier-naming)
  static const std::vector<std::string> kConditions{
      "ослеплён",
      "очарован",
      "оглох",
      "испуган",
      "захвачен",
      std::string(kIncapacitated),
      "невидим",
      "парализован",
      "окаменел",
      "отравлен",
      "сбит с ног",
      "опутан",
      "оглушён",
      std::string(kUnconscious),
      std::string(kExhaustion),
      std::string(kSurprised),
  };
  return kConditions;
}

auto HasCondition(const Token& token, std::string_view name) -> bool {
  return std::ranges::any_of(token.conditions,
                             [name](const Condition& condition) -> bool {
                               return condition.name == name;
                             });
}

auto ConditionSource(const Token& token, std::string_view name) -> TokenId {
  for (const Condition& condition : token.conditions) {
    if (condition.name == name) {
      return condition.source_id;
    }
  }
  return 0;
}

auto IsCharmedAgainst(const Token& attacker, TokenId target) -> bool {
  return target != 0 && HasCondition(attacker, kCharmed) &&
         ConditionSource(attacker, kCharmed) == target;
}

auto FrightenedSource(const Token& token) -> TokenId {
  return ConditionSource(token, kFrightened);
}

auto IsApproaching(Cell from, Cell to, Cell source) -> bool {
  const auto distance = [](Cell first, Cell second) -> int {
    return std::max(std::abs(first.x - second.x), std::abs(first.y - second.y));
  };
  return distance(to, source) < distance(from, source);
}

auto ExhaustionLevel(const std::vector<Condition>& conditions) -> int {
  const auto count =
      std::ranges::count_if(conditions, [](const Condition& condition) -> bool {
        return condition.name == kExhaustion;
      });
  return std::min(kMaxExhaustionLevel, static_cast<int>(count));
}

auto ExhaustionLevel(const Token& token) -> int {
  return ExhaustionLevel(token.conditions);
}

auto ExhaustionPenalty(const Token& token) -> int {
  return 2 * ExhaustionLevel(token);
}

auto ExhaustionSpeedPenaltyCells(const Token& token) -> int {
  // В проекте клетка — 1,5 м, то есть 5 футов: штраф −5 футов за уровень.
  return ExhaustionLevel(token);
}

auto IsSpeedZeroed(const Token& token) -> bool {
  return HasCondition(token, "захвачен") || HasCondition(token, "опутан") ||
         HasCondition(token, "парализован") || HasCondition(token, "оглушён") ||
         HasCondition(token, "окаменел") || HasCondition(token, kUnconscious) ||
         HasCondition(token, kDead);
}

auto EffectiveSpeedCells(const Token& token) -> int {
  if (IsSpeedZeroed(token)) {
    return 0;
  }
  const int base = SpeedToCells(token.speed) -
                   ExhaustionSpeedPenaltyCells(token) -
                   ArmorSpeedPenaltyCells(token);
  return std::max(0, base);
}

auto DodgeActive(const Token& token) -> bool {
  return token.dodging && !IsIncapacitated(token) &&
         EffectiveSpeedCells(token) > 0;
}

auto AutoFailSaveCondition(const Token& token, Ability ability)
    -> std::string_view {
  if (ability != Ability::kStrength && ability != Ability::kDexterity) {
    return {};
  }
  static constexpr std::array<std::string_view, 4> auto_fail_names{
      "парализован",
      "оглушён",
      "окаменел",
      kUnconscious,
  };
  for (const std::string_view name : auto_fail_names) {
    if (HasCondition(token, name)) {
      return name;
    }
  }
  // Старые сцены и промежуточные состояния: 0 HP — это «без сознания».
  if (token.hp <= 0) {
    return kUnconscious;
  }
  return {};
}

auto SaveRollModesFor(const Token& token, Ability ability) -> SaveRollModes {
  SaveRollModes modes;
  if (!AutoFailSaveCondition(token, ability).empty()) {
    modes.auto_fail = true;
    return modes;
  }
  if (ability == Ability::kDexterity) {
    // Уклонение: преимущество на спасбросках Ловкости до начала своего хода.
    if (DodgeActive(token)) {
      modes.advantage = true;
    }
    // «Опутан»: помеха на спасбросках Ловкости (SRD 5.2.1).
    if (HasCondition(token, "опутан")) {
      modes.disadvantage = true;
    }
    if (modes.advantage && modes.disadvantage) {
      modes.advantage = false;
      modes.disadvantage = false;
    }
  }
  return modes;
}

auto AttackRollModesFor(const Token& attacker, const Token& target,
                        int distance_cells, int attack_range_cells,
                        bool threatened, bool can_see_target,
                        bool target_can_see_attacker, bool frightened_applies)
    -> AttackRollModes {
  AttackRollModes modes;
  const auto advantage = [&modes]() -> void { modes.advantage = true; };
  const auto disadvantage = [&modes]() -> void { modes.disadvantage = true; };

  // Атакующий: ослеплён, отравлен, сбит с ног, опутан. Испуг даёт помеху,
  // только пока источник страха в поле зрения.
  if (HasCondition(attacker, kBlinded) || HasCondition(attacker, "отравлен") ||
      HasCondition(attacker, kProne) || HasCondition(attacker, "опутан")) {
    disadvantage();
  }
  if (HasCondition(attacker, kFrightened) && frightened_applies) {
    disadvantage();
  }
  if (HasCondition(attacker, "невидим")) {
    advantage();
  }
  // Захваченный бьёт с помехой по всем, кроме захватившего. Ссылки на
  // захватившего в токене нет: он должен быть в 5 футах, поэтому соседняя
  // цель считается им, а дальняя — любой другой (упрощение).
  if (HasCondition(attacker, "захвачен") && distance_cells > 1) {
    disadvantage();
  }
  // Цель: ослеплена, невидима, сбита с ног, опутана, обездвижена.
  if (HasCondition(target, "ослеплён") || HasCondition(target, "опутан") ||
      HasCondition(target, "парализован") || HasCondition(target, "оглушён") ||
      HasCondition(target, "окаменел") || HasCondition(target, kUnconscious)) {
    advantage();
  }
  if (HasCondition(target, "невидим")) {
    disadvantage();
  }
  if (HasCondition(target, kProne)) {
    // Лежачего бьют с преимуществом только в 5 футах, иначе с помехой.
    if (distance_cells <= 1) {
      advantage();
    } else {
      disadvantage();
    }
  }
  // Уклонение: помеха атакам, пока цель видит атакующего и уклонение
  // действует (дееспособна, скорость не 0).
  if (DodgeActive(target) && target_can_see_attacker) {
    disadvantage();
  }
  // Сильное затемнение и тьма: цель не видна — помеха, атакующего не видно —
  // преимущество (2024 «эффективно ослеплён»). В одном облаке дыма или в
  // общей тьме обе поправки гасятся.
  if (!can_see_target) {
    disadvantage();
  }
  if (!target_can_see_attacker) {
    advantage();
  }
  // Дальнобойная атака: на дистанции и в 5 футах от другого противника.
  if (attack_range_cells > 0) {
    if (distance_cells > attack_range_cells || threatened) {
      disadvantage();
    }
  }
  return modes;
}

auto CanSeeForAttack(const GridMap& map, const LightField& light,
                     const Token& observer, Cell cell) -> bool {
  if (HasCondition(observer, kBlinded)) {
    return false;
  }
  // Сильное затемнение закрывает взгляд в обе стороны: из облака дыма не
  // видно наружу, снаружи не видно в облако.
  if (map.ObscurementAt(observer.cell) == Obscurement::kHeavy ||
      map.ObscurementAt(cell) == Obscurement::kHeavy) {
    return false;
  }
  if (light.At(cell) != LightLevel::kDark) {
    return true;
  }
  const int distance = std::max(std::abs(observer.cell.x - cell.x),
                                std::abs(observer.cell.y - cell.y));
  return distance <= observer.darkvision_cells;
}

auto CanSeeCell(const GridMap& map, const LightField& light,
                const Token& observer, Cell cell) -> bool {
  return HasLineOfSight(map, observer.cell, cell) &&
         CanSeeForAttack(map, light, observer, cell);
}

auto IsAutoCriticalOnHit(const Token& target, int distance_cells) -> bool {
  if (distance_cells > 1) {
    return false;
  }
  return HasCondition(target, "парализован") ||
         HasCondition(target, kUnconscious);
}

auto EffectiveDamageProfile(const Token& target) -> DamageProfile {
  DamageProfile profile{.resist = target.resist,
                        .vulnerable = target.vulnerable,
                        .immune = target.immune};
  if (HasCondition(target, "окаменел")) {
    profile.resist |= kAllDamageTypes;
    profile.immune |= DamageTypeBit(DamageType::kPoison);
  }
  return profile;
}

auto IsSurprised(const Token& token) -> bool {
  return HasCondition(token, kSurprised);
}

auto InitiativeRollModesFor(const Token& token) -> AttackRollModes {
  AttackRollModes modes;
  if (HasCondition(token, "невидим")) {
    modes.advantage = true;
  }
  if (IsSurprised(token) || IsIncapacitated(token)) {
    modes.disadvantage = true;
  }
  return modes;
}

}  // namespace dnd
