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

auto GameServer::HandleSetInitiative(const SetInitiative& command,
                                     const std::string& actor,
                                     bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  const bool encounter_active = state_.EncounterState().active;
  const std::optional<Token> updated =
      state_.SetInitiative(command.id, command.value);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  if (encounter_active) {
    outcome.events.emplace_back(
        EncounterUpdated{.encounter = state_.EncounterState()});
  }
  return outcome;
}

auto GameServer::DefaultParticipants() const -> std::vector<TokenId> {
  const bool has_players =
      std::ranges::any_of(state_.Tokens(), [](const Token& token) -> bool {
        return token.kind == TokenKind::kPlayer;
      });
  std::vector<TokenId> participants;
  participants.reserve(state_.Tokens().size());
  for (const Token& token : state_.Tokens()) {
    if (token.kind == TokenKind::kPlayer) {
      // Персонажи в бою всегда: они — сторона, которая бьётся.
      participants.push_back(token.id);
      continue;
    }
    // Без персонажей решать не по чему: бой начинает весь стол.
    if (!has_players) {
      participants.push_back(token.id);
      continue;
    }
    // Враждовать или нет, в токене не хранится (упрощение): замеченный
    // столом не-персонаж вступает в бой, лежащий на нуле — нет.
    if (token.hp > 0 && IsPartyVisible(token.cell)) {
      participants.push_back(token.id);
    }
  }
  return participants;
}

auto GameServer::RollInitiative(TokenId id) -> int {
  int value = 0;
  if (const std::optional<Token> token = state_.TokenCopy(id)) {
    std::uniform_int_distribution<int> d20(1, 20);
    const int bonus = InitiativeBonus(*token);
    value = InspiredRoll(
                id, [&d20, this]() -> int { return d20(rng_); }, nullptr) +
            bonus;
    // 2024: невидимый бросает с преимуществом, недееспособный и застигнутый
    // врасплох — с помехой. Преимущество и помеха гасятся, поэтому второй
    // бросок нужен только при одной поправке. Внезапность тратится сразу:
    // отдельного раунда неожиданности в 2024 нет.
    const AttackRollModes modes = InitiativeRollModesFor(*token);
    if (modes.Net() > 0) {
      value = std::max(value, d20(rng_) + bonus);
    } else if (modes.Net() < 0) {
      value = std::min(value, d20(rng_) + bonus);
    }
    if (IsSurprised(*token)) {
      (void)state_.RemoveTokenCondition(id, kSurprised);
    }
  }
  (void)state_.SetInitiative(id, value);
  return value;
}

auto GameServer::JoinEncounterIfNeeded(TokenId id, std::vector<Event>& events)
    -> bool {
  if (!state_.EncounterState().active || state_.IsEncounterParticipant(id)) {
    return false;
  }
  const std::optional<Token> token = state_.TokenCopy(id);
  if (!token.has_value() || token->hp <= 0) {
    return false;
  }
  const int initiative = RollInitiative(id);
  if (!state_.JoinEncounter(id)) {
    return false;
  }
  if (const std::optional<Token> joined = state_.TokenCopy(id)) {
    events.emplace_back(TokenUpdated{.token = *joined});
  }
  events.emplace_back(EncounterUpdated{.encounter = state_.EncounterState()});
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = token->name + " вступает в бой (инициатива " +
                              std::to_string(initiative) + ")",
                      .timestamp = CurrentTimeSeconds()},
  });
  return true;
}

