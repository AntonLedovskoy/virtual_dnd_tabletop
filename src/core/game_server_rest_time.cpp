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

auto GameServer::HandleHeal(const HealToken& command, const std::string& actor,
                            bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (command.amount <= 0 || command.amount > kMaxHp) {
    return CommandOutcome{.reject_reason = "некорректное лечение"};
  }
  const std::string name = token->name;
  const int hp_before = token->hp;
  const std::optional<Token> updated =
      state_.HealToken(command.id, command.amount);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось вылечить"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = name + " восстановил " +
                              std::to_string(updated->hp - hp_before) + " HP",
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::HandleRest(const RestParty& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "отдых объявляет только DM"};
  }
  if (command.hit_dice < 0 || command.hit_dice > kMaxLevel) {
    return CommandOutcome{.reject_reason = "некорректное число костей хитов"};
  }
  // Инициатива прерывает отдых: в бою стол не отдыхает.
  if (state_.EncounterState().active) {
    return CommandOutcome{.reject_reason =
                              "в бою отдых прерывает инициатива: сначала бой"};
  }
  if (command.long_rest) {
    if (const int ready_in = state_.LongRestReadyInSeconds(); ready_in > 0) {
      return CommandOutcome{.reject_reason =
                                "следующий длинный отдых не раньше чем через " +
                                FormatConditionDuration(ready_in)};
    }
  }
  const bool has_resting_players =
      std::ranges::any_of(state_.Tokens(), [](const Token& token) -> bool {
        return token.kind == TokenKind::kPlayer && token.hp > 0 &&
               !HasCondition(token, kDead);
      });
  if (!has_resting_players) {
    return CommandOutcome{
        .reject_reason = "лежачим на 0 HP отдых не помогает: сначала лечение"};
  }
  const std::vector<RestChange> changed =
      state_.RestParty(command.long_rest, rng_, command.hit_dice);
  CommandOutcome outcome;
  outcome.accepted = true;
  for (const RestChange& change : changed) {
    outcome.events.emplace_back(TokenUpdated{.token = change.token});
  }
  std::vector<std::string> downed;
  for (const Token& token : state_.Tokens()) {
    if (token.kind == TokenKind::kPlayer && token.hp == 0 &&
        !HasCondition(token, kDead)) {
      downed.push_back(token.name);
    }
  }
  std::string text;
  if (command.long_rest) {
    int exhaustion_removed = 0;
    for (const RestChange& change : changed) {
      exhaustion_removed += change.exhaustion_removed;
    }
    text = "Длинный отдых (8 часов): HP и кости хитов восстановлены";
    if (exhaustion_removed > 0) {
      text += ", истощение -" + std::to_string(exhaustion_removed);
    }
    if (!downed.empty()) {
      text += "; на 0 HP не отдыхают: " + JoinChanges(downed);
    }
  } else {
    std::vector<std::string> parts;
    for (const RestChange& change : changed) {
      if (change.dice_spent <= 0) {
        continue;
      }
      const int level = LevelForXp(change.token.xp);
      parts.emplace_back(
          change.token.name + " +" + std::to_string(change.hp_restored) +
          " HP (КХ " +
          std::to_string(HitDiceAvailable(level, change.token.hit_dice_spent)) +
          "/" + std::to_string(HitDiceMaximum(level)) + ")");
    }
    text = "Короткий отдых (1 час";
    if (command.hit_dice > 0) {
      text += ", до " + std::to_string(command.hit_dice) + " " +
              std::string(HitDiceWord(command.hit_dice));
    }
    text += "): ";
    text += parts.empty() ? "кости хитов не тратились" : JoinChanges(parts);
    if (!downed.empty()) {
      text += "; на 0 HP не отдыхают: " + JoinChanges(downed);
    }
  }
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = "DM", .text = text, .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::HandleFall(const FallToken& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "падение объявляет только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (command.feet <= 0 || command.feet > kMaxFallFeet) {
    return CommandOutcome{.reject_reason = "некорректная высота падения"};
  }
  const int dice = FallDamageDice(command.feet);
  std::uniform_int_distribution<int> die(1, 6);
  int damage = 0;
  std::ostringstream breakdown;
  breakdown << dice << "d6";
  if (dice > 0) {
    breakdown << " =";
    for (int i = 0; i < dice; ++i) {
      const int roll = die(rng_);
      damage += roll;
      breakdown << " " << roll;
    }
    breakdown << " = " << damage;
  }
  const std::string name = token->name;
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{.author = "DM",
                  .text = name + " падает с " + std::to_string(command.feet) +
                          " футов: " + breakdown.str(),
                  .timestamp = CurrentTimeSeconds()},
  });
  // Сопротивление и иммунитет считаются до падения: если урона не осталось,
  // персонаж не получает «сбит с ног».
  const int dealt = AdjustedDamage(damage, DamageType::kBludgeoning,
                                   EffectiveDamageProfile(*token));
  if (dealt > 0) {
    DamageAndLog(command.id, damage, false, DamageType::kBludgeoning, "DM",
                 outcome.events);
    const std::optional<Token> prone =
        state_.AddTokenCondition(command.id, Condition{std::string(kProne)});
    if (prone.has_value()) {
      outcome.events.emplace_back(TokenUpdated{.token = *prone});
    }
  }
  return outcome;
}

