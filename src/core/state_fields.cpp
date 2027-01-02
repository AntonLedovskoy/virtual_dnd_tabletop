#include <algorithm>
#include <iterator>
#include <random>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/class_rules.h"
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

auto GameState::RestParty(bool long_rest, std::mt19937& rng, int max_dice)
    -> std::vector<RestChange> {
  std::vector<RestChange> changed;
  const int rest_seconds = long_rest ? kLongRestSeconds : kShortRestSeconds;
  const int rest_started = game_time_seconds_;
  for (Token& token : tokens_) {
    const int old_hp = token.hp;
    const int old_temp = token.temp_hp;
    const int old_spent = token.hit_dice_spent;
    const int old_successes = token.death_save_successes;
    const int old_failures = token.death_save_failures;
    const std::size_t old_conditions = token.conditions.size();
    // Время отдыха идёт для всех: срочные состояния истекают и у монстров.
    TickConditions(token, rest_seconds);
    // Отдых приносит пользу только персонажу хотя бы с 1 HP: мёртвый,
    // стабильный на нуле и лежачий без сознания не встаёт.
    const bool benefits = token.kind == TokenKind::kPlayer && token.hp > 0 &&
                          !HasCondition(token, kDead);
    int exhaustion_removed = 0;
    if (long_rest) {
      if (benefits) {
        token.hp = token.max_hp;
        token.temp_hp = 0;
        token.hit_dice_spent = 0;
        exhaustion_removed = RemoveExhaustionLevel(token) ? 1 : 0;
      }
    } else if (benefits) {
      // Короткий отдых тратит кости хитов, пока не восстановлен максимум
      // HP, не кончился запас или не достигнут выбор игрока («/rest N»).
      const int level = LevelForXp(token.xp);
      const int available = HitDiceAvailable(level, token.hit_dice_spent);
      const int limit =
          max_dice > 0 ? std::min(max_dice, available) : available;
      std::uniform_int_distribution<int> die(1, token.hit_die);
      int spent = 0;
      while (token.hp < token.max_hp && spent < limit) {
        const int heal = HitDieHeal(die(rng), EffectiveConModifier(token));
        token.hp = std::min(token.max_hp, token.hp + heal);
        ++spent;
      }
      token.hit_dice_spent += spent;
      if (token.hp > 0) {
        RemoveCondition(token, kUnconscious);
        token.death_save_successes = 0;
        token.death_save_failures = 0;
      }
    }
    if (token.hp != old_hp || token.temp_hp != old_temp ||
        token.hit_dice_spent != old_spent ||
        token.death_save_successes != old_successes ||
        token.death_save_failures != old_failures ||
        token.conditions.size() != old_conditions) {
      changed.push_back(RestChange{
          .token = token,
          .dice_spent = token.hit_dice_spent - old_spent,
          .hp_restored = token.hp - old_hp,
          .exhaustion_removed = exhaustion_removed,
      });
    }
  }
  if (long_rest) {
    last_long_rest_seconds_ = rest_started;
  }
  game_time_seconds_ =
      std::min(kMaxGameTimeSeconds, game_time_seconds_ + rest_seconds);
  return changed;
}

auto GameState::LongRestReadyInSeconds() const -> int {
  if (last_long_rest_seconds_ < 0) {
    return 0;
  }
  const int elapsed = std::max(0, game_time_seconds_ - last_long_rest_seconds_);
  return std::max(0, kLongRestCooldownSeconds - elapsed);
}

auto GameState::SetInitiative(TokenId id, int value) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  const TokenId active = ActiveTokenId();
  token->initiative = value;
  if (encounter_.active) {
    RebuildOrder(active);
  }
  return *token;
}

auto GameState::SetTokenOwner(TokenId id, std::string owner)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  // Монстров и NPC нельзя ни освободить, ни передать игроку: пока в проекте
  // нет союзных NPC под управлением игрока, их владелец всегда DM.
  if (token->kind != TokenKind::kPlayer && !SamePlayerName(owner, kDmOwner)) {
    return std::nullopt;
  }
  token->owner = std::move(owner);
  return *token;
}

auto GameState::RenameToken(TokenId id, std::string name)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->name = std::move(name);
  return *token;
}

auto GameState::SetTokenMaxHp(TokenId id, int max_hp) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr || token->auto_hp) {
    return std::nullopt;
  }
  token->max_hp = std::max(1, max_hp);
  token->hp = std::clamp(token->hp, 0, token->max_hp);
  return *token;
}

auto GameState::ChooseCharacter(TokenId id, const CharacterChoice& choice,
                                const std::vector<ClassTemplate>& classes,
                                const OriginCatalog& origins) -> bool {
  auto* token = FindToken(id);
  return token != nullptr && ApplyChoice(*token, choice, classes, origins);
}

auto GameState::ApplyClasses(const std::vector<ClassTemplate>& classes)
    -> void {
  for (auto& token : tokens_) {
    if (const auto* entry = FindClass(token, classes)) {
      ApplyClass(token, *entry);
    }
  }
}

auto GameState::AddXp(TokenId id, int amount, const ClassTemplate* entry)
    -> std::optional<Token> {
  if (amount <= 0) {
    return std::nullopt;
  }
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  const int before = LevelForXp(token->xp);
  token->xp = std::min(kMaxXp, token->xp + amount);
  const int after = LevelForXp(token->xp);
  // В авто-режиме максимум HP выводится из уровня, поэтому его пересчитываем;
  // ручной режим получает прирост за каждый новый уровень.
  ApplyLevelGains(*token, before, after, !token->auto_hp);
  if (entry != nullptr && after > before) {
    ApplyClass(*token, *entry);
  } else {
    RecomputeAutoHp(*token);
  }
  return *token;
}

