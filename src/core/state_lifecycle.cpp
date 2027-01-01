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

GameState::GameState(GridMap map) : map_(std::move(map)) {}

GameState::GameState(GameSnapshot snapshot)
    : map_(std::move(snapshot.map)),
      tokens_(std::move(snapshot.tokens)),
      next_token_id_(snapshot.next_token_id),
      encounter_(std::move(snapshot.encounter)),
      aoe_(snapshot.aoe),
      background_(std::move(snapshot.background)),
      revealed_(std::move(snapshot.revealed)),
      game_time_seconds_(std::max(0, snapshot.game_time_seconds)),
      last_long_rest_seconds_(snapshot.last_long_rest_seconds) {
  last_long_rest_seconds_ =
      std::min(last_long_rest_seconds_, game_time_seconds_);
  // Старые сохранения и события могли прийти в порядке открытия: приводим
  // срез к порядку CellOrder и убираем повторы.
  std::ranges::sort(revealed_, CellOrder);
  const auto duplicates = std::ranges::unique(revealed_);
  revealed_.erase(duplicates.begin(), duplicates.end());
  // Монстры и NPC всегда принадлежат DM: старые файлы и отменённые действия
  // могли оставить их без владельца, а свободных монстров за столом нет.
  for (Token& token : tokens_) {
    if (token.kind != TokenKind::kPlayer && token.owner.empty()) {
      token.owner = std::string(kDmOwner);
    }
    // Инвариант авто-режима: после загрузки, отмены и смены сцены максимум
    // HP совпадает с костями.
    RecomputeAutoHp(token);
    // Старые файлы могли сохранить только «без сознания» без «сбит с ног».
    if (HasCondition(token, kUnconscious)) {
      AddConditionIfMissing(token, Condition{std::string(kProne)});
    }
  }
}

auto GameState::Snapshot() const -> GameSnapshot {
  return GameSnapshot{
      .map = map_,
      .tokens = tokens_,
      .next_token_id = next_token_id_,
      .encounter = encounter_,
      .aoe = aoe_,
      .background = background_,
      .revealed = revealed_,
      .game_time_seconds = game_time_seconds_,
      .last_long_rest_seconds = last_long_rest_seconds_,
      .effects = effects_,
  };
}

auto GameState::TokenCopy(TokenId id) const -> std::optional<Token> {
  const Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  return *token;
}

auto GameState::AddToken(std::string name, Cell cell, std::string owner,
                         TokenKind kind, int max_hp, std::uint32_t color,
                         int ac, int speed, std::string notes, int attack_bonus,
                         int save_bonus, std::string damage, int attack_range,
                         std::uint32_t resist, std::uint32_t vulnerable,
                         std::uint32_t immune, int hit_die, int con_modifier,
                         int hit_dice_count, bool auto_hp) -> TokenId {
  const TokenId id = next_token_id_++;
  const int resolved_max_hp = std::max(1, max_hp);
  Token token{.id = id,
              .name = std::move(name),
              .owner = std::move(owner),
              .hp = resolved_max_hp,
              .max_hp = resolved_max_hp,
              .hit_die = hit_die,
              .con_modifier = con_modifier,
              .auto_hp = auto_hp,
              .hit_dice_count = hit_dice_count,
              .ac = ac,
              .speed = speed,
              .notes = std::move(notes),
              .attack_bonus = attack_bonus,
              .save_bonus = save_bonus,
              .damage = std::move(damage),
              .resist = resist,
              .vulnerable = vulnerable,
              .immune = immune,
              .attack_range = attack_range,
              .kind = kind,
              .color = color,
              .cell = cell};
  // Новый токен только что создан, поэтому сдвиг текущих HP не нужен: в
  // авто-режиме сразу берём максимум из костей.
  if (auto_hp) {
    token.max_hp = AutoMaxHp(token);
    token.hp = token.max_hp;
  }
  tokens_.push_back(std::move(token));
  // В бой новый токен добавляет сервер: он бросает инициативу и ставит
  // участника в конец раунда.
  return id;
}

auto GameState::FindToken(TokenId id) -> Token* {
  for (auto& token : tokens_) {
    if (token.id == id) {
      return &token;
    }
  }
  return nullptr;
}

auto GameState::FindToken(TokenId id) const -> const Token* {
  for (const auto& token : tokens_) {
    if (token.id == id) {
      return &token;
    }
  }
  return nullptr;
}

