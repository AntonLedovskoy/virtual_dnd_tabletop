#include "core/attack.h"

#include <algorithm>
#include <string>
#include <utility>

#include "core/abilities.h"
#include "core/conditions.h"
#include "core/levels.h"

namespace dnd {
namespace {

auto ModifierSuffix(int modifier) -> std::string {
  if (modifier > 0) {
    return " + " + std::to_string(modifier);
  }
  if (modifier < 0) {
    return " - " + std::to_string(-modifier);
  }
  return {};
}

auto AbilityForAttack(const Token& token, const AttackProfile& profile)
    -> Ability {
  switch (profile.ability) {
    case WeaponAbility::kStrength:
      return Ability::kStrength;
    case WeaponAbility::kDexterity:
      return Ability::kDexterity;
    case WeaponAbility::kFinesse:
      return AbilityModifier(token.abilities.strength) >=
                     AbilityModifier(token.abilities.dexterity)
                 ? Ability::kStrength
                 : Ability::kDexterity;
  }
  return Ability::kStrength;
}

auto IsUnarmed(const Token& token) -> bool {
  return token.attacks.empty() && token.ability_mode;
}

auto ReachOf(const AttackProfile& profile) -> int {
  int reach = std::max(1, profile.reach_cells);
  if (HasWeaponProperty(profile, WeaponProperty::kReach)) {
    reach = std::max(reach, 2);
  }
  return reach;
}

}  // namespace

auto CheckAttack(int d20, int attack_bonus, int ac) -> AttackCheck {
  if (d20 == 20) {
    return AttackCheck{.hit = true, .critical = true};
  }
  if (d20 == 1) {
    return AttackCheck{};
  }
  return AttackCheck{.hit = d20 + attack_bonus >= ac};
}

auto AttackReachCells(int attack_range) -> int {
  return attack_range > 0 ? attack_range * 2 : 1;
}

auto IsAttackInReach(int attack_range, int distance_cells) -> bool {
  return distance_cells >= 0 &&
         distance_cells <= AttackReachCells(attack_range);
}

auto AttackReachCellsFor(const AttackProfile& profile) -> int {
  if (profile.normal_range_cells > 0) {
    return std::max(profile.normal_range_cells, profile.long_range_cells);
  }
  return ReachOf(profile);
}

auto AttackReachCells(const Token& token) -> int {
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr) {
    return AttackReachCells(token.attack_range);
  }
  return AttackReachCellsFor(*profile);
}

auto IsAttackInReach(const Token& token, int distance_cells) -> bool {
  if (distance_cells < 0) {
    return false;
  }
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr) {
    return IsAttackInReach(token.attack_range, distance_cells);
  }
  if (distance_cells <= ReachOf(*profile)) {
    return true;
  }
  if (profile->normal_range_cells > 0) {
    const int long_range =
        std::max(profile->normal_range_cells, profile->long_range_cells);
    return distance_cells <= long_range;
  }
  return false;
}

auto AttackLongRangeCells(const Token& token) -> int {
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr) {
    return AttackReachCells(token.attack_range);
  }
  if (profile->normal_range_cells > 0) {
    return std::max(profile->normal_range_cells, profile->long_range_cells);
  }
  return ReachOf(*profile);
}

auto AttackNormalRangeCells(const Token& token) -> int {
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr) {
    return token.attack_range;
  }
  return profile->normal_range_cells;
}

auto AttackBonusFor(const Token& token) -> int {
  const int exhaustion = ExhaustionPenalty(token);
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr || !token.ability_mode) {
    return token.attack_bonus - exhaustion;
  }
  // Безоружный удар не получает магического бонуса оружия.
  const int magic = IsUnarmed(token) ? 0 : token.attack_bonus;
  return AbilityModifier(
             AbilityScore(token.abilities, AbilityForAttack(token, *profile))) +
         ProficiencyBonus(LevelForXp(token.xp)) + magic - exhaustion;
}

auto AttackDamageFor(const Token& token, bool bonus_action)
    -> AttackDamageProfile {
  AttackDamageProfile result;
  const AttackProfile* profile = ActiveAttackProfile(token);
  if (profile == nullptr) {
    DiceExpression expression;
    DamageType type = DamageType::kNone;
    if (token.damage.empty() ||
        !ParseDamageProfile(token.damage, expression, type)) {
      return result;
    }
    result.expression = expression;
    result.type = type;
    result.valid = true;
    return result;
  }
  if (IsUnarmed(token)) {
    result.expression = DiceExpression{
        .count = 1,
        .sides = 1,
        .modifier = AbilityModifier(token.abilities.strength),
    };
    result.type = DamageType::kBludgeoning;
    result.valid = true;
    return result;
  }
  DiceExpression expression;
  if (!ParseDiceExpression(profile->damage, expression)) {
    return result;
  }
  if (token.ability_mode) {
    expression.modifier += AbilityModifier(
        AbilityScore(token.abilities, AbilityForAttack(token, *profile)));
  }
  // Лёгкое оружие (2024): у бонусной атаки нет модификатора характеристики,
  // если он положительный.
  if (bonus_action && expression.modifier > 0) {
    expression.modifier = 0;
  }
  result.expression = expression;
  result.type = profile->damage_type;
  result.valid = true;
  return result;
}

auto RollAttackDamage(const DiceExpression& damage, bool critical,
                      std::mt19937& rng) -> DiceRollResult {
  if (!critical) {
    return RollDiceExpression(damage, rng);
  }
  // Модификатор входит в урон один раз, поэтому два броска идут без него.
  DiceExpression dice = damage;
  dice.modifier = 0;
  const DiceRollResult first = RollDiceExpression(dice, rng);
  const DiceRollResult second = RollDiceExpression(dice, rng);
  DiceRollResult result;
  result.rolls = first.rolls;
  result.rolls.insert(result.rolls.end(), second.rolls.begin(),
                      second.rolls.end());
  result.chosen = first.chosen + second.chosen;
  result.total = first.total + second.total + damage.modifier;
  result.breakdown = first.breakdown + " + " + second.breakdown +
                     ModifierSuffix(damage.modifier);
  return result;
}

}  // namespace dnd