auto GameServer::HandleStartEncounter(bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "бой начинает только DM"};
  }
  if (state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "бой уже идёт"};
  }
  const std::vector<TokenId> participants = DefaultParticipants();
  if (participants.empty()) {
    return CommandOutcome{.reject_reason = "некого включать в бой"};
  }
  const std::vector<TokenId> spent = TokensWithTurnState(state_);
  // Инициатива бросается только за участников: спящий за стеной или ещё не
  // замеченный монстр в порядок не попадает и вступит позже, когда его
  // заметят или ударят. Это же значение потом можно поправить через [ и ].
  std::uniform_int_distribution<int> d20(1, 20);
  std::vector<std::pair<int, std::string>> rolls;
  rolls.reserve(participants.size());
  std::vector<TokenId> changed = spent;
  const auto remember = [&changed](TokenId id) -> void {
    if (std::ranges::find(changed, id) == changed.end()) {
      changed.push_back(id);
    }
  };
  for (const TokenId id : participants) {
    const std::optional<Token> token = state_.TokenCopy(id);
    if (!token.has_value()) {
      continue;
    }
    const int bonus = InitiativeBonus(*token);
    const bool surprised = IsSurprised(*token);
    int value = InspiredRoll(
                    id, [&d20, this]() -> int { return d20(rng_); }, nullptr) +
                bonus;
    if (surprised) {
      value = std::min(value, d20(rng_) + bonus);
    }
    const std::string label =
        surprised ? token->name + " (застигнут врасплох)" : token->name;
    rolls.emplace_back(value, label);
    if (state_.SetInitiative(id, value).has_value()) {
      remember(id);
    }
    if (surprised && state_.RemoveTokenCondition(id, kSurprised).has_value()) {
      remember(id);
    }
  }
  if (!state_.StartEncounter(participants)) {
    return CommandOutcome{.reject_reason = "некого включать в бой"};
  }
  pending_opportunities_.clear();
  std::ranges::sort(rolls, [](const auto& left, const auto& right) -> bool {
    return left.first > right.first;
  });
  std::ostringstream initiative;
  initiative << "Инициатива:";
  for (const auto& [value, name] : rolls) {
    initiative << " " << name << " " << value << ";";
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(
      EncounterUpdated{.encounter = state_.EncounterState()});
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = initiative.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  // Умирающий персонаж бросает спасбросок в начале своего хода.
  (void)RollDeathSave(state_.ActiveTokenId(), "DM", true, outcome.events);
  for (const TokenId id : changed) {
    if (std::optional<Token> token = state_.TokenCopy(id)) {
      outcome.events.emplace_back(TokenUpdated{.token = std::move(*token)});
    }
  }
  TryCurrent(state_.ActiveTokenId(), "DM", outcome.events);
  TriggerHazards(state_.ActiveTokenId(), kHazardTurnStart, "DM",
                 outcome.events);
  return outcome;
}