auto GameState::RemoveToken(TokenId id) -> bool {
  const auto it = std::find_if(
      tokens_.begin(), tokens_.end(),  // NOLINT(modernize-use-ranges)
      [id](const Token& token) -> bool { return token.id == id; });
  if (it == tokens_.end()) {
    return false;
  }
  tokens_.erase(it);
  if (encounter_.active) {
    std::erase(encounter_.order, id);
    if (encounter_.order.empty()) {
      encounter_ = Encounter{};
    } else if (encounter_.turn_index >= encounter_.order.size()) {
      encounter_.turn_index = 0;
    }
  }
  return true;
}

auto GameState::SetTokenHp(TokenId id, int hp) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->hp = std::clamp(hp, 0, token->max_hp);
  return *token;
}

auto GameState::DamageToken(TokenId id, int amount, bool critical,
                            bool knockout) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  const bool dead = HasCondition(*token, kDead);
  const bool was_down = token->hp == 0 && !dead;
  int remaining = std::max(0, amount);
  const int absorbed = std::min(token->temp_hp, remaining);
  token->temp_hp -= absorbed;
  remaining -= absorbed;
  // Нокаут 2024: удар, срезающий HP до нуля, оставляет цель живой на 1 HP
  // без сознания и стабильной; избыток урона не убивает.
  if (knockout && !dead && token->hp > 0 && remaining >= token->hp) {
    token->hp = 1;
    token->death_save_successes = 3;
    token->death_save_failures = 0;
    AddUnconscious(*token);
    AddConditionIfMissing(*token, Condition{std::string(kStable)});
    return *token;
  }
  // Остаток урона, который уходит ниже нуля. Не меньше максимума HP —
  // мгновенная смерть, даже если персонаж ещё стоял.
  const int overflow = std::max(0, remaining - token->hp);
  token->hp = std::max(0, token->hp - remaining);
  if (overflow >= token->max_hp) {
    KillToken(*token);
    return *token;
  }
  if (token->hp == 0 && !was_down && !dead) {
    token->death_save_successes = 0;
    token->death_save_failures = 0;
    AddUnconscious(*token);
  }
  if (was_down && amount > 0) {
    // Урон снимает стабильность: лежачий снова бросает спасброски. Удар по
    // лежачему — провал спасброска от смерти, критический — два.
    RemoveCondition(*token, kStable);
    const int failures = critical ? 2 : 1;
    token->death_save_failures =
        std::min(3, token->death_save_failures + failures);
    if (token->death_save_failures >= 3) {
      KillToken(*token);
    }
  }
  return *token;
}

auto GameState::HealToken(TokenId id, int amount) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->hp = std::min(token->max_hp, token->hp + std::max(0, amount));
  token->death_save_successes = 0;
  token->death_save_failures = 0;
  if (token->hp > 0) {
    RemoveCondition(*token, kUnconscious);
    RemoveCondition(*token, kStable);
  }
  return *token;
}

auto GameState::DeathSave(TokenId id, int roll, int penalty, int stable_seconds)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr || token->hp > 0) {
    return std::nullopt;
  }
  // Мёртвый и стабильный спасброски не бросают.
  if (HasCondition(*token, kDead) || HasCondition(*token, kStable) ||
      token->death_save_successes >= 3) {
    return std::nullopt;
  }
  if (roll == 20) {
    token->hp = 1;
    token->death_save_successes = 0;
    token->death_save_failures = 0;
    RemoveCondition(*token, kUnconscious);
    return *token;
  }
  const int effective = roll - std::max(0, penalty);
  if (effective >= 10) {
    token->death_save_successes = std::min(3, token->death_save_successes + 1);
    // Три успеха: персонаж стабилен, но всё ещё без сознания на нуле HP.
    // «Без сознания» снимает только лечение, возврат HP или истёкший срок
    // стабильности (1d4 часа).
    if (token->death_save_successes >= 3 && stable_seconds > 0) {
      AddConditionIfMissing(*token,
                            Condition{std::string(kStable), stable_seconds});
    }
    return *token;
  }
  // Натуральная 1 — два провала, остальные числа ниже 10 — один.
  token->death_save_failures =
      std::min(3, token->death_save_failures + (roll == 1 ? 2 : 1));
  if (token->death_save_failures >= 3) {
    KillToken(*token);
  }
  return *token;
}

auto GameState::StabilizeToken(TokenId id, int seconds)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr || token->hp > 0 || HasCondition(*token, kDead) ||
      HasCondition(*token, kStable)) {
    return std::nullopt;
  }
  token->death_save_successes = 3;
  AddConditionIfMissing(*token,
                        Condition{std::string(kStable), std::max(0, seconds)});
  return *token;
}

}  // namespace dnd