auto GameState::SetTokenColor(TokenId id, std::uint32_t color)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->color = color & 0xFFFFFFU;
  return *token;
}

auto GameState::SetTokenPortrait(TokenId id, std::string portrait)
    -> std::optional<Token> {
  if (!portrait.empty() && !IsSafeImageName(portrait)) {
    return std::nullopt;
  }
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->portrait = std::move(portrait);
  return *token;
}

auto GameState::UpdateTokenSheet(
    TokenId id, int ac, int speed, std::string notes, int attack_bonus,
    int save_bonus, int initiative_bonus, std::string damage, int temp_hp,
    int hit_die, int con_modifier, int attack_range, std::uint32_t resist,
    std::uint32_t vulnerable, std::uint32_t immune, int swim_speed,
    int climb_speed, int darkvision_cells, int max_hp, bool auto_hp,
    int hit_dice_count, int skill_bonus, std::uint32_t skill_proficiency,
    AbilityScores abilities, bool ability_mode, std::uint32_t save_proficiency)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->ac = ac;
  token->speed = speed;
  token->notes = std::move(notes);
  token->attack_bonus = attack_bonus;
  token->save_bonus = save_bonus;
  token->initiative_bonus = initiative_bonus;
  token->damage = std::move(damage);
  // Временные HP не складываются: остаётся большее (SRD 5.2.1).
  token->temp_hp = std::max(token->temp_hp, temp_hp);
  token->hit_die = hit_die;
  token->con_modifier = con_modifier;
  token->abilities = abilities;
  token->ability_mode = ability_mode;
  token->save_proficiency = save_proficiency & kAllAbilitySaves;
  token->auto_hp = auto_hp;
  token->hit_dice_count = hit_dice_count;
  if (auto_hp) {
    // Правка кости, Телосложения или числа костей сразу меняет максимум.
    RecomputeAutoHp(*token);
  } else {
    token->max_hp = std::max(1, max_hp);
    token->hp = std::clamp(token->hp, 0, token->max_hp);
  }
  token->attack_range = attack_range;
  token->resist = resist & kAllDamageTypes;
  token->vulnerable = vulnerable & kAllDamageTypes;
  token->immune = immune & kAllDamageTypes;
  token->swim_speed = swim_speed;
  token->climb_speed = climb_speed;
  token->darkvision_cells = std::max(0, darkvision_cells);
  token->skill_bonus = skill_bonus;
  token->skill_proficiency = skill_proficiency & kAllSkills;
  return *token;
}

auto GameState::SetTokenEquipment(TokenId id,
                                  std::vector<AttackProfile> attacks,
                                  int attack_index, ArmorProfile armor,
                                  bool shield, bool auto_ac)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->attacks = std::move(attacks);
  const int last =
      token->attacks.empty() ? 0 : static_cast<int>(token->attacks.size()) - 1;
  token->attack_index = std::clamp(attack_index, 0, last);
  token->armor = std::move(armor);
  token->shield = shield;
  token->auto_ac = auto_ac;
  return *token;
}

auto GameState::SetEquipmentFlags(TokenId id, bool equip_used,
                                  bool loading_used) -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->equip_used = equip_used;
  token->loading_used = loading_used;
  return *token;
}

auto GameState::SetTokenAmmo(TokenId id, int ammo, int ammo_spent)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->ammo = std::max(0, ammo);
  token->ammo_spent = std::max(0, ammo_spent);
  return *token;
}

auto GameState::SetTokenLight(TokenId id, int bright_cells, int dim_cells)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  token->light_bright_cells = std::max(0, bright_cells);
  token->light_dim_cells = std::max(token->light_bright_cells, dim_cells);
  return *token;
}

auto GameState::SetTokenSpells(TokenId id,
                               const std::vector<SpellProfile>& spells)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  if (static_cast<int>(spells.size()) > kMaxSpellsPerToken) {
    return std::nullopt;
  }
  // Дубликат по имени профиля не добавляется: книга — множество известных.
  for (const SpellProfile& candidate : spells) {
    if (const auto existing =
            std::find_if(token->spells.begin(),  // NOLINT(modernize-use-ranges)
                         token->spells.end(),    // NOLINT(modernize-use-ranges)
                         [&candidate](const SpellProfile& known) -> bool {
                           return known.name == candidate.name;
                         });
        existing != token->spells.end()) {
      continue;
    }
    token->spells.push_back(candidate);
  }
  return *token;
}

auto GameState::SetTokenSlots(TokenId id,
                              std::array<int, kMaxSpellSlots> slots_max,
                              std::array<int, kMaxSpellSlots> slots_used)
    -> std::optional<Token> {
  Token* token = FindToken(id);
  if (token == nullptr) {
    return std::nullopt;
  }
  for (int slot = 0; slot < kMaxSpellSlots; ++slot) {
    const int max = slots_max[static_cast<std::size_t>(slot)];
    const int used = slots_used[static_cast<std::size_t>(slot)];
    if (max < 0 || max > 99 || used < 0 || used > max) {
      return std::nullopt;
    }
    token->slots_max[static_cast<std::size_t>(slot)] = max;
    token->slots_used[static_cast<std::size_t>(slot)] = used;
  }
  return *token;
}

}  // namespace dnd
