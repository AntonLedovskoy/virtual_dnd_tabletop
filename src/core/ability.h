#pragma once

#include <cstdint>

namespace dnd {

// Шесть характеристик 2024 (SRD 5.2.1). Отдельный заголовок без зависимостей:
// enum нужен уже состоянию токена, а тот не может включать core/skills.h
// (навыки включают токен).
enum class Ability : std::uint8_t {
  kStrength = 0,
  kDexterity = 1,
  kConstitution = 2,
  kIntelligence = 3,
  kWisdom = 4,
  kCharisma = 5,
};

inline constexpr int kAbilityCount = 6;
inline constexpr int kDefaultAbilityScore = 10;
inline constexpr int kMinAbilityScore = 1;
inline constexpr int kMaxAbilityScore = 30;
// Маска владений спасбросками: бит на каждую характеристику.
inline constexpr std::uint32_t kAllAbilitySaves =
    (1U << static_cast<unsigned>(kAbilityCount)) - 1U;

// Значения характеристик токена. У старых листов режим выключен, поэтому
// десятки ничего не меняют: все броски идут по ручным бонусам.
struct AbilityScores {
  int strength = kDefaultAbilityScore;
  int dexterity = kDefaultAbilityScore;
  int constitution = kDefaultAbilityScore;
  int intelligence = kDefaultAbilityScore;
  int wisdom = kDefaultAbilityScore;
  int charisma = kDefaultAbilityScore;
};

[[nodiscard]] constexpr auto IsValidAbilityScore(int score) -> bool {
  return score >= kMinAbilityScore && score <= kMaxAbilityScore;
}

[[nodiscard]] constexpr auto AbilityScore(const AbilityScores& scores,
                                          Ability ability) -> int {
  switch (ability) {
    case Ability::kStrength:
      return scores.strength;
    case Ability::kDexterity:
      return scores.dexterity;
    case Ability::kConstitution:
      return scores.constitution;
    case Ability::kIntelligence:
      return scores.intelligence;
    case Ability::kWisdom:
      return scores.wisdom;
    case Ability::kCharisma:
      return scores.charisma;
  }
  return kDefaultAbilityScore;
}

constexpr auto SetAbilityScore(AbilityScores& scores, Ability ability,
                               int value) -> void {
  switch (ability) {
    case Ability::kStrength:
      scores.strength = value;
      return;
    case Ability::kDexterity:
      scores.dexterity = value;
      return;
    case Ability::kConstitution:
      scores.constitution = value;
      return;
    case Ability::kIntelligence:
      scores.intelligence = value;
      return;
    case Ability::kWisdom:
      scores.wisdom = value;
      return;
    case Ability::kCharisma:
      scores.charisma = value;
      return;
  }
}

[[nodiscard]] constexpr auto AbilitySaveBit(Ability ability) -> std::uint32_t {
  return 1U << static_cast<std::uint8_t>(ability);
}

[[nodiscard]] constexpr auto IsValidSaveMask(std::uint32_t mask) -> bool {
  return (mask & ~kAllAbilitySaves) == 0;
}

// Следующая характеристика по кругу: панель K меняет спасбросок состояния.
[[nodiscard]] constexpr auto NextAbility(Ability ability) -> Ability {
  return static_cast<Ability>((static_cast<std::uint8_t>(ability) + 1) %
                              static_cast<std::uint8_t>(kAbilityCount));
}

}  // namespace dnd
