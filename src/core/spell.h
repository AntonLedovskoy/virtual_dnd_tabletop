#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/ability.h"
#include "core/damage.h"
#include "core/light.h"

namespace dnd {

// Школа заклинания (SRD 5.2.1). Хранится в профиле токена и в контенте.
enum class SpellSchool : std::uint8_t {
  kAbjuration = 0,
  kConjuration = 1,
  kDivination = 2,
  kEnchantment = 3,
  kEvocation = 4,
  kIllusion = 5,
  kNecromancy = 6,
  kTransmutation = 7,
};
inline constexpr int kSpellSchoolCount = 8;

// Время сотворения (2024): действие, бонусное действие, реакция, минута.
// Реакция не моделируется отдельно — упрощение: каст по команде, проверка
// экономики хода у сервера (детали в AGENTS.md).
enum class CastTimeKind : std::uint8_t {
  kAction = 0,
  kBonusAction = 1,
  kReaction = 2,
  kMinute = 3,
};
inline constexpr int kCastTimeCount = 4;

// Вид площади заклинания; kNone — точечное (на существо или клетку). При
// сотворении площадь превращается в AoeTemplate (core/aoe) той же формы.
enum class SpellAreaKind : std::uint8_t {
  kNone = 0,
  kCircle = 1,
  kCone = 2,
  kLine = 3,
};
inline constexpr int kSpellAreaCount = 4;

inline constexpr int kMaxSpellLevel = 9;  // 0 — заговор, 1..9 — ячейки.
inline constexpr int kMaxSpellsPerToken =
    64;  // сколько копий профилей держит токен.
inline constexpr int kMaxSpellSlots = 9;  // индексы 0..8 — ячейки уровня 1..9.
inline constexpr int kMaxActiveEffects = 64;

// Пороги уровня заклинателя, на которых заговор добавляет одну кость урона
// (2024: 5/11/17). «1d10» на 5-м уровне становится 2d10, на 11-м — 3d10.
inline constexpr int kCantripScaleFirstLevel = 5;
inline constexpr int kCantripScaleSecondLevel = 11;
inline constexpr int kCantripScaleThirdLevel = 17;

// Лимиты строк контента/снимка/протокола (по образцу kMaxTokenName/kMaxNotes).
inline constexpr std::size_t kMaxSpellIdBytes = 64;
inline constexpr std::size_t kMaxSpellNameBytes = 64;
inline constexpr std::size_t kMaxSpellDamageLength = 64;
inline constexpr std::size_t kMaxSpellNotesLength = 512;
inline constexpr std::size_t kMaxSpellClassesLength = 128;
inline constexpr std::size_t kMaxSpellDescriptionLength = 512;

[[nodiscard]] constexpr auto IsValidSpellLevel(int level) -> bool {
  return level >= 0 && level <= kMaxSpellLevel;
}
[[nodiscard]] constexpr auto IsValidSpellSchool(std::uint8_t school) -> bool {
  return school < kSpellSchoolCount;
}
[[nodiscard]] constexpr auto IsValidCastTime(std::uint8_t cast_time) -> bool {
  return cast_time < kCastTimeCount;
}
[[nodiscard]] constexpr auto IsValidSpellArea(std::uint8_t area) -> bool {
  return area < kSpellAreaCount;
}

// Копия профиля заклинания в токене: снимок и протокол не зависят от версии
// ассета, `id` остаётся только в библиотеке (как у оружия и доспеха в 10.2).
// attack_roll — d20 против КД цели; иначе спасбросок цели по save_ability
// против SpellSaveDc заклинателя (урон без атаки/спаса — всегда попадает).
struct SpellProfile {
  std::string name;
  int level = 0;  // 0 — заговор, 1..9 — уровень заклинания.
  SpellSchool school = SpellSchool::kEvocation;
  CastTimeKind cast_time = CastTimeKind::kAction;
  // Дистанция в клетках; 0 — только на самого заклинателя.
  int range_cells = 0;
  SpellAreaKind area = SpellAreaKind::kNone;
  int area_size_cells = 0;   // радиус круга/длина конуса или линии.
  int area_width_cells = 1;  // ширина линии.
  // База урона (пусто — урона нет: лечение, свет, концентрация без урона).
  std::string damage;
  // Усиление при касте ячейкой выше уровня заклинания: damage_1..damage_9 из
  // контента (индекс уровня ячейки минус один). Пусто — усиления нет.
  std::array<std::string, kMaxSpellLevel> scaling;
  bool healing =
      false;  // урон или лечение (лечение — HealToken, не DamageToken).
  DamageType damage_type = DamageType::kNone;
  // Пусто-атака: d20+мастерство+мод характеристики колдовства против КД.
  bool attack_roll = false;
  // Характеристика спасброска цели; для атаки против КД не используется, но
  // хранится: контент всегда указывает её, а у спас-броска она обязательна.
  Ability save_ability = Ability::kIntelligence;
  int save_dc =
      0;  // КС из контента (проверяется при разборе); не используется.
  bool half_on_save = false;  // при успехе спасброска урон половинный.
  // «имя:сек,имя:сек» — состояния при попадании (0 — до снятия). Пусто — нет.
  std::string conditions;
  int duration_seconds =
      0;  // 0 — мгновенно; >0 — срок эффекта в игровых секундах.
  bool concentration = false;  // требует концентрации (одна на заклинателя).
  bool self_only = false;      // цель — только сам заклинатель.
  bool cantrip = false;        // заговор: ячейку не тратит, усиление по уровню.
  // Свет и затемнение клетки, которые эффект задаёт на сцене (ComputeLightField
  // и ObscurementAt читают ActiveEffect::light_override/obscurement; сюда
  // копируется из контента при добавлении в книгу — поле описания ассета).
  std::uint8_t light_override = 0;
  Obscurement effect_obscurement = Obscurement::kNone;
  std::string notes;
};

}  // namespace dnd