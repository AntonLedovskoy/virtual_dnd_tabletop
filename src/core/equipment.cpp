#include "core/equipment.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <iterator>
#include <string>
#include <utility>

#include "core/abilities.h"
#include "core/class_rules.h"
#include "core/player_name.h"

namespace dnd {
namespace {

auto Trim(std::string_view text) -> std::string_view {
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.front())) != 0) {
    text.remove_prefix(1);
  }
  while (!text.empty() &&
         std::isspace(static_cast<unsigned char>(text.back())) != 0) {
    text.remove_suffix(1);
  }
  return text;
}

auto AppendWeight(int& total, const ItemEntry& item) -> void {
  total += std::max(0, item.weight_lb) * std::max(0, item.quantity);
}

}  // namespace

auto DefaultWeapons() -> const std::vector<WeaponTemplate>& {
  // NOLINTNEXTLINE(readability-identifier-naming)
  static const std::vector<WeaponTemplate> kWeapons{
      WeaponTemplate{
          .id = "club",
          .profile =
              AttackProfile{
                  .name = "Дубина",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d4",
                  .damage_type = DamageType::kBludgeoning,
                  .reach_cells = 1,
                  .properties =
                      static_cast<WeaponProperties>(WeaponProperty::kLight),
                  .weight_lb = 2,
              },
          .notes = "Простое оружие ближнего боя",
      },
      WeaponTemplate{
          .id = "dagger",
          .profile =
              AttackProfile{
                  .name = "Кинжал",
                  .ability = WeaponAbility::kFinesse,
                  .damage = "1d4",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 4,
                  .long_range_cells = 12,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kLight | WeaponProperty::kThrown),
                  .weight_lb = 1,
              },
          .notes = "Метательное оружие: 20/60 футов",
      },
      WeaponTemplate{
          .id = "longsword",
          .profile =
              AttackProfile{
                  .name = "Длинный меч",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d8",
                  .damage_type = DamageType::kSlashing,
                  .reach_cells = 1,
                  .properties =
                      static_cast<WeaponProperties>(WeaponProperty::kVersatile),
                  .weight_lb = 3,
              },
          .notes = "Двумя руками: 1d10",
      },
      WeaponTemplate{
          .id = "rapier",
          .profile =
              AttackProfile{
                  .name = "Рапира",
                  .ability = WeaponAbility::kFinesse,
                  .damage = "1d8",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .weight_lb = 2,
              },
          .notes = "Фехтовальное оружие",
      },
      WeaponTemplate{
          .id = "glaive",
          .profile =
              AttackProfile{
                  .name = "Глефа",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d10",
                  .damage_type = DamageType::kSlashing,
                  .reach_cells = 2,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kReach | WeaponProperty::kTwoHanded |
                      WeaponProperty::kHeavy),
                  .weight_lb = 6,
              },
          .notes = "Досягаемость 10 футов, двуручное, тяжёлое",
      },
      WeaponTemplate{
          .id = "shortbow",
          .profile =
              AttackProfile{
                  .name = "Короткий лук",
                  .ability = WeaponAbility::kDexterity,
                  .damage = "1d6",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 16,
                  .long_range_cells = 64,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kTwoHanded | WeaponProperty::kAmmunition),
                  .weight_lb = 2,
              },
          .notes = "80/320 футов, боеприпасы",
      },
      WeaponTemplate{
          .id = "light-crossbow",
          .profile =
              AttackProfile{
                  .name = "Лёгкий арбалет",
                  .ability = WeaponAbility::kDexterity,
                  .damage = "1d8",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 16,
                  .long_range_cells = 64,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kTwoHanded | WeaponProperty::kAmmunition |
                      WeaponProperty::kLoading),
                  .weight_lb = 5,
              },
          .notes = "80/320 футов, перезарядка",
      },
      WeaponTemplate{
          .id = "javelin",
          .profile =
              AttackProfile{
                  .name = "Метательное копьё",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d6",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 6,
                  .long_range_cells = 24,
                  .properties =
                      static_cast<WeaponProperties>(WeaponProperty::kThrown),
                  .weight_lb = 2,
              },
          .notes = "30/120 футов",
      },
      WeaponTemplate{
          .id = "shortsword",
          .profile =
              AttackProfile{
                  .name = "Короткий меч",
                  .ability = WeaponAbility::kFinesse,
                  .damage = "1d6",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kLight | WeaponProperty::kVersatile),
                  .weight_lb = 2,
              },
          .notes = "Фехтовальное, лёгкое",
      },
      WeaponTemplate{
          .id = "spear",
          .profile =
              AttackProfile{
                  .name = "Копьё",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d6",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 4,
                  .long_range_cells = 12,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kThrown | WeaponProperty::kVersatile),
                  .weight_lb = 3,
              },
          .notes = "Метательное, универсальное: 20/60 футов",
      },
      WeaponTemplate{
          .id = "trident",
          .profile =
              AttackProfile{
                  .name = "Трезубец",
                  .ability = WeaponAbility::kStrength,
                  .damage = "1d8",
                  .damage_type = DamageType::kPiercing,
                  .reach_cells = 1,
                  .normal_range_cells = 4,
                  .long_range_cells = 12,
                  .properties = static_cast<WeaponProperties>(
                      WeaponProperty::kThrown | WeaponProperty::kVersatile),
                  .weight_lb = 4,
              },
          .notes = "Метательное, универсальное: 20/60 футов",
      },
  };
  return kWeapons;
}

