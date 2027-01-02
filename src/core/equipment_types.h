#pragma once

#include <cstdint>
#include <string>

#include "core/damage.h"

namespace dnd {

// Типы снаряжения, которые хранит токен. Отдельный заголовок, чтобы
// `core/token.h` не зависел от библиотеки и парсера контента.
inline constexpr int kMaxAttackProfiles = 8;
inline constexpr int kMaxInventoryItems = 64;
inline constexpr int kMaxItemNameBytes = 64;
inline constexpr int kMaxWeaponDamageLength = 64;

// Характеристика атаки: finesse — лучшая из Силы и Ловкости (2024).
enum class WeaponAbility : std::uint8_t {
  kStrength = 0,
  kDexterity = 1,
  kFinesse = 2,
};
inline constexpr int kWeaponAbilityCount = 3;

enum class WeaponProperty : std::uint8_t {
  kReach = 1U << 0U,
  kTwoHanded = 1U << 1U,
  kLight = 1U << 2U,
  kHeavy = 1U << 3U,
  kThrown = 1U << 4U,
  kAmmunition = 1U << 5U,
  kLoading = 1U << 6U,
  kVersatile = 1U << 7U,
};
using WeaponProperties = std::uint16_t;
inline constexpr WeaponProperties kAllWeaponProperties = 0x00FFU;

[[nodiscard]] constexpr auto operator|(WeaponProperty left,
                                       WeaponProperty right) -> WeaponProperty {
  return static_cast<WeaponProperty>(static_cast<WeaponProperties>(left) |
                                     static_cast<WeaponProperties>(right));
}

struct AttackProfile {
  std::string name;
  WeaponAbility ability = WeaponAbility::kStrength;
  // Кости урона без модификатора характеристики: «1d8».
  std::string damage;
  DamageType damage_type = DamageType::kNone;
  // Ближний бой: досягаемость в клетках (Reach — 2).
  int reach_cells = 1;
  // Дальнобойная атака: обычная и длинная дистанция в клетках; 0 — нет.
  int normal_range_cells = 0;
  int long_range_cells = 0;
  WeaponProperties properties = 0;
  int weight_lb = 0;
};

struct ArmorProfile {
  std::string name;
  int ac_base = 10;
  // -1 — без ограничения Ловкости (лёгкий), 0 — тяжёлый без Ловкости,
  // больше нуля — средний доспех с этим потолком.
  int dex_cap = -1;
  int strength_req = 0;
  bool stealth_disadvantage = false;
  bool shield = false;
  int weight_lb = 0;
};

// Запись инвентаря: обычные предметы (верёвка, факел).
struct ItemEntry {
  std::string name;
  int quantity = 1;
  int weight_lb = 0;
};

// Колчан, который выдаётся вместе с оружием со свойством Ammunition: без
// отдельного учёта стрел это просто счётчик, после боя половина возвращается.
inline constexpr int kDefaultAmmoCount = 20;
// Вес щита: отдельного профиля у слота нет, вес фиксирован каталогом.
inline constexpr int kShieldWeightLb = 6;

inline constexpr int kMaxWeaponReachCells = 10;
inline constexpr int kMaxWeaponRangeCells = 100;
inline constexpr int kMaxItemWeightLb = 1000;
inline constexpr int kMaxArmorAcBase = 40;
inline constexpr int kMaxArmorDexCap = 10;
inline constexpr int kMaxArmorStrengthReq = 30;

// Проверка копии профиля из файла или сети: без неё декодер пропустил бы
// отрицательную дистанцию или незнакомый тип урона.
[[nodiscard]] constexpr auto IsValidAttackProfile(const AttackProfile& profile)
    -> bool {
  return profile.name.size() <= kMaxItemNameBytes &&
         static_cast<std::uint8_t>(profile.ability) < kWeaponAbilityCount &&
         profile.damage.size() <= kMaxWeaponDamageLength &&
         static_cast<std::uint8_t>(profile.damage_type) < kDamageTypeCount &&
         profile.reach_cells >= 1 &&
         profile.reach_cells <= kMaxWeaponReachCells &&
         profile.normal_range_cells >= 0 &&
         profile.normal_range_cells <= kMaxWeaponRangeCells &&
         profile.long_range_cells >= profile.normal_range_cells &&
         profile.long_range_cells <= kMaxWeaponRangeCells &&
         (profile.properties & ~static_cast<unsigned>(kAllWeaponProperties)) ==
             0 &&
         profile.weight_lb >= 0 && profile.weight_lb <= kMaxItemWeightLb;
}

[[nodiscard]] constexpr auto IsValidArmorProfile(const ArmorProfile& profile)
    -> bool {
  return profile.name.size() <= kMaxItemNameBytes && profile.ac_base >= 0 &&
         profile.ac_base <= kMaxArmorAcBase && profile.dex_cap >= -1 &&
         profile.dex_cap <= kMaxArmorDexCap && profile.strength_req >= 0 &&
         profile.strength_req <= kMaxArmorStrengthReq &&
         profile.weight_lb >= 0 && profile.weight_lb <= kMaxItemWeightLb;
}

[[nodiscard]] constexpr auto HasWeaponProperty(const AttackProfile& profile,
                                               WeaponProperty property)
    -> bool {
  return (profile.properties & static_cast<WeaponProperties>(property)) != 0;
}

}  // namespace dnd
