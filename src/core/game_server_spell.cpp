#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/attack.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/game_server.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_light.h"
#include "core/server_text.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

namespace dnd {

namespace {
constexpr int kMaxDiceCount = 20;

constexpr int kMinDiceSides = 2;

constexpr int kMaxDiceSides = 100;

constexpr std::size_t kMaxChatLength = 256;

constexpr std::size_t kMaxTokenName = 64;

constexpr std::size_t kMaxNotes = 512;

constexpr std::size_t kMaxDamageExpression = 64;

constexpr std::size_t kMaxRollLabel = 64;

constexpr int kMaxHp = 1000000;

constexpr int kMaxAc = 1000;

constexpr int kMaxSpeed = 1000;

constexpr int kMaxBonus = 100;

constexpr int kMaxTempHp = 1000;

constexpr std::size_t kMaxConditions = 16;

constexpr std::size_t kMaxConditionLength = 32;
}  // namespace

auto GameServer::ActiveEffectFromSpell(  // NOLINT
    const SpellProfile&
        profile,  // NOLINT(readability-convert-member-functions-to-static)
    TokenId caster, Cell cell,
    AoeTemplate aoe) const
    -> ActiveEffect {  // NOLINT(readability-convert-member-functions-to-static)
  ActiveEffect effect;
  effect.name = profile.name;
  effect.caster = caster;
  effect.cell = profile.self_only ? cell : aoe.origin;
  effect.aoe = aoe;
  effect.damage = profile.damage;
  effect.damage_type = profile.damage_type;
  effect.save_dc = profile.save_dc;
  effect.save_ability = profile.save_ability;
  effect.seconds = profile.duration_seconds > 0 ? profile.duration_seconds : 60;
  effect.concentration = profile.concentration;
  effect.obscurement = profile.effect_obscurement;
  effect.light_override = profile.light_override;
  return effect;
}

auto GameServer::HandleAddSpell(const AddSpell& command,
                                const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  (void)can_control_all;
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  const SpellTemplate* found = FindSpell(command.spell_id);
  if (found == nullptr) {
    return CommandOutcome{.reject_reason = "заклинание не найдено в каталоге"};
  }
  const SpellProfile& profile = found->profile;
  for (const SpellProfile& known : token->spells) {
    if (known.name == profile.name) {
      return CommandOutcome{.reject_reason = "заклинание уже в книге"};
    }
  }
  std::vector<SpellProfile> spells = token->spells;
  spells.push_back(profile);
  CommandOutcome outcome;
  if (std::optional<Token> updated = state_.SetTokenSpells(command.id, spells);
      updated.has_value()) {
    outcome.accepted = true;
    outcome.events.emplace_back(TokenUpdated{.token = std::move(*updated)});
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = token->name + " запоминает заклинание «" +
                                profile.name + "»",
                        .timestamp = CurrentTimeSeconds()},
    });
    return outcome;
  }
  return CommandOutcome{.reject_reason =
                            "не удалось изменить книгу заклинаний"};
}