auto DefaultArmors() -> const std::vector<ArmorTemplate>& {
  // NOLINTNEXTLINE(readability-identifier-naming)
  static const std::vector<ArmorTemplate> kArmors{
      ArmorTemplate{
          .id = "leather",
          .profile =
              ArmorProfile{
                  .name = "Кожаный доспех",
                  .ac_base = 11,
                  .dex_cap = -1,
                  .weight_lb = 10,
              },
      },
      ArmorTemplate{
          .id = "studded-leather",
          .profile =
              ArmorProfile{
                  .name = "Проклёпанный кожаный",
                  .ac_base = 12,
                  .dex_cap = -1,
                  .weight_lb = 13,
              },
      },
      ArmorTemplate{
          .id = "chain-shirt",
          .profile =
              ArmorProfile{
                  .name = "Кольчужная рубаха",
                  .ac_base = 13,
                  .dex_cap = 2,
                  .weight_lb = 20,
              },
      },
      ArmorTemplate{
          .id = "scale-mail",
          .profile =
              ArmorProfile{
                  .name = "Чешуйчатый доспех",
                  .ac_base = 14,
                  .dex_cap = 2,
                  .stealth_disadvantage = true,
                  .weight_lb = 45,
              },
      },
      ArmorTemplate{
          .id = "chain-mail",
          .profile =
              ArmorProfile{
                  .name = "Кольчуга",
                  .ac_base = 16,
                  .dex_cap = 0,
                  .strength_req = 13,
                  .stealth_disadvantage = true,
                  .weight_lb = 55,
              },
      },
      ArmorTemplate{
          .id = "plate",
          .profile =
              ArmorProfile{
                  .name = "Латы",
                  .ac_base = 18,
                  .dex_cap = 0,
                  .strength_req = 15,
                  .stealth_disadvantage = true,
                  .weight_lb = 65,
              },
      },
      ArmorTemplate{
          .id = "shield",
          .profile =
              ArmorProfile{
                  .name = "Щит",
                  .ac_base = 2,
                  .dex_cap = -1,
                  .shield = true,
                  .weight_lb = 6,
              },
      },
  };
  return kArmors;
}

auto ParseWeaponAbility(std::string_view text) -> std::optional<WeaponAbility> {
  const std::string_view trimmed = Trim(text);
  std::string key;
  key.reserve(trimmed.size());
  for (const char value : trimmed) {
    key.push_back(
        static_cast<char>(std::tolower(static_cast<unsigned char>(value))));
  }
  if (key == "str" || key == "strength" || key == "сил" || key == "сила") {
    return WeaponAbility::kStrength;
  }
  if (key == "dex" || key == "dexterity" || key == "лов" || key == "ловкость") {
    return WeaponAbility::kDexterity;
  }
  if (key == "finesse" || key == "фин" || key == "фехт") {
    return WeaponAbility::kFinesse;
  }
  return std::nullopt;
}

auto WeaponAbilityName(WeaponAbility ability) -> std::string_view {
  switch (ability) {
    case WeaponAbility::kStrength:
      return "Сила";
    case WeaponAbility::kDexterity:
      return "Ловкость";
    case WeaponAbility::kFinesse:
      return "Фехтовальное";
  }
  return "Сила";
}

