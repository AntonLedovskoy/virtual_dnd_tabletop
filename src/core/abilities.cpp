#include "core/abilities.h"

#include <array>
#include <cctype>
#include <cmath>

#include "core/conditions.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/skills.h"

namespace dnd {
namespace {

struct AbilityInfo {
  Ability ability;
  const char* name;
  const char* short_name;
  const char* english;
  const char* english_short;
};

constexpr std::array<AbilityInfo, kAbilityCount> kAbilities{
    {
        {Ability::kStrength, "Сила", "СИЛ", "strength", "str"},
        {Ability::kDexterity, "Ловкость", "ЛОВ", "dexterity", "dex"},
        {Ability::kConstitution, "Телосложение", "ТЕЛ", "constitution", "con"},
        {Ability::kIntelligence, "Интеллект", "ИНТ", "intelligence", "int"},
        {Ability::kWisdom, "Мудрость", "МДР", "wisdom", "wis"},
        {Ability::kCharisma, "Харизма", "ХАР", "charisma", "cha"},
    },
};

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

}  // namespace

auto AbilityModifier(int score) -> int {
  return static_cast<int>(
      std::floor((static_cast<float>(score) - 10.0F) / 2.0F));
}

auto AbilityName(Ability ability) -> std::string_view {
  const auto index = static_cast<std::size_t>(ability);
  if (index >= kAbilities.size()) {
    return {};
  }
  return kAbilities[index].name;
}

auto AbilityShortName(Ability ability) -> std::string_view {
  const auto index = static_cast<std::size_t>(ability);
  if (index >= kAbilities.size()) {
    return {};
  }
  return kAbilities[index].short_name;
}

auto ParseAbility(std::string_view text) -> std::optional<Ability> {
  const std::string_view trimmed = Trim(text);
  if (trimmed.empty()) {
    return std::nullopt;
  }
  const std::string key = PlayerNameKey(trimmed);
  if (key.empty()) {
    return std::nullopt;
  }
  for (const AbilityInfo& info : kAbilities) {
    if (PlayerNameKey(info.name) == key ||
        PlayerNameKey(info.short_name) == key ||
        PlayerNameKey(info.english) == key ||
        PlayerNameKey(info.english_short) == key) {
      return info.ability;
    }
  }
  return std::nullopt;
}

auto IsSaveProficient(const Token& token, Ability ability) -> bool {
  return (token.save_proficiency & AbilitySaveBit(ability)) != 0;
}

auto AbilityCheckBase(const Token& token, Ability ability) -> int {
  if (!token.ability_mode) {
    return token.skill_bonus;
  }
  return AbilityModifier(AbilityScore(token.abilities, ability));
}

auto SaveBonus(const Token& token, Ability ability) -> int {
  int bonus = token.save_bonus;
  if (token.ability_mode) {
    bonus = AbilityModifier(AbilityScore(token.abilities, ability));
    if (IsSaveProficient(token, ability)) {
      bonus += ProficiencyBonus(LevelForXp(token.xp));
    }
  }
  return bonus - ExhaustionPenalty(token);
}

auto EffectiveConModifier(const Token& token) -> int {
  if (!token.ability_mode) {
    return token.con_modifier;
  }
  return AbilityModifier(AbilityScore(token.abilities, Ability::kConstitution));
}

auto InitiativeBonus(const Token& token) -> int {
  // Инициатива — проверка Ловкости, истощение действует и на неё.
  const int base =
      token.ability_mode
          ? AbilityModifier(AbilityScore(token.abilities, Ability::kDexterity))
          : 0;
  return base + token.initiative_bonus - ExhaustionPenalty(token);
}

auto SpellSaveDc(const Token& token) -> int {
  const int modifier = token.ability_mode
                           ? AbilityModifier(AbilityScore(
                                 token.abilities, Ability::kIntelligence))
                           : 0;
  return 8 + ProficiencyBonus(LevelForXp(token.xp)) + modifier;
}

auto CarryCapacityPounds(const Token& token) -> int {
  const int strength = token.ability_mode
                           ? AbilityScore(token.abilities, Ability::kStrength)
                           : kDefaultAbilityScore;
  return kCarryPoundsPerStrength * strength;
}

auto JumpDistanceFeet(const Token& token, bool run_up) -> int {
  if (!token.ability_mode) {
    return 2 * kFeetPerCell;
  }
  const int strength = AbilityScore(token.abilities, Ability::kStrength);
  return run_up ? strength : strength / 2;
}

auto FormatSaveMask(std::uint32_t mask) -> std::string {
  std::string text;
  for (const AbilityInfo& info : kAbilities) {
    if ((mask & AbilitySaveBit(info.ability)) == 0) {
      continue;
    }
    if (!text.empty()) {
      text += ", ";
    }
    text += info.name;
  }
  return text;
}

auto ParseSaveMask(std::string_view text) -> std::optional<std::uint32_t> {
  std::string_view rest = Trim(text);
  const std::string key = PlayerNameKey(rest);
  if (key.empty() || key == "—" || key == "-" || key == "нет" || key == "off" ||
      key == "none") {
    return 0;
  }
  std::uint32_t mask = 0;
  while (!rest.empty()) {
    const std::size_t comma = rest.find(',');
    const std::string_view item =
        comma == std::string_view::npos ? rest : rest.substr(0, comma);
    const std::optional<Ability> ability = ParseAbility(item);
    if (!ability.has_value()) {
      return std::nullopt;
    }
    mask |= AbilitySaveBit(*ability);
    if (comma == std::string_view::npos) {
      break;
    }
    rest = Trim(rest.substr(comma + 1));
  }
  return mask;
}

}  // namespace dnd