auto GameServer::HandleCastSpell(const CastSpell& command,
                                 const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.token);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  const bool player_rules = FollowsPlayerRules(*token, can_control_all);
  if (player_rules) {
    if (const char* reason = TurnRejectReason(*token, can_control_all)) {
      return CommandOutcome{.reject_reason = reason};
    }
    if (token->action_used) {
      return CommandOutcome{.reject_reason = "действие уже потрачено"};
    }
  }

  const SpellProfile* profile = nullptr;
  if (command.spell_index >= 0) {
    if (static_cast<std::size_t>(command.spell_index) >= token->spells.size()) {
      return CommandOutcome{.reject_reason = "нет такого заклинания в книге"};
    }
    profile = &token->spells[static_cast<std::size_t>(command.spell_index)];
  } else {
    const SpellTemplate* found = FindSpell(command.spell_id);
    if (found == nullptr) {
      return CommandOutcome{.reject_reason =
                                "заклинание не найдено в каталоге"};
    }
    bool known = false;
    for (const SpellProfile& existing : token->spells) {
      if (existing.name == found->profile.name) {
        profile = &existing;
        known = true;
        break;
      }
    }
    if (!known) {
      std::vector<SpellProfile> spells = token->spells;
      spells.push_back(found->profile);
      if (!state_.SetTokenSpells(command.token, spells).has_value()) {
        return CommandOutcome{.reject_reason =
                                  "не удалось изменить книгу заклинаний"};
      }
      // Свежая копия токена: список мог измениться.
      token = FindToken(command.token);
      if (token == nullptr) {
        return CommandOutcome{.reject_reason = "токен не найден"};
      }
      profile = &token->spells.back();
    }
  }
  const SpellProfile& spell = *profile;

  // Уровень ячейки: 0 в панели/`/cast` — «авто»: не-заговор использует свою
  // минимальную ячейку (spell.level), заговор всегда 0.
  int slot_level = 0;
  if (!spell.cantrip) {
    slot_level = command.slot_level == 0 ? spell.level : command.slot_level;
  }
  if (!spell.cantrip &&
      (slot_level < spell.level || slot_level > kMaxSpellLevel)) {
    return CommandOutcome{.reject_reason = "некорректный уровень ячейки"};
  }
  if (!spell.cantrip && slot_level > 0) {
    const auto index = static_cast<std::size_t>(slot_level - 1);
    if (token->slots_max[index] > 0 &&
        token->slots_used[index] >= token->slots_max[index]) {
      return CommandOutcome{.reject_reason = "нет доступных ячеек"};
    }
  }

  const Token* target = nullptr;
  Cell cast_cell = token->cell;
  if (command.target != 0) {
    target = FindToken(command.target);
    if (target == nullptr) {
      return CommandOutcome{.reject_reason = "цель не найдена"};
    }
    if (!can_control_all && !IsTokenVisibleTo(actor, *target)) {
      return CommandOutcome{.reject_reason = "цель не видна"};
    }
    const int distance = std::max(std::abs(target->cell.x - cast_cell.x),
                                  std::abs(target->cell.y - cast_cell.y));
    if (distance > spell.range_cells) {
      return CommandOutcome{.reject_reason = "цель вне дистанции"};
    }
  } else if (spell.self_only) {
    target = token;
  } else if (spell.area != SpellAreaKind::kNone) {
    const int distance = std::max(std::abs(command.cell.x - cast_cell.x),
                                  std::abs(command.cell.y - cast_cell.y));
    if (distance > spell.range_cells) {
      return CommandOutcome{.reject_reason = "клетка вне дистанции"};
    }
    cast_cell = command.cell;
  } else {
    return CommandOutcome{.reject_reason = "нет цели"};
  }
  if (target != nullptr && target->id == token->id && !spell.self_only) {
    return CommandOutcome{.reject_reason = "нельзя сотворить на себя"};
  }

  // Концентрация: прежняя снимается вместе с её длительным эффектом.
  if (spell.concentration) {
    (void)state_.RemoveTokenCondition(command.token, kConcentration);
    (void)state_.RemoveActiveEffectsByCaster(command.token);
  }

  const int caster_level = LevelForXp(token->xp);
  CommandOutcome outcome;
  outcome.accepted = true;
  std::ostringstream dice_text;
  bool hit = true;
  bool critical = false;
  bool save_success = false;
  if (spell.attack_roll && target != nullptr) {
    std::uniform_int_distribution<int> d20(1, 20);
    const int roll =
        InspiredRoll(
            command.token, [&d20, this]() -> int { return d20(rng_); },
            &outcome.events) +
        ProficiencyBonus(caster_level) +
        AbilityModifier(
            AbilityScore(token->abilities, token->casting_ability)) -
        ExhaustionPenalty(*token);
    hit = roll >= target->ac && roll != 1;
    critical = roll == 20;
    dice_text << token->name << " сотворяет «" << spell.name << "»: атака "
              << roll << " против КД " << target->ac;
    if (critical) {
      dice_text << " — критический удар";
    } else if (!hit) {
      dice_text << " — промах";
    }
  } else if (target != nullptr && !spell.damage.empty() && !spell.healing &&
             spell.save_dc > 0) {
    std::uniform_int_distribution<int> d20(1, 20);
    const int cover_bonus =
        CoverBonus(CoverBetween(state_.Map(), cast_cell, target->cell));
    const int roll =
        InspiredRoll(
            target->id, [&d20, this]() -> int { return d20(rng_); },
            &outcome.events) +
        SaveBonus(*target, spell.save_ability) + cover_bonus;
    save_success = roll >= SpellSaveDc(*token);
    dice_text << token->name << " сотворяет «" << spell.name << "»: спасбросок "
              << roll << " против КС " << SpellSaveDc(*token)
              << (save_success ? " — успех" : " — провал");
  } else {
    dice_text << token->name << " сотворяет «" << spell.name << "»";
  }

  std::optional<int> heal_amount;
  if (spell.healing) {
    DiceExpression expression;
    int amount = 0;
    if (ParseDiceExpression(spell.damage, expression)) {
      const DiceRollResult result = RollDiceExpression(expression, rng_);
      amount = std::max(
          0, result.total + AbilityModifier(AbilityScore(
                                token->abilities, token->casting_ability)));
    }
    heal_amount = amount;
  }
  DiceExpression cast_expression;
  int cast_damage = 0;
  if (ParseDiceExpression(spell.damage, cast_expression)) {
    const DiceRollResult result = RollDiceExpression(cast_expression, rng_);
    cast_damage = critical ? result.total * 2
                           : result.total +
                                 AbilityModifier(AbilityScore(
                                     token->abilities, token->casting_ability));
  }

  // Урон/лечение по цели (крит атаки удваивает итоговый урон — упрощение).
  if (hit && target != nullptr) {
    if (spell.healing && heal_amount.has_value()) {
      if (std::optional<Token> healed =
              state_.HealToken(target->id, *heal_amount);
          healed.has_value()) {
        outcome.events.emplace_back(TokenUpdated{.token = std::move(*healed)});
      }
    } else if (!spell.damage.empty()) {
      DamageAndLog(target->id, cast_damage, false, spell.damage_type, actor,
                   outcome.events);
    }
  }

  // Область: спасбросок клеток площади (укрытие от клетки сотворения), без
  // крита и без сам-поражения заклинателя (упрощение: self_only без площади).
  if (!spell.damage.empty() && spell.area != SpellAreaKind::kNone &&
      target != token) {
    const AoeTemplate area{.shape = static_cast<AoeShape>(spell.area),
                           .origin = cast_cell,
                           .radius = spell.area_size_cells,
                           .width = spell.area_width_cells};
    std::uniform_int_distribution<int> d20(1, 20);
    for (const Cell& cell : AoeCells(state_.Map(), area)) {
      for (const Token& victim : state_.Tokens()) {
        if (victim.cell != cell || victim.id == token->id) {
          continue;
        }
        (void)JoinEncounterIfNeeded(victim.id, outcome.events);
        const int cover_bonus =
            CoverBonus(CoverBetween(state_.Map(), cast_cell, cell));
        const int roll =
            InspiredRoll(
                victim.id, [&d20, this]() -> int { return d20(rng_); },
                &outcome.events) +
            SaveBonus(victim, spell.save_ability) + cover_bonus;
        const bool success = roll >= SpellSaveDc(*token);
        DiceExpression expression;
        int amount = 0;
        if (ParseDiceExpression(spell.damage, expression)) {
          const DiceRollResult result = RollDiceExpression(expression, rng_);
          amount = success ? result.total / 2 : result.total;
        }
        DamageAndLog(victim.id, amount, false, spell.damage_type, actor,
                     outcome.events);
      }
    }
  }

  // Трата ячейки (заговор — без траты; DM тоже тратит): только если ячейки
  // этого уровня вообще настроены (пустая книга «0» — учёт не ведётся).
  if (!spell.cantrip && slot_level >= spell.level && slot_level > 0) {
    const auto index = static_cast<std::size_t>(slot_level - 1);
    if (token->slots_max[index] > 0) {
      const std::array<int, kMaxSpellSlots> slots_max = token->slots_max;
      std::array<int, kMaxSpellSlots> slots_used = token->slots_used;
      ++slots_used[index];
      if (state_.SetTokenSlots(command.token, slots_max, slots_used)
              .has_value()) {
        token = FindToken(command.token);
      }
    }
  }

  // Длительный эффект: концентрация или длительность > 0.
  if (spell.concentration || spell.duration_seconds > 0) {
    const AoeTemplate effect_area{.shape = static_cast<AoeShape>(spell.area),
                                  .origin = cast_cell,
                                  .radius = spell.area_size_cells,
                                  .width = spell.area_width_cells};
    const Cell effect_cell = [&]() -> Cell {
      if (spell.self_only) {
        return token != nullptr ? token->cell : Cell{};
      }
      return cast_cell;
    }();
    ActiveEffect effect =
        ActiveEffectFromSpell(spell, command.token, effect_cell, effect_area);
    if (state_.AddActiveEffect(std::move(effect))) {
      RecomputeFog();
    }
  }

  // Книга могла измениться (автодобавление) — событие токена.
  if (std::optional<Token> updated =
          state_.SetTokenSpells(command.token, token->spells);
      updated.has_value()) {
    outcome.events.emplace_back(TokenUpdated{.token = std::move(*updated)});
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = dice_text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  outcome.events.emplace_back(ViewUpdated{.snapshot = ClientSnapshot(actor)});
  return outcome;
}

}  // namespace dnd