auto ParseWeaponProperty(std::string_view text)
    -> std::optional<WeaponProperty> {
  const std::string_view trimmed = Trim(text);
  if (trimmed == "reach" || trimmed == "досягаемость") {
    return WeaponProperty::kReach;
  }
  if (trimmed == "two_handed" || trimmed == "two-handed" ||
      trimmed == "двуручное") {
    return WeaponProperty::kTwoHanded;
  }
  if (trimmed == "light" || trimmed == "лёгкое" || trimmed == "легкое") {
    return WeaponProperty::kLight;
  }
  if (trimmed == "heavy" || trimmed == "тяжёлое" || trimmed == "тяжелое") {
    return WeaponProperty::kHeavy;
  }
  if (trimmed == "thrown" || trimmed == "метательное") {
    return WeaponProperty::kThrown;
  }
  if (trimmed == "ammunition" || trimmed == "боеприпасы") {
    return WeaponProperty::kAmmunition;
  }
  if (trimmed == "loading" || trimmed == "перезарядка") {
    return WeaponProperty::kLoading;
  }
  if (trimmed == "versatile" || trimmed == "универсальное") {
    return WeaponProperty::kVersatile;
  }
  return std::nullopt;
}

auto ParseWeaponProperties(std::string_view text, WeaponProperties& properties)
    -> bool {
  properties = 0;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t comma = text.find(',', start);
    const std::string_view part = text.substr(
        start, comma == std::string_view::npos ? std::string_view::npos
                                               : comma - start);
    const std::string_view trimmed = Trim(part);
    if (!trimmed.empty()) {
      const std::optional<WeaponProperty> property =
          ParseWeaponProperty(trimmed);
      if (!property.has_value()) {
        return false;
      }
      properties |= static_cast<WeaponProperties>(*property);
    }
    if (comma == std::string_view::npos) {
      return true;
    }
    start = comma + 1;
  }
  return true;
}

auto FormatWeaponProperties(WeaponProperties properties) -> std::string {
  std::string text;
  const auto add = [&text](std::string_view name) -> void {
    if (!text.empty()) {
      text += ", ";
    }
    text += name;
  };
  if ((properties & static_cast<WeaponProperties>(WeaponProperty::kReach)) !=
      0) {
    add("досягаемость");
  }
  if ((properties &
       static_cast<WeaponProperties>(WeaponProperty::kTwoHanded)) != 0) {
    add("двуручное");
  }
  if ((properties & static_cast<WeaponProperties>(WeaponProperty::kLight)) !=
      0) {
    add("лёгкое");
  }
  if ((properties & static_cast<WeaponProperties>(WeaponProperty::kHeavy)) !=
      0) {
    add("тяжёлое");
  }
  if ((properties & static_cast<WeaponProperties>(WeaponProperty::kThrown)) !=
      0) {
    add("метательное");
  }
  if ((properties &
       static_cast<WeaponProperties>(WeaponProperty::kAmmunition)) != 0) {
    add("боеприпасы");
  }
  if ((properties & static_cast<WeaponProperties>(WeaponProperty::kLoading)) !=
      0) {
    add("перезарядка");
  }
  if ((properties &
       static_cast<WeaponProperties>(WeaponProperty::kVersatile)) != 0) {
    add("универсальное");
  }
  return text;
}

auto UnarmedAttackProfile() -> const AttackProfile& {
  // NOLINTNEXTLINE(readability-identifier-naming)
  static const AttackProfile kUnarmed{
      .name = "Безоружный удар",
      .ability = WeaponAbility::kStrength,
      .damage = "1",
      .damage_type = DamageType::kBludgeoning,
      .reach_cells = 1,
  };
  return kUnarmed;
}

auto ActiveAttackProfile(const Token& token) -> const AttackProfile* {
  if (!token.attacks.empty()) {
    const int index = std::clamp(token.attack_index, 0,
                                 static_cast<int>(token.attacks.size()) - 1);
    return &token.attacks[static_cast<std::size_t>(index)];
  }
  if (token.ability_mode) {
    return &UnarmedAttackProfile();
  }
  return nullptr;
}

