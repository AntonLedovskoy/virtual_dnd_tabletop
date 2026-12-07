#include "core/equipment_catalog.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <utility>

#include "core/dice.h"

namespace dnd {
namespace {

auto ParseInt(std::string_view text, int& value) -> bool {
  if (text.empty()) {
    return false;
  }
  int parsed = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return false;
  }
  value = parsed;
  return true;
}

auto ErrorAt(const ContentSection& section, int line, std::string_view message)
    -> std::string {
  return "строка " + std::to_string(line) + ": «" + section.id +
         "»: " + std::string(message);
}

auto Require(const ContentSection& section, std::string_view key,
             std::string& error) -> const ContentEntry* {
  const ContentEntry* entry = section.Find(key);
  if (entry == nullptr) {
    error =
        ErrorAt(section, section.line, "нет поля «" + std::string(key) + "»");
  }
  return entry;
}

auto ReadInt(const ContentSection& section, std::string_view key, int& value,
             int minimum, int maximum, std::string& error) -> bool {
  const ContentEntry* entry = Require(section, key, error);
  if (entry == nullptr) {
    return false;
  }
  if (!ParseInt(entry->value, value) || value < minimum || value > maximum) {
    error =
        ErrorAt(section, entry->line,
                "поле «" + std::string(key) + "»: нужно целое " +
                    std::to_string(minimum) + ".." + std::to_string(maximum));
    return false;
  }
  return true;
}

auto ReadOptionalInt(const ContentSection& section, std::string_view key,
                     int& value, int minimum, int maximum, std::string& error)
    -> bool {
  const ContentEntry* entry = section.Find(key);
  if (entry == nullptr) {
    return true;
  }
  if (!ParseInt(entry->value, value) || value < minimum || value > maximum) {
    error =
        ErrorAt(section, entry->line,
                "поле «" + std::string(key) + "»: нужно целое " +
                    std::to_string(minimum) + ".." + std::to_string(maximum));
    return false;
  }
  return true;
}

auto ReadFlag(const ContentSection& section, std::string_view key, bool& value,
              std::string& error) -> bool {
  const ContentEntry* entry = section.Find(key);
  if (entry == nullptr) {
    return true;
  }
  const std::string_view text = entry->value;
  if (text == "да" || text == "1" || text == "yes" || text == "true" ||
      text == "on") {
    value = true;
    return true;
  }
  if (text == "нет" || text == "0" || text == "no" || text == "false" ||
      text == "off") {
    value = false;
    return true;
  }
  error = ErrorAt(section, entry->line,
                  "поле «" + std::string(key) + "»: нужно да или нет");
  return false;
}

auto ParseWeapon(const ContentSection& section)
    -> std::pair<std::optional<WeaponTemplate>, std::string> {
  std::string error;
  WeaponTemplate weapon{.id = section.id};
  AttackProfile& profile = weapon.profile;
  const ContentEntry* name = Require(section, "name", error);
  if (name == nullptr) {
    return {std::nullopt, std::move(error)};
  }
  if (name->value.empty()) {
    return {std::nullopt, ErrorAt(section, name->line, "пустое имя")};
  }
  profile.name = name->value;

  const ContentEntry* damage = Require(section, "damage", error);
  if (damage == nullptr) {
    return {std::nullopt, std::move(error)};
  }
  DiceExpression expression;
  if (damage->value.size() > kMaxWeaponDamageLength ||
      !ParseDiceExpression(damage->value, expression)) {
    return {std::nullopt, ErrorAt(section, damage->line,
                                  "поле «damage»: некорректный урон «" +
                                      damage->value + "»")};
  }
  profile.damage = damage->value;

  const ContentEntry* type = Require(section, "type", error);
  if (type == nullptr) {
    return {std::nullopt, std::move(error)};
  }
  const std::optional<DamageType> parsed_type = ParseDamageType(type->value);
  if (!parsed_type.has_value() || *parsed_type == DamageType::kNone) {
    return {std::nullopt, ErrorAt(section, type->line,
                                  "поле «type»: неизвестный тип урона «" +
                                      type->value + "»")};
  }
  profile.damage_type = *parsed_type;

  const ContentEntry* ability = Require(section, "ability", error);
  if (ability == nullptr) {
    return {std::nullopt, std::move(error)};
  }
  const std::optional<WeaponAbility> parsed_ability =
      ParseWeaponAbility(ability->value);
  if (!parsed_ability.has_value()) {
    return {std::nullopt,
            ErrorAt(section, ability->line,
                    "поле «ability»: нужно str, dex или finesse")};
  }
  profile.ability = *parsed_ability;

  if (const ContentEntry* properties = section.Find("properties");
      properties != nullptr) {
    if (!ParseWeaponProperties(properties->value, profile.properties)) {
      return {std::nullopt,
              ErrorAt(section, properties->line,
                      "поле «properties»: неизвестное свойство «" +
                          properties->value + "»")};
    }
  }

  if (!ReadOptionalInt(section, "reach_cells", profile.reach_cells, 1,
                       kMaxWeaponReachCells, error) ||
      !ReadOptionalInt(section, "range_normal_cells",
                       profile.normal_range_cells, 0, kMaxWeaponRangeCells,
                       error) ||
      !ReadOptionalInt(section, "range_long_cells", profile.long_range_cells, 0,
                       kMaxWeaponRangeCells, error) ||
      !ReadOptionalInt(section, "weight_lb", profile.weight_lb, 0,
                       kMaxItemWeightLb, error)) {
    return {std::nullopt, std::move(error)};
  }
  if (HasWeaponProperty(profile, WeaponProperty::kReach)) {
    profile.reach_cells = std::max(profile.reach_cells, 2);
  }
  if ((profile.normal_range_cells == 0) != (profile.long_range_cells == 0) ||
      (profile.normal_range_cells > 0 &&
       (profile.long_range_cells < profile.normal_range_cells))) {
    return {std::nullopt,
            ErrorAt(section, section.line,
                    "дистанции: нужны обе и длинная не меньше обычной")};
  }
  if (const ContentEntry* notes = section.Find("notes"); notes != nullptr) {
    weapon.notes = notes->value;
  }
  return {std::move(weapon), {}};
}

auto ParseArmor(const ContentSection& section)
    -> std::pair<std::optional<ArmorTemplate>, std::string> {
  std::string error;
  ArmorTemplate armor{.id = section.id};
  ArmorProfile& profile = armor.profile;
  const ContentEntry* name = Require(section, "name", error);
  if (name == nullptr) {
    return {std::nullopt, std::move(error)};
  }
  if (name->value.empty()) {
    return {std::nullopt, ErrorAt(section, name->line, "пустое имя")};
  }
  profile.name = name->value;

  if (!ReadInt(section, "ac_base", profile.ac_base, 1, kMaxArmorAcBase,
               error) ||
      !ReadFlag(section, "stealth_disadvantage", profile.stealth_disadvantage,
                error) ||
      !ReadFlag(section, "shield", profile.shield, error) ||
      !ReadOptionalInt(section, "strength_req", profile.strength_req, 0,
                       kMaxArmorStrengthReq, error) ||
      !ReadOptionalInt(section, "weight_lb", profile.weight_lb, 0,
                       kMaxItemWeightLb, error)) {
    return {std::nullopt, std::move(error)};
  }
  if (const ContentEntry* dex_cap = section.Find("dex_cap");
      dex_cap != nullptr) {
    if (!ParseInt(dex_cap->value, profile.dex_cap) || profile.dex_cap < 0 ||
        profile.dex_cap > kMaxArmorDexCap) {
      return {std::nullopt, ErrorAt(section, dex_cap->line,
                                    "поле «dex_cap»: нужно целое 0.." +
                                        std::to_string(kMaxArmorDexCap))};
    }
  } else {
    profile.dex_cap = -1;
  }
  if (profile.shield) {
    // Щит не доспех: он не ограничивает Ловкость и не требует Силы.
    profile.dex_cap = -1;
    profile.strength_req = 0;
  }
  if (const ContentEntry* notes = section.Find("notes"); notes != nullptr) {
    armor.notes = notes->value;
  }
  return {std::move(armor), {}};
}

}  // namespace

