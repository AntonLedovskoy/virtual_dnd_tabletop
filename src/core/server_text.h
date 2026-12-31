#pragma once

#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/cell.h"
#include "core/command.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/event.h"
#include "core/game_state.h"
#include "core/movement.h"
#include "core/token.h"
#include "core/units.h"

namespace dnd {

inline auto AuthorName(const std::string& actor) -> std::string {
  return actor.empty() ? "DM" : actor;
}

inline auto AppendIntChange(std::vector<std::string>& parts, const char* label,
                            int before, int after) -> void {
  if (before == after) {
    return;
  }
  parts.emplace_back(std::string(label) + " " + std::to_string(before) + "→" +
                     std::to_string(after));
}

inline auto JoinChanges(const std::vector<std::string>& parts) -> std::string {
  std::string text;
  for (const std::string& part : parts) {
    if (!text.empty()) {
      text += ", ";
    }
    text += part;
  }
  return text;
}

// Русское склонение для числа костей хитов в строке отдыха.

inline auto HitDiceWord(int count) -> std::string_view {
  const int last_two = count % 100;
  const int last = count % 10;
  if (last_two >= 11 && last_two <= 14) {
    return "костей";
  }
  if (last == 1) {
    return "кость";
  }
  if (last >= 2 && last <= 4) {
    return "кости";
  }
  return "костей";
}

inline auto IsValidKind(TokenKind kind) -> bool {
  return kind == TokenKind::kPlayer || kind == TokenKind::kNpc ||
         kind == TokenKind::kMonster;
}

inline auto ControlRejectReason(const Token& token) -> const char* {
  if (token.kind == TokenKind::kPlayer && token.owner.empty()) {
    return "сначала заберите персонажа";
  }
  return "токен контролирует другой игрок";
}

// Токены, чьё состояние хода нужно показать клиентам после сброса.

inline auto TokensWithTurnState(const GameState& state)
    -> std::vector<TokenId> {
  std::vector<TokenId> ids;
  for (const Token& token : state.Tokens()) {
    if (token.movement_used != 0 || token.action_used ||
        token.bonus_action_used || token.reaction_used ||
        token.movement_bonus != 0 || token.disengaged || token.dodging) {
      ids.push_back(token.id);
    }
  }
  return ids;
}

inline auto TurnActionName(TurnActionKind kind) -> const char* {
  switch (kind) {
    case TurnActionKind::kDash:
      return "Рывок";
    case TurnActionKind::kDisengage:
      return "Отход";
    case TurnActionKind::kDodge:
      return "Уклонение";
    case TurnActionKind::kHelp:
      return "Помощь";
    case TurnActionKind::kHide:
      return "Скрыться";
    case TurnActionKind::kSearch:
      return "Поиск";
    case TurnActionKind::kStudy:
      return "Изучение";
    case TurnActionKind::kUseObject:
      return "Использовать предмет";
    case TurnActionKind::kReady:
      return "Подготовиться";
  }
  return "Действие";
}

// Бросок d20 с модификатором в тексте лога: «d20 + 3 = 15».

inline auto FormatD20Roll(int bonus, const DiceRollResult& roll)
    -> std::string {
  std::ostringstream text;
  text << "d20";
  if (bonus > 0) {
    text << " + " << bonus;
  } else if (bonus < 0) {
    text << " - " << -bonus;
  }
  text << " = " << roll.breakdown;
  if (roll.breakdown != std::to_string(roll.total)) {
    text << " = " << roll.total;
  }
  return text.str();
}

// Исход проверки словом: «успех» или «провал».

inline auto CheckOutcomeWord(int total, int dc) -> std::string_view {
  return total >= dc ? "успех" : "провал";
}

inline auto TurnActionEffect(TurnActionKind kind, const Token& token)
    -> std::string {
  switch (kind) {
    case TurnActionKind::kDash:
      return " — ещё " + FormatMeters(EffectiveSpeedCells(token)) + " движения";
    case TurnActionKind::kDisengage:
      return " — движение не вызывает атак по возможности";
    case TurnActionKind::kDodge:
      return " — атаки по нему с помехой до начала его следующего хода";
    case TurnActionKind::kHelp:
      return " — преимущество союзнику (на столе)";
    case TurnActionKind::kHide:
      return " — скрывается";
    case TurnActionKind::kSearch:
      return " — осматривает местность";
    case TurnActionKind::kStudy:
      return " — вспоминает сведения";
    case TurnActionKind::kUseObject:
      return " — использует предмет";
    case TurnActionKind::kReady:
      return " — готовит отложенное действие";
  }
  return {};
}

// Атака по возможности бьёт только цель в 5 футах, то есть в соседней клетке.

inline auto AreAdjacent(Cell left, Cell right) -> bool {
  return std::abs(left.x - right.x) <= 1 && std::abs(left.y - right.y) <= 1 &&
         (left.x != right.x || left.y != right.y);
}

}  // namespace dnd