auto GameServer::HandleSetEncounterComposition(
    const SetEncounterComposition& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "состав боя правит только DM"};
  }
  if (!state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "бой не начат"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  const std::string name = token->name;
  if (command.joined) {
    if (state_.IsEncounterParticipant(command.id)) {
      return CommandOutcome{.accepted = true};
    }
    CommandOutcome outcome;
    outcome.accepted = true;
    if (!JoinEncounterIfNeeded(command.id, outcome.events)) {
      return CommandOutcome{.reject_reason = "лежащий не вступает в бой"};
    }
    return outcome;
  }
  if (!state_.LeaveEncounter(command.id)) {
    return CommandOutcome{.accepted = true};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(
      EncounterUpdated{.encounter = state_.EncounterState()});
  // Ход перешёл к следующему: у него сброшены движение, действие и реакция.
  if (const std::optional<Token> active =
          state_.TokenCopy(state_.ActiveTokenId())) {
    outcome.events.emplace_back(TokenUpdated{.token = *active});
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = "DM",
                      .text = name + " выведен из боя",
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::HandleEndEncounter(bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "бой завершает только DM"};
  }
  if (!state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "нет активного боя"};
  }
  std::vector<TokenId> spent = TokensWithTurnState(state_);
  state_.EndEncounter();
  pending_opportunities_.clear();
  // После боя возвращается половина потраченных боеприпасов (упрощение 2024):
  // стрелы и болты подбираются на поле.
  for (const Token& token : state_.Tokens()) {
    if (token.ammo_spent <= 0) {
      continue;
    }
    const TokenId id = token.id;
    (void)state_.SetTokenAmmo(id, token.ammo + token.ammo_spent / 2, 0);
    if (std::ranges::find(spent, id) == spent.end()) {
      spent.push_back(id);
    }
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(
      EncounterUpdated{.encounter = state_.EncounterState()});
  for (const TokenId id : spent) {
    if (std::optional<Token> token = state_.TokenCopy(id)) {
      outcome.events.emplace_back(TokenUpdated{.token = std::move(*token)});
    }
  }
  return outcome;
}

auto GameServer::HandleNextTurn(bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "ход переключает только DM"};
  }
  if (!state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "нет активного боя"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  std::vector<TokenId> changed;
  const auto remember = [&changed](TokenId id) -> void {
    if (std::ranges::find(changed, id) == changed.end()) {
      changed.push_back(id);
    }
  };

  // Конец хода активного токена: состояния с КС дают спасбросок d20 +
  // бонус спасброска. Успех снимает состояние, провал оставляет его.
  const TokenId ending_id = state_.ActiveTokenId();
  if (const std::optional<Token> ending = state_.TokenCopy(ending_id)) {
    std::uniform_int_distribution<int> d20(1, 20);
    for (const Condition& condition : ending->conditions) {
      if (condition.save_dc <= 0) {
        continue;
      }
      const int save_bonus = SaveBonus(*ending, condition.save_ability);
      const int roll = d20(rng_) + save_bonus;
      const bool success = roll >= condition.save_dc;
      std::string text = "спасбросок " + std::to_string(roll) + " против КС " +
                         std::to_string(condition.save_dc);
      if (success) {
        text += " — снято «" + condition.name + "»";
        if (state_.RemoveTokenCondition(ending_id, condition.name)
                .has_value()) {
          remember(ending_id);
        }
      } else {
        text += " — остаётся «" + condition.name + "»";
      }
      outcome.events.emplace_back(LogLineAdded{
          .line = LogLine{.author = ending->name,
                          .text = std::move(text),
                          .timestamp = CurrentTimeSeconds()},
      });
    }
  }

  const std::vector<TokenId> spent = TokensWithTurnState(state_);
  TriggerHazards(ending_id, kHazardTurnEnd, "DM", outcome.events);
  if (!state_.NextTurn()) {
    return CommandOutcome{.reject_reason = "нет активного боя"};
  }
  // Возможности атаки по возможности живут до смены хода.
  pending_opportunities_.clear();
  for (const TokenId id : spent) {
    remember(id);
  }
  // У нового активного токена время хода уже срезало его состояния.
  remember(state_.ActiveTokenId());
  if (const std::optional<Token> active =
          state_.TokenCopy(state_.ActiveTokenId())) {
    outcome.events.emplace_back(LogLineAdded{
        .line =
            LogLine{.author = "DM",
                    .text = "Ход: " + active->name + " (раунд " +
                            std::to_string(state_.EncounterState().round) + ")",
                    .timestamp = CurrentTimeSeconds()},
    });
  }
  // Начало хода умирающего: спасбросок от смерти бросает сервер.
  (void)RollDeathSave(state_.ActiveTokenId(), "DM", true, outcome.events);
  for (const TokenId id : changed) {
    if (std::optional<Token> token = state_.TokenCopy(id)) {
      outcome.events.emplace_back(TokenUpdated{.token = std::move(*token)});
    }
  }
  outcome.events.emplace_back(
      EncounterUpdated{.encounter = state_.EncounterState()});
  TryCurrent(state_.ActiveTokenId(), "DM", outcome.events);
  TriggerHazards(state_.ActiveTokenId(), kHazardTurnStart, "DM",
                 outcome.events);
  return outcome;
}

}  // namespace dnd
