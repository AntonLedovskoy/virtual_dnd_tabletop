#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/equipment_types.h"
#include "core/token.h"

namespace dnd {

// Оружие и доспехи из контента (этап 10.2). Токен получает копию профиля:
// снимок и протокол не зависят от версии ассета, а `id` остаётся только в
// библиотеке.

struct WeaponTemplate {
  // Стабильный ключ записи контента, в снимок не попадает.
  std::string id;
  AttackProfile profile;
  std::string notes;
};

struct ArmorTemplate {
  std::string id;
  ArmorProfile profile;
  std::string notes;
};

// Встроенный набор — по одному предмету на каждое свойство; SRD-таблицы
// придут отдельным файлом с атрибуцией.
[[nodiscard]] auto DefaultWeapons() -> const std::vector<WeaponTemplate>&;
[[nodiscard]] auto DefaultArmors() -> const std::vector<ArmorTemplate>&;

[[nodiscard]] auto ParseWeaponAbility(std::string_view text)
    -> std::optional<WeaponAbility>;
[[nodiscard]] auto WeaponAbilityName(WeaponAbility ability) -> std::string_view;
[[nodiscard]] auto ParseWeaponProperty(std::string_view text)
    -> std::optional<WeaponProperty>;
// Список свойств через запятую: «reach, two_handed».
[[nodiscard]] auto ParseWeaponProperties(std::string_view text,
                                         WeaponProperties& properties) -> bool;
[[nodiscard]] auto FormatWeaponProperties(WeaponProperties properties)
    -> std::string;

// Выбранный профиль атаки или nullptr: пустой список — ручной режим 10.1,
// в режиме характеристик без оружия — безоружный удар (1 + мод Силы,
// дробящий, 1 клетка).
[[nodiscard]] auto ActiveAttackProfile(const Token& token)
    -> const AttackProfile*;

// Ближний бой под водой (2024): помеха любым оружием, кроме кинжала, копья,
// короткого меча, дротика и трезубца. Сверка по имени профиля: в токене
// живёт копия, а не id.
[[nodiscard]] auto IsUnderwaterMeleeWeapon(std::string_view name) -> bool;

// Безоружный удар как профиль; используется, когда оружия нет.
[[nodiscard]] auto UnarmedAttackProfile() -> const AttackProfile&;

// Эффективный КД: при auto_ac — из доспеха и щита, иначе ручное поле `ac`.
[[nodiscard]] auto EffectiveArmorClass(const Token& token) -> int;
// Источник КД для карточки: «доспех», «доспех + щит», «вручную».
[[nodiscard]] auto ArmorClassSource(const Token& token) -> std::string_view;

// Лёгкий/средний/тяжёлый доспех и щит.
[[nodiscard]] auto ArmorIsHeavy(const ArmorProfile& armor) -> bool;
// Тяжёлый доспех без нужной Силы снижает скорость на одну клетку.
[[nodiscard]] auto ArmorSpeedPenaltyCells(const Token& token) -> int;
// Помеха Скрытности от доспеха (2024).
[[nodiscard]] auto ArmorStealthDisadvantage(const Token& token) -> bool;

// Вес снаряжения: доспех, щит, оружие и инвентарь. Перегруз — сверх
// 15 × Сила фунтов; правило снижения скорости — вариант, по умолчанию
// только предупреждение и пометка.
[[nodiscard]] auto CarriedWeightPounds(const Token& token) -> int;
[[nodiscard]] auto IsEncumbered(const Token& token) -> bool;

// Копирует предмет из библиотеки в токен: один путь для сервера и редактора.
auto ApplyWeaponTemplate(Token& token, const WeaponTemplate& weapon) -> void;
auto ApplyArmorTemplate(Token& token, const ArmorTemplate& armor) -> void;

// Строк каталога в окне страницы «Снаряжение»: списки длиннее панели и
// листаются стрелками и колесом.
inline constexpr std::size_t kEquipmentVisibleRows = 12;

// Уже взято ли это оружие или надет ли доспех/щит: сверка по имени профиля,
// потому что в токене живёт копия, а не id.
[[nodiscard]] auto HasWeaponEquipped(const Token& token,
                                     const WeaponTemplate& weapon) -> bool;
[[nodiscard]] auto HasArmorEquipped(const Token& token,
                                    const ArmorTemplate& armor) -> bool;

}  // namespace dnd