auto GameServer::HandleAdvanceTime(const AdvanceTime& command,
                                   bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "время двигает только DM"};
  }
  if (command.seconds <= 0 || command.seconds > kMaxConditionSeconds) {
    return CommandOutcome{.reject_reason = "некорректный интервал времени"};
  }
  if (state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "в бою время идёт ходами"};
  }
  const std::vector<Token> changed = state_.AdvanceTime(command.seconds);
  CommandOutcome outcome;
  outcome.accepted = true;
  for (const Token& token : changed) {
    outcome.events.emplace_back(TokenUpdated{.token = token});
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = "Прошло времени: " +
                              FormatConditionDuration(command.seconds),
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::HandleAoeDamage(const AoeDamage& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "урон по области наносит только DM"};
  }
  const AoeTemplate& aoe = state_.Aoe();
  if (aoe.shape == AoeShape::kNone) {
    return CommandOutcome{.reject_reason = "сначала поставьте шаблон области"};
  }
  DiceExpression expression;
  if (command.expression.empty() ||
      command.expression.size() > kMaxDamageExpression ||
      !ParseDiceExpression(command.expression, expression)) {
    return CommandOutcome{.reject_reason = "некорректное выражение урона"};
  }
  if (command.save_dc < 1 || command.save_dc > 100) {
    return CommandOutcome{.reject_reason = "некорректная сложность спасброска"};
  }

  const DiceRollResult result = RollDiceExpression(expression, rng_);
  const int total_damage = std::max(0, result.total);
  const std::vector<Cell> cells = AoeCells(state_.Map(), aoe);
  CommandOutcome outcome;
  outcome.accepted = true;
  std::ostringstream header;
  header << "Область: " << command.expression << " = " << total_damage;
  if (command.damage_type != DamageType::kNone) {
    header << " " << DamageTypeName(command.damage_type);
  }
  header << ", спасбросок " << command.save_dc;
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = header.str(),
                      .timestamp = CurrentTimeSeconds()},
  });

  std::uniform_int_distribution<int> d20(1, 20);
  for (const Token& token : state_.Tokens()) {
    if (std::ranges::find(cells, token.cell) == cells.end()) {
      continue;
    }
    // Область задевает и тех, кто ещё не в бою: шум втягивает их.
    (void)JoinEncounterIfNeeded(token.id, outcome.events);
    const std::string name = token.name;
    const int cover_bonus =
        CoverBonus(CoverBetween(state_.Map(), aoe.origin, token.cell));
    const int save_bonus = SaveBonus(token, Ability::kDexterity) + cover_bonus;
    const int roll = InspiredRoll(
                         token.id, [&d20, this]() -> int { return d20(rng_); },
                         &outcome.events) +
                     save_bonus;
    const bool success = roll >= command.save_dc;
    const DamageProfile profile = EffectiveDamageProfile(token);
    // Сопротивление, уязвимость и иммунитет применяются после половинного
    // урона за успешный спасбросок.
    const int damage = AdjustedDamage(success ? total_damage / 2 : total_damage,
                                      command.damage_type, profile);
    if (damage > 0) {
      if (std::optional<Token> updated = state_.DamageToken(token.id, damage)) {
        outcome.events.emplace_back(TokenUpdated{.token = std::move(*updated)});
      }
    }
    std::ostringstream line;
    line << name << ": спасбросок " << roll << " против " << command.save_dc
         << (success ? " — успех, " : " — провал, ") << damage << " урона";
    if (cover_bonus > 0) {
      line << " (укрытие +" << cover_bonus << ")";
    }
    const std::uint32_t type_bit = command.damage_type == DamageType::kNone
                                       ? 0
                                       : DamageTypeBit(command.damage_type);
    if (type_bit != 0 && (profile.immune & type_bit) != 0) {
      line << " (иммунитет)";
    } else if (type_bit != 0) {
      if ((profile.resist & type_bit) != 0) {
        line << " (сопротивление)";
      }
      if ((profile.vulnerable & type_bit) != 0) {
        line << " (уязвимость)";
      }
    }
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = "DM",
                        .text = line.str(),
                        .timestamp = CurrentTimeSeconds()},
    });
  }
  return outcome;
}

