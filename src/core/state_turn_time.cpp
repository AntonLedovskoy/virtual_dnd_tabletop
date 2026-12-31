#include "core/game_state.h"

#include <algorithm>
#include <iterator>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/conditions.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

namespace dnd {

#include "core/state_common.h"

auto GameState::JoinEncounter(TokenId id) -> bool {
  if (!encounter_.active) {
    return false;
  }
  Token* token = FindToken(id);
  if (token == nullptr || IsEncounterParticipant(id)) {
    return false;
  }
  ResetTurnEconomy(*token);
  encounter_.order.push_back(id);
  return true;
}


auto GameState::LeaveEncounter(TokenId id) -> bool {
  if (!encounter_.active) {
    return false;
  }
  const auto it = std::ranges::find(encounter_.order, id);
  if (it == encounter_.order.end()) {
    return false;
  }
  const auto index = static_cast<std::size_t>(it - encounter_.order.begin());
  encounter_.order.erase(it);
  if (encounter_.order.empty()) {
    encounter_ = Encounter{};
    return true;
  }
  if (index < encounter_.turn_index) {
    --encounter_.turn_index;
  } else if (index == encounter_.turn_index) {
    if (encounter_.turn_index >= encounter_.order.size()) {
      encounter_.turn_index = 0;
      ++encounter_.round;
    }
    // Следующий по порядку начинает свой ход с чистым запасом движения.
    if (Token* next = FindToken(encounter_.order[encounter_.turn_index])) {
      ResetTurnEconomy(*next);
    }
  }
  return true;
}


auto GameState::IsEncounterParticipant(TokenId id) const -> bool {
  return encounter_.active &&
         std::ranges::find(encounter_.order, id) != encounter_.order.end();
}


auto GameState::EndEncounter() -> void {
  encounter_ = Encounter{};
  for (Token& token : tokens_) {
    ResetTurnEconomy(token);
  }
}


auto GameState::SetAoe(AoeTemplate aoe) -> bool {
  if (!IsValidAoe(aoe) ||
      (aoe.shape != AoeShape::kNone && !map_.Contains(aoe.origin))) {
    return false;
  }
  aoe_ = aoe;
  return true;
}


auto GameState::SetBackground(MapBackground background) -> bool {
  if (!IsValidMapBackground(background)) {
    return false;
  }
  background_ = std::move(background);
  return true;
}


auto GameState::IsRevealed(Cell cell) const -> bool {
  return std::ranges::binary_search(revealed_, cell, CellOrder);
}


auto GameState::RevealArea(Cell center, int radius) -> bool {
  if (radius <= 0 || !map_.Contains(center)) {
    return false;
  }
  const std::vector<Cell> area = CellsInArea(map_, center, radius);
  std::vector<Cell> merged;
  merged.reserve(revealed_.size() + area.size());
  std::ranges::set_union(revealed_, area, std::back_inserter(merged),
                         CellOrder);
  if (merged.size() == revealed_.size()) {
    return false;
  }
  revealed_ = std::move(merged);
  return true;
}


auto GameState::HideArea(Cell center, int radius) -> bool {
  if (radius <= 0 || !map_.Contains(center)) {
    return false;
  }
  const std::vector<Cell> area = CellsInArea(map_, center, radius);
  std::vector<Cell> kept;
  kept.reserve(revealed_.size());
  std::ranges::set_difference(revealed_, area, std::back_inserter(kept),
                              CellOrder);
  if (kept.size() == revealed_.size()) {
    return false;
  }
  revealed_ = std::move(kept);
  return true;
}


auto GameState::ClearRevealed() -> bool {
  if (revealed_.empty()) {
    return false;
  }
  revealed_.clear();
  return true;
}


auto GameState::NextTurn() -> bool {
  if (!encounter_.active || encounter_.order.empty()) {
    return false;
  }
  ++encounter_.turn_index;
  if (encounter_.turn_index >= encounter_.order.size()) {
    encounter_.turn_index = 0;
    ++encounter_.round;
  }
  // Новый активный токен начинает ход с полным запасом движения. Время в
  // бою идёт по 6 секунд за ход: срочные состояния этого токена уменьшаются
  // в начале его хода; состояния с seconds == 0 держатся до ручного снятия.
  if (Token* token = FindToken(ActiveTokenId())) {
    ResetTurnEconomy(*token);
    TickConditions(*token, kSecondsPerRound);
  }
  return true;
}


auto GameState::AdvanceTime(int seconds) -> std::vector<Token> {
  std::vector<Token> changed;
  for (Token& token : tokens_) {
    if (TickConditions(token, seconds)) {
      changed.push_back(token);
    }
  }
  game_time_seconds_ =
      std::min(kMaxGameTimeSeconds, game_time_seconds_ + std::max(0, seconds));
  return changed;
}


auto GameState::RebuildOrder(TokenId keep) -> void {
  // Порядок хранит только участников боя: токены вне его остаются вне боя,
  // пока сервер не добавит их отдельно.
  std::erase_if(encounter_.order, [this](TokenId id) -> bool {
    return FindToken(id) == nullptr;
  });
  std::ranges::sort(encounter_.order,
                    [this](TokenId left, TokenId right) -> bool {
                      const Token* left_token = FindToken(left);
                      const Token* right_token = FindToken(right);
                      if (left_token == nullptr || right_token == nullptr) {
                        return left < right;
                      }
                      if (left_token->initiative != right_token->initiative) {
                        return left_token->initiative > right_token->initiative;
                      }
                      if (left_token->name != right_token->name) {
                        return left_token->name < right_token->name;
                      }
                      return left < right;
                    });
  if (encounter_.order.empty()) {
    encounter_.active = false;
    encounter_.round = 0;
    encounter_.turn_index = 0;
    return;
  }
  const auto it = std::ranges::find(encounter_.order, keep);
  encounter_.turn_index =
      it != encounter_.order.end()
          ? static_cast<std::size_t>(it - encounter_.order.begin())
          : 0;
}


auto GameState::ApplyCommand(const Command& command) -> std::optional<Event> {
  return std::visit(
      [this](const auto& cmd) -> std::optional<Event> {
        using T = std::decay_t<decltype(cmd)>;
        if constexpr (std::is_same_v<T, MoveToken>) {
          if (!map_.Contains(cmd.target) || map_.IsBlocked(cmd.target)) {
            return std::nullopt;
          }
          Token* token = FindToken(cmd.id);
          if (token == nullptr || token->cell == cmd.target) {
            return std::nullopt;
          }
          const Cell from = token->cell;
          token->cell = cmd.target;
          return Event{
              TokenMoved{.id = token->id, .from = from, .to = cmd.target}};
        }
        return std::nullopt;
      },
      command);
}


auto GameState::ApplyEvent(const Event& event) -> void {
  std::visit(
      [this](const auto& ev) -> void {
        using T = std::decay_t<decltype(ev)>;
        if constexpr (std::is_same_v<T, TokenMoved>) {
          if (Token* token = FindToken(ev.id)) {
            token->cell = ev.to;
          }
        }
      },
      event);
}

}  // namespace dnd