auto EquipmentContentSchemas() -> std::span<const ContentSchema> {
  static constexpr std::array<std::string_view, 12> weapon_keys{
      "name",
      "damage",
      "type",
      "ability",
      "properties",
      "reach_cells",
      "range_normal_cells",
      "range_long_cells",
      "weight_lb",
      "notes",
      // Зарезервировано под будущие поля оружия, чтобы файл не менял схему
      // дважды: срок действия и особые свойства.
      "special",
      "source",
  };
  static constexpr std::array<std::string_view, 8> armor_keys{
      "name",   "ac_base",   "dex_cap", "strength_req", "stealth_disadvantage",
      "shield", "weight_lb", "notes",
  };
  static constexpr std::array<ContentSchema, 2> schemas{
      ContentSchema{.type = "weapon", .keys = weapon_keys},
      ContentSchema{.type = "armor", .keys = armor_keys},
  };
  return schemas;
}

auto ParseEquipmentCatalog(const ContentFile& file, std::string& error)
    -> std::optional<EquipmentCatalog> {
  error.clear();
  EquipmentCatalog catalog;
  for (const ContentSection& section : file.sections) {
    if (section.type == "weapon") {
      auto [weapon, weapon_error] = ParseWeapon(section);
      if (!weapon.has_value()) {
        error = std::move(weapon_error);
        return std::nullopt;
      }
      const bool duplicate = std::ranges::any_of(
          catalog.weapons, [&weapon](const WeaponTemplate& other) -> bool {
            return other.id == weapon->id;
          });
      if (duplicate) {
        error =
            ErrorAt(section, section.line, "повтор id «" + section.id + "»");
        return std::nullopt;
      }
      catalog.weapons.push_back(std::move(*weapon));
      continue;
    }
    if (section.type == "armor") {
      auto [armor, armor_error] = ParseArmor(section);
      if (!armor.has_value()) {
        error = std::move(armor_error);
        return std::nullopt;
      }
      const bool duplicate = std::ranges::any_of(
          catalog.armors, [&armor](const ArmorTemplate& other) -> bool {
            return other.id == armor->id;
          });
      if (duplicate) {
        error =
            ErrorAt(section, section.line, "повтор id «" + section.id + "»");
        return std::nullopt;
      }
      catalog.armors.push_back(std::move(*armor));
      continue;
    }
    error = "строка " + std::to_string(section.line) + ": неизвестный тип «" +
            section.type + "»";
    return std::nullopt;
  }
  return catalog;
}

auto ParseEquipmentContent(std::string_view text, std::string& error)
    -> std::optional<EquipmentCatalog> {
  ContentFile file;
  if (!ParseContent(text, EquipmentContentSchemas(), file, error)) {
    return std::nullopt;
  }
  return ParseEquipmentCatalog(file, error);
}

}  // namespace dnd