auto GameServer::HandleDeathSave(const DeathSave& command,
                                 const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (token->hp > 0) {
    return CommandOutcome{.reject_reason = "спасбросок нужен при 0 HP"};
  }
  if (HasCondition(*token, kDead)) {
    return CommandOutcome{.reject_reason = "персонаж уже мёртв"};
  }
  if (HasCondition(*token, kStable) || token->death_save_successes >= 3) {
    return CommandOutcome{.reject_reason =
                              "персонаж стабилен, спасброски не нужны"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  const std::optional<Token> updated =
      RollDeathSave(command.id, AuthorName(actor), false, outcome.events);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось бросить спасбросок"};
  }
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}

auto GameServer::RollDeathSave(TokenId id, std::string_view author,
                               bool automatic, std::vector<Event>& events)
    -> std::optional<Token> {
  const std::optional<Token> token = state_.TokenCopy(id);
  if (!token.has_value() || token->hp > 0 || HasCondition(*token, kDead) ||
      HasCondition(*token, kStable) || token->death_save_successes >= 3) {
    return std::nullopt;
  }
  std::uniform_int_distribution<int> d20(1, 20);
  const int roll =
      InspiredRoll(id, [&d20, this]() -> int { return d20(rng_); }, &events);
  const int penalty = ExhaustionPenalty(*token);
  const int stable_seconds = RollStableSeconds();
  std::optional<Token> updated =
      state_.DeathSave(id, roll, penalty, stable_seconds);
  if (!updated.has_value()) {
    return std::nullopt;
  }
  std::ostringstream text;
  text << token->name << ": спасбросок от смерти";
  if (automatic) {
    text << " (начало хода)";
  }
  text << " " << roll;
  const int effective = roll - penalty;
  if (penalty > 0 && roll != 1 && roll != 20) {
    text << " − " << penalty << " (истощение) = " << effective;
  }
  if (roll == 20) {
    text << " — критический успех, 1 HP";
  } else if (roll == 1) {
    text << " — критический провал (два), " << updated->death_save_failures
         << "/3";
    if (updated->death_save_failures >= 3) {
      text << ", персонаж погиб";
    }
  } else if (effective >= 10) {
    text << " — успех (" << updated->death_save_successes << "/3)";
    if (updated->death_save_successes >= 3) {
      text << ", стабилен на " << stable_seconds / kSecondsPerHour << " ч";
    }
  } else {
    text << " — провал (" << updated->death_save_failures << "/3)";
    if (updated->death_save_failures >= 3) {
      text << ", персонаж погиб";
    }
  }
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = std::string(author),
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  return updated;
}

auto GameServer::RollStableSeconds() -> int {
  std::uniform_int_distribution<int> d4(1, 4);
  return d4(rng_) * kSecondsPerHour;
}

auto GameServer::HandleStabilize(const Stabilize& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "стабилизирует только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (token->hp > 0) {
    return CommandOutcome{.reject_reason = "стабилизировать можно при 0 HP"};
  }
  if (HasCondition(*token, kDead)) {
    return CommandOutcome{.reject_reason = "персонаж уже мёртв"};
  }
  if (HasCondition(*token, kStable) || token->death_save_successes >= 3) {
    return CommandOutcome{.reject_reason = "персонаж уже стабилен"};
  }
  // Навыки появятся отдельным шагом: пока Медицина — это d20 без бонуса.
  std::uniform_int_distribution<int> d20(1, 20);
  const int roll = d20(rng_);
  const int stable_seconds = RollStableSeconds();
  std::ostringstream text;
  text << token->name << ": Медицина (КС 10) " << roll;
  CommandOutcome outcome;
  outcome.accepted = true;
  if (roll >= 10) {
    const std::optional<Token> updated =
        state_.StabilizeToken(command.id, stable_seconds);
    if (!updated.has_value()) {
      return CommandOutcome{.reject_reason = "не удалось стабилизировать"};
    }
    text << " — успех, стабилен на " << stable_seconds / kSecondsPerHour
         << " ч";
    outcome.events.emplace_back(TokenUpdated{.token = *updated});
  } else {
    text << " — провал";
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

}  // namespace dnd