auto IsUnderwaterMeleeWeapon(std::string_view name) -> bool {
  const std::string key = PlayerNameKey(name);
  // Русские имена из контента и английские ключи — обе стороны.
  static constexpr std::array<std::string_view, 14> allowed = {
      "кинжал",
      "копьё",
      "копье",
      "метательное копьё",
      "метательное копье",
      "дротик",
      "короткий меч",
      "трезубец",
      "dagger",
      "spear",
      "javelin",
      "shortsword",
      "short sword",
      "trident",
  };
  return std::ranges::any_of(
      allowed, [&key](std::string_view item) -> bool { return item == key; });
}

auto ArmorIsHeavy(const ArmorProfile& armor) -> bool {
  return !armor.shield && armor.dex_cap == 0;
}

auto EffectiveArmorClass(const Token& token) -> int {
  if (!token.auto_ac) {
    return token.ac;
  }
  const int dex_modifier = AbilityModifier(token.abilities.dexterity);
  int ac = 10 + dex_modifier;
  if (!token.armor.name.empty() && !token.armor.shield) {
    int dex_part = dex_modifier;
    if (token.armor.dex_cap >= 0) {
      dex_part = std::min(dex_part, token.armor.dex_cap);
    }
    ac = token.armor.ac_base + dex_part;
  } else if (const auto ability = UnarmoredAbility(token)) {
    ac += std::max(0, AbilityModifier(AbilityScore(token.abilities, *ability)));
  }
  if (token.shield) {
    ac += 2;
  }
  return ac;
}

auto ArmorClassSource(const Token& token) -> std::string_view {
  if (!token.auto_ac) {
    return "вручную";
  }
  if (!token.armor.name.empty() && token.shield) {
    return "доспех и щит";
  }
  if (!token.armor.name.empty()) {
    return "доспех";
  }
  if (token.shield) {
    return "щит";
  }
  return "без доспеха";
}

auto ArmorSpeedPenaltyCells(const Token& token) -> int {
  if (!token.auto_ac || token.armor.name.empty() ||
      !ArmorIsHeavy(token.armor)) {
    return 0;
  }
  if (token.abilities.strength >= token.armor.strength_req) {
    return 0;
  }
  return 1;
}

auto ArmorStealthDisadvantage(const Token& token) -> bool {
  return token.auto_ac && !token.armor.name.empty() &&
         token.armor.stealth_disadvantage;
}

auto CarriedWeightPounds(const Token& token) -> int {
  int total = 0;
  if (!token.armor.name.empty()) {
    total += std::max(0, token.armor.weight_lb);
  }
  if (token.shield) {
    total += kShieldWeightLb;
  }
  for (const AttackProfile& attack : token.attacks) {
    total += std::max(0, attack.weight_lb);
  }
  for (const ItemEntry& item : token.items) {
    AppendWeight(total, item);
  }
  return total;
}

auto IsEncumbered(const Token& token) -> bool {
  return CarriedWeightPounds(token) > CarryCapacityPounds(token);
}

auto ApplyWeaponTemplate(Token& token, const WeaponTemplate& weapon) -> void {
  // Как и команда /equip: повторный выбор того же предмета только переключает
  // профиль, новый добавляется в руки (не больше kMaxAttackProfiles).
  const auto existing = std::ranges::find_if(
      token.attacks, [&weapon](const AttackProfile& other) -> bool {
        return other.name == weapon.profile.name;
      });
  if (existing != token.attacks.end()) {
    token.attack_index =
        static_cast<int>(std::distance(token.attacks.begin(), existing));
    return;
  }
  if (std::cmp_greater_equal(token.attacks.size(), kMaxAttackProfiles)) {
    return;
  }
  token.attacks.push_back(weapon.profile);
  token.attack_index = static_cast<int>(token.attacks.size()) - 1;
}

auto ApplyArmorTemplate(Token& token, const ArmorTemplate& armor) -> void {
  if (armor.profile.shield) {
    token.shield = true;
    token.auto_ac = true;
    return;
  }
  token.armor = armor.profile;
  token.auto_ac = true;
}

auto HasWeaponEquipped(const Token& token, const WeaponTemplate& weapon)
    -> bool {
  return std::ranges::any_of(token.attacks,
                             [&weapon](const AttackProfile& attack) -> bool {
                               return attack.name == weapon.profile.name;
                             });
}

auto HasArmorEquipped(const Token& token, const ArmorTemplate& armor) -> bool {
  if (armor.profile.shield) {
    return token.shield;
  }
  return !token.armor.name.empty() && token.armor.name == armor.profile.name;
}

}  // namespace dnd
