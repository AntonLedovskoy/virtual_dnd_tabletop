#include <algorithm>
#include <iterator>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/conditions.h"
#include "core/game_state.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

namespace dnd {

#include "core/state_common.h"

auto GameState::SetTokenInspiration(TokenId id, bool on)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->heroic_inspiration = on;
  if (!on) {
    token->inspiration_armed = false;
  }
  return *token;
}

auto GameState::SpendTokenInspiration(TokenId id) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr || !token->heroic_inspiration ||
      token->inspiration_armed) {
    return std::nullopt;
  }
  token->heroic_inspiration = false;
  token->inspiration_armed = true;
  return *token;
}

auto GameState::SetTokenInspirationArmed(TokenId id, bool armed)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr || token->inspiration_armed == armed) {
    return std::nullopt;
  }
  token->inspiration_armed = armed;
  return *token;
}

auto GameState::AddActiveEffect(ActiveEffect effect) -> bool {
  if (static_cast<int>(effects_.size()) >= kMaxActiveEffects) {
    return false;
  }
  // Концентрация и постоянный эффект заменяют прежний того же имени и
  // заклинателя (одна концентрация на заклинателя — сервер снимает её сам).
  for (ActiveEffect& existing : effects_) {
    if (existing.name == effect.name && existing.caster == effect.caster) {
      existing = std::move(effect);
      return true;
    }
  }
  effects_.push_back(std::move(effect));
  return true;
}

auto GameState::RemoveActiveEffectsByCaster(TokenId caster) -> int {
  const auto removed =
      std::erase_if(effects_, [caster](const ActiveEffect& effect) -> bool {
        return effect.caster == caster;
      });
  return static_cast<int>(removed);
}

auto GameState::RemoveActiveEffectsExpired(int seconds) -> void {
  for (ActiveEffect& effect : effects_) {
    effect.seconds = std::max(0, effect.seconds - seconds);
  }
  std::erase_if(effects_, [](const ActiveEffect& effect) -> bool {
    return effect.seconds <= 0;
  });
}

auto GameState::ActiveEffects() const -> const std::vector<ActiveEffect>& {
  return effects_;
}

auto GameState::ClearActiveEffects() -> void { effects_.clear(); }

auto GameState::UpdateTokenCombat(TokenId id, std::vector<Condition> conditions)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->conditions = std::move(conditions);
  // «Без сознания» включает «сбит с ног» (2024): панель K не может оставить
  // бессознательного персонажа стоящим.
  if (HasCondition(*token, kUnconscious)) {
    AddConditionIfMissing(*token, Condition{std::string(kProne)});
  }
  // Шестой уровень истощения убивает (SRD 5.2.1).
  if (ExhaustionLevel(*token) >= kMaxExhaustionLevel &&
      !HasCondition(*token, kDead)) {
    token->hp = 0;
    KillToken(*token);
  }
  return *token;
}

auto GameState::AddTokenCondition(TokenId id, Condition condition)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  AddConditionIfMissing(*token, std::move(condition));
  if (HasCondition(*token, kUnconscious)) {
    AddConditionIfMissing(*token, Condition{std::string(kProne)});
  }
  if (ExhaustionLevel(*token) >= kMaxExhaustionLevel &&
      !HasCondition(*token, kDead)) {
    token->hp = 0;
    KillToken(*token);
  }
  return *token;
}

auto GameState::RemoveTokenCondition(TokenId id, std::string_view name)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  RemoveCondition(*token, name);
  return *token;
}

auto GameState::SpendMovement(TokenId id, int steps) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->movement_used += std::max(0, steps);
  return *token;
}

auto GameState::MarkHazardDone(TokenId id, std::uint8_t hazard)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  const auto it = std::ranges::lower_bound(token->hazards_done, hazard);
  if (it == token->hazards_done.end() || *it != hazard) {
    token->hazards_done.insert(it, hazard);
  }
  return *token;
}

auto GameState::SpendAction(TokenId id) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->action_used = true;
  return *token;
}

auto GameState::SpendBonusAction(TokenId id) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->bonus_action_used = true;
  return *token;
}

auto GameState::SpendReaction(TokenId id) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->reaction_used = true;
  // Отложенное действие (Ready) исполняется реакцией: запас исчерпан.
  token->readied = false;
  return *token;
}

auto GameState::UseTurnAction(TokenId id, TurnActionKind kind, TokenId target)
    -> std::optional<Token> {
  if (!IsValidTurnAction(kind)) {
    return std::nullopt;
  }
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->action_used = true;
  switch (kind) {
    case TurnActionKind::kDash:
      // Рывок даёт ещё столько же движения, сколько обычный запас с учётом
      // истощения и состояний.
      token->movement_bonus = EffectiveSpeedCells(*token);
      break;
    case TurnActionKind::kDisengage:
      token->disengaged = true;
      break;
    case TurnActionKind::kDodge:
      token->dodging = true;
      break;
    case TurnActionKind::kHelp: {
      // Помощь даёт союзнику преимущество на следующую атаку или проверку.
      Token* ally = FindToken(target);
      if (ally != nullptr && ally->id != token->id) {
        ally->helped = true;
      }
      break;
    }
    case TurnActionKind::kReady:
      // Действие отложено: реакция остаётся свободной до срабатывания.
      token->readied = true;
      break;
    case TurnActionKind::kHide:
    case TurnActionKind::kSearch:
    case TurnActionKind::kStudy:
    case TurnActionKind::kUseObject:
      // Броски этих приёмов делает сервер: скрытность, поиск и изучение
      // зависят от костей и мира.
      break;
  }
  return *token;
}

auto GameState::SetTokenHidden(TokenId id, int stealth_total)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->hidden = stealth_total > 0;
  token->stealth_total = stealth_total > 0 ? stealth_total : 0;
  return *token;
}

auto GameState::ClearTokenHelped(TokenId id) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->helped = false;
  return *token;
}

auto GameState::ResetTurnEconomy(Token& token) -> void {
  token.movement_used = 0;
  token.action_used = false;
  token.bonus_action_used = false;
  token.reaction_used = false;
  token.movement_bonus = 0;
  token.disengaged = false;
  token.dodging = false;
  // Отложенное действие живёт до начала следующего хода токена.
  token.readied = false;
  token.hazards_done.clear();
  // Смена оружия и выстрел из Loading-оружия — снова доступны.
  token.equip_used = false;
  token.loading_used = false;
}

auto GameState::ActiveTokenId() const -> TokenId {
  if (!encounter_.active || encounter_.turn_index >= encounter_.order.size()) {
    return 0;
  }
  return encounter_.order[encounter_.turn_index];
}

auto GameState::StartEncounter(std::vector<TokenId> participants) -> bool {
  if (tokens_.empty()) {
    return false;
  }
  if (participants.empty()) {
    participants.reserve(tokens_.size());
    for (const Token& token : tokens_) {
      participants.push_back(token.id);
    }
  }
  // Участники приходят от сервера: чужой или удалённый id отбрасываем,
  // повторы не нужны.
  std::vector<TokenId> valid;
  valid.reserve(participants.size());
  for (const TokenId id : participants) {
    if (FindToken(id) != nullptr &&
        std::ranges::find(valid, id) == valid.end()) {
      valid.push_back(id);
    }
  }
  if (valid.empty()) {
    return false;
  }
  encounter_ = Encounter{};
  encounter_.active = true;
  encounter_.round = 1;
  for (Token& token : tokens_) {
    ResetTurnEconomy(token);
  }
  encounter_.order = std::move(valid);
  RebuildOrder(0);
  return encounter_.active;
}

}  // namespace dnd
