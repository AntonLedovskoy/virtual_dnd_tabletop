#pragma once

#include <algorithm>
#include <iterator>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/conditions.h"
#include "core/game_state.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

inline constexpr int kMaxSheetBonus = 100;

// Порядок открытых клеток: по строкам, затем по столбцам. Тот же порядок
// дают обходы области в RevealArea/HideArea, поэтому слияния идут за один
// проход, а IsRevealed обходится двоичным поиском.

inline auto CellOrder(const Cell& left, const Cell& right) -> bool {
  if (left.y != right.y) {
    return left.y < right.y;
  }
  return left.x < right.x;
}

// Клетки карты внутри круга, по возрастанию CellOrder.

inline auto CellsInArea(const GridMap& map, Cell center, int radius)
    -> std::vector<Cell> {
  std::vector<Cell> cells;
  const int radius_squared = radius * radius;
  for (int y = center.y - radius; y <= center.y + radius; ++y) {
    for (int x = center.x - radius; x <= center.x + radius; ++x) {
      const int delta_x = x - center.x;
      const int delta_y = y - center.y;
      if ((delta_x * delta_x) + (delta_y * delta_y) > radius_squared) {
        continue;
      }
      const Cell cell{.x = x, .y = y};
      if (map.Contains(cell)) {
        cells.push_back(cell);
      }
    }
  }
  return cells;
}

inline auto AddConditionIfMissing(Token& token, Condition condition) -> bool {
  const bool exists = std::ranges::any_of(
      token.conditions, [&condition](const Condition& other) -> bool {
        return other.name == condition.name;
      });
  if (exists) {
    return false;
  }
  token.conditions.push_back(std::move(condition));
  return true;
}

inline auto RemoveCondition(Token& token, std::string_view name) -> bool {
  return std::erase_if(token.conditions,
                       [name](const Condition& condition) -> bool {
                         return condition.name == name;
                       }) > 0;
}

// 2024: «без сознания» включает «сбит с ног». Оба состояния живут отдельно:
// лечение снимает только «без сознания», и персонаж встаёт из «сбит с ног»
// обычным движением.

inline auto AddUnconscious(Token& token) -> void {
  AddConditionIfMissing(token, Condition{std::string(kUnconscious)});
  AddConditionIfMissing(token, Condition{std::string(kProne)});
}

// Гибель: «без сознания» заменяется на «мёртв»; стабильность больше не
// действует.

inline auto KillToken(Token& token) -> void {
  RemoveCondition(token, kUnconscious);
  RemoveCondition(token, kStable);
  AddConditionIfMissing(token, Condition{std::string(kDead)});
}

// Длинный отдых снимает ровно один уровень истощения; уровни хранятся
// отдельными записями состояния.

inline auto RemoveExhaustionLevel(Token& token) -> bool {
  const auto it =
      std::find_if(token.conditions.begin(),
                   token.conditions.end(),  // NOLINT(modernize-use-ranges)
                   [](const Condition& condition) -> bool {
                     return condition.name == kExhaustion;
                   });
  if (it == token.conditions.end()) {
    return false;
  }
  token.conditions.erase(it);
  return true;
}

// Стабильный персонаж приходит в себя с 1 HP, когда истекает срок
// «стабилен» (1d4 часа по 2024).

inline auto RecoverStable(Token& token) -> void {
  token.hp = 1;
  token.death_save_successes = 0;
  token.death_save_failures = 0;
  RemoveCondition(token, kUnconscious);
}

// Прокручивает игровое время для состояний одного токена: срочные
// уменьшаются на seconds, нулевые держатся до ручного снятия. Возвращает
// true, если набор состояний изменился.

inline auto TickConditions(Token& token, int seconds) -> bool {
  if (seconds <= 0) {
    return false;
  }
  const std::size_t before = token.conditions.size();
  bool stable_expired = false;
  for (auto it = token.conditions.begin(); it != token.conditions.end();) {
    if (it->seconds <= 0) {
      ++it;
      continue;
    }
    it->seconds -= seconds;
    if (it->seconds > 0) {
      ++it;
      continue;
    }
    if (it->name == kStable) {
      stable_expired = true;
    }
    it = token.conditions.erase(it);
  }
  if (stable_expired && token.hp == 0 && !HasCondition(token, kDead)) {
    RecoverStable(token);
  }
  return token.conditions.size() != before;
}

// Отдых по правилам 2024 тоже двигает игровое время.

inline constexpr int kShortRestSeconds = 1 * kSecondsPerHour;

inline constexpr int kLongRestSeconds = 8 * kSecondsPerHour;

// Повышение уровня по правилам 2024: за каждый новый уровень максимум HP
// растёт на среднее кости хитов плюс модификатор Телосложения (не меньше 1),
// текущие HP — на столько же, если персонаж не лежит без сознания. На
// рубежах 5/9/13/17 растёт бонус мастерства: он уже включён в итоговые
// бонусы атаки и спасброска листа, поэтому их значение поднимается на 1.

inline auto ApplyLevelGains(Token& token, int from_level, int to_level,
                            bool gain_hp) -> void {
  if (token.kind != TokenKind::kPlayer || to_level <= from_level) {
    return;
  }
  const int hp_gain =
      HitPointsPerLevel(token.hit_die, EffectiveConModifier(token)) *
      (to_level - from_level);
  if (gain_hp) {
    token.max_hp += hp_gain;
  }
  if (gain_hp && token.hp > 0) {
    token.hp += hp_gain;
  }
  const int bonus_gain =
      ProficiencyBonus(to_level) - ProficiencyBonus(from_level);
  if (bonus_gain > 0) {
    // В режиме характеристик бонус атаки считается из модификатора и
    // мастерства (AttackBonusFor), поэтому ручное поле не растёт: там живёт
    // только магический бонус оружия. Без режима — прежний ручной путь.
    if (!token.ability_mode) {
      token.attack_bonus = std::clamp(token.attack_bonus + bonus_gain,
                                      -kMaxSheetBonus, kMaxSheetBonus);
      token.save_bonus = std::clamp(token.save_bonus + bonus_gain,
                                    -kMaxSheetBonus, kMaxSheetBonus);
    }
  }
}
