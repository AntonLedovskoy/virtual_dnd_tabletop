#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <ranges>
#include <span>
#include <string>
#include <system_error>

#include "app/strings.h"
#include "core/abilities.h"
#include "core/attack.h"
#include "core/conditions.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/snapshot.h"
#include "core/spell.h"
#include "core/units.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

auto DrawTokenPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token* token, const std::string& player_name,
                    bool is_client, bool can_claim, MovementInfo movement,
                    bool in_combat,
                    const std::vector<ActiveEffect>& active_effects) -> float {
  if (renderer == nullptr || text == nullptr || token == nullptr) {
    return 0.0F;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0.0F;
  }
  if (window_width <= 0 || window_height <= 0) {
    return 0.0F;
  }

  std::string owner = token->owner;
  if (owner.empty()) {
    owner = std::string(strings::kFree);
  } else if (SamePlayerName(owner, kDmOwner)) {
    owner = std::string(strings::kOwnerDmLabel);
  }
  const int level = LevelForXp(token->xp);
  std::vector<std::string> lines;
  lines.emplace_back(std::string(strings::kName) + ": " + token->name);
  lines.emplace_back(std::string(strings::kKind) + ": " +
                     std::string(KindLabel(token->kind)));
  lines.emplace_back(std::string(strings::kOwner) + ": " + owner);
  std::string hp_line = std::string(strings::kHp) + ": " +
                        std::to_string(token->hp) + "/" +
                        std::to_string(token->max_hp);
  if (token->temp_hp > 0) {
    hp_line += " (+" + std::to_string(token->temp_hp) + ")";
  }
  if (IsBloodied(*token)) {
    hp_line += "  " + std::string(strings::kStateBloodied);
  }
  hp_line += "   " + std::string(strings::kInitiativeShort) + " " +
             std::to_string(token->initiative) + "   " +
             std::string(strings::kLevelShort) + " " + std::to_string(level);
  lines.push_back(std::move(hp_line));
  if (token->kind == TokenKind::kPlayer) {
    std::string xp_line =
        std::string(strings::kXpShort) + ": " + std::to_string(token->xp) + "/";
    xp_line += level < kMaxLevel ? std::to_string(XpForLevel(level + 1))
                                 : std::string(strings::kXpMax);
    lines.push_back(std::move(xp_line));
    lines.emplace_back(
        std::string(strings::kHitDiceShort) + ": " +
        std::to_string(HitDiceAvailable(level, token->hit_dice_spent)) + "/" +
        std::to_string(HitDiceMaximum(level)));
  }
  // Скорость в карточке — действующая: доспех без нужной Силы, истощение и
  // обездвиживающие состояния уже учтены (те же числа, что в бюджете хода).
  lines.emplace_back(std::string(strings::kSheetAc) + ": " +
                     std::to_string(EffectiveArmorClass(*token)) + " (" +
                     std::string(ArmorClassSource(*token)) + ")");
  lines.emplace_back(std::string(strings::kSheetSpeed) + ": " +
                     FormatMeters(EffectiveSpeedCells(*token)));
  // Ячейки заклинаний (10.3): максимумы по уровню; пустая книга — «нет ячеек».
  const std::string slots =
      FormatSpellSlots(token->slots_max, token->slots_used);
  lines.emplace_back(
      std::string(strings::kSpellSlotsLabel) + ": " +
      (slots.empty() ? std::string(strings::kSpellSlotsEmpty) : slots));
  // Одна концентрация на заклинателя: имя эффекта в карточке.
  for (const ActiveEffect& effect : active_effects) {
    if (effect.caster == token->id && effect.concentration) {
      lines.emplace_back(std::string(strings::kConcentrationLabel) + ": " +
                         effect.name);
      break;
    }
  }
  if (movement == MovementInfo::kBudget) {
    // Запас с учётом истощения и обездвиживающих состояний.
    const int budget = EffectiveSpeedCells(*token) + token->movement_bonus;
    const int left = std::max(0, budget - token->movement_used);
    lines.emplace_back(
        std::string(strings::kMovementLeft) + ": " + FormatMeters(left) + " " +
        std::string(strings::kMovementOf) + " " + FormatMeters(budget));
  } else if (movement == MovementInfo::kFree) {
    lines.emplace_back(strings::kMovementFree);
  }
  if (in_combat) {
    const auto counter = [](bool used) -> std::string_view {
      return used ? strings::kCounterSpent : strings::kCounterAvailable;
    };
    lines.emplace_back(std::string(strings::kActionCounter) + ": " +
                       std::string(counter(token->action_used)) + "   " +
                       std::string(strings::kActionBonusShort) + ": " +
                       std::string(counter(token->bonus_action_used)));
    lines.emplace_back(std::string(strings::kActionReaction) + ": " +
                       std::string(counter(token->reaction_used)));
  }
  if (!token->conditions.empty()) {
    std::string condition_line = std::string(strings::kConditions) + ": ";
    for (std::size_t i = 0; i < token->conditions.size(); ++i) {
      if (i > 0) {
        condition_line += ", ";
      }
      condition_line += token->conditions[i].name;
      if (token->conditions[i].seconds > 0) {
        condition_line +=
            " (" + FormatConditionDuration(token->conditions[i].seconds) + ")";
      }
    }
    lines.push_back(std::move(condition_line));
  }
  // Снаряжение: активное оружие и груз. Пустой список атак — старый ручной
  // лист, тогда строка не нужна.
  if (const AttackProfile* weapon = ActiveAttackProfile(*token);
      weapon != nullptr) {
    // Безоружный удар — без костей: урон уходит на отдельную строку, иначе
    // «1 + мод Силы» не влезает в узкую карточку.
    const bool unarmed = token->attacks.empty();
    std::string weapon_line =
        std::string(strings::kSheetWeapons) + ": " + weapon->name;
    if (!unarmed) {
      weapon_line += " " + weapon->damage;
    }
    if (token->attacks.size() > 1) {
      weapon_line += " (" + std::to_string(token->attack_index + 1) + "/" +
                     std::to_string(token->attacks.size()) + ")";
    }
    lines.push_back(std::move(weapon_line));
    if (unarmed) {
      lines.push_back(std::string(strings::kSheetDamage) + ": " +
                      std::string(strings::kSheetUnarmedDamage));
    }
    if (token->ammo > 0) {
      // Боеприпасы отдельной строкой: в карточке ширина узкая и длинная
      // строка оружия обрезалась многоточием.
      lines.push_back(std::string(strings::kSheetAmmo) + ": " +
                      std::to_string(token->ammo));
    }
  }
  if (IsEncumbered(*token)) {
    lines.emplace_back(std::string(strings::kSheetEncumbered) + " " +
                       std::to_string(CarriedWeightPounds(*token)) + "/" +
                       std::to_string(CarryCapacityPounds(*token)) + " " +
                       std::string(strings::kSheetPounds));
  }
  // Метки состояний проверок: их видно до броска, который их снимает.
  std::string state_line;
  const auto add_state = [&state_line](std::string_view label) -> void {
    if (!state_line.empty()) {
      state_line += ", ";
    }
    state_line += label;
  };
  if (token->hidden) {
    add_state(strings::kStateHidden);
  }
  if (token->readied) {
    add_state(strings::kStateReadied);
  }
  if (token->helped) {
    add_state(strings::kStateHelped);
  }
  if (token->heroic_inspiration) {
    add_state(strings::kStateInspiration);
  }
  if (token->inspiration_armed) {
    add_state(strings::kStateInspirationArmed);
  }
  if (!state_line.empty()) {
    lines.push_back(std::move(state_line));
  }

  std::vector<std::string> hints;
  if (is_client && can_claim) {
    hints.emplace_back(strings::kClaimHint);
  }
  if (is_client && SamePlayerName(token->owner, player_name)) {
    hints.emplace_back(strings::kYourToken);
  }
  if (!is_client) {
    hints.emplace_back(strings::kDmSpawnHint);
    hints.emplace_back(strings::kDmCommandHint);
    hints.emplace_back(strings::kColorHint);
  }

  constexpr int panel_width = 300;
  constexpr int panel_padding = 10;
  constexpr auto hint_width =
      static_cast<float>(panel_width - (2 * panel_padding));
  const float text_line_height = std::max(1.0F, text->LineHeight());
  int hint_row_count = 0;
  for (const std::string& hint : hints) {
    const float hint_height = text->Measure(hint, hint_width).height;
    hint_row_count += std::max(
        1, static_cast<int>(std::ceil(hint_height / text_line_height)));
  }

  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const auto row_count = static_cast<int>(1 + lines.size() + hint_row_count);
  const int panel_height = (row_count * line_height) + (2 * panel_padding);

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = 12.0F,
      .y = 12.0F,
      .w = static_cast<float>(panel_width),
      .h = static_cast<float>(panel_height),
  };
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = 12.0F + static_cast<float>(panel_padding);
  const auto max_text_width =
      static_cast<float>(panel_width - (2 * panel_padding));
  auto y = 12.0F + static_cast<float>(panel_padding);
  text->Draw(std::string(strings::kToken), text_x, y, kAuthorText,
             max_text_width);
  y += static_cast<float>(line_height);
  for (const std::string& line : lines) {
    text->Draw(line, text_x, y, kLogText, max_text_width);
    y += static_cast<float>(line_height);
  }
  for (const std::string& hint : hints) {
    y = text->DrawWrapped(hint, text_x, y, kHintText, max_text_width) + 4.0F;
  }
  return panel.y + panel.h;
}

auto DrawPlayersPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const std::vector<std::string>& players, float panel_y)
    -> void {
  if (renderer == nullptr || text == nullptr || players.empty()) {
    return;
  }
  const auto panel_padding = static_cast<float>(kPanelPadding);
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kPlayersMaxRows, static_cast<int>(players.size()));
  const int panel_height = ((rows + 1) * line_height) + (2 * kPanelPadding);

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = static_cast<float>(kPlayersPanelX),
      .y = panel_y,
      .w = static_cast<float>(kPlayersPanelWidth),
      .h = static_cast<float>(panel_height),
  };
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = static_cast<float>(kPlayersPanelX) + panel_padding;
  const auto max_text_width =
      static_cast<float>(kPlayersPanelWidth - (2 * kPanelPadding));
  auto y = panel_y + panel_padding;
  text->Draw(std::string(strings::kPlayers), text_x, y, kAuthorText,
             max_text_width);
  y += static_cast<float>(line_height);
  for (int i = 0; i < rows; ++i) {
    text->Draw(players[static_cast<std::size_t>(i)], text_x, y, kLogText,
               max_text_width);
    y += static_cast<float>(line_height);
  }
}

auto PlayerRowAt(SDL_Renderer* renderer, TextRenderer* text,
                 std::size_t players, float panel_y, float px, float py)
    -> int {
  if (renderer == nullptr || text == nullptr || players == 0) {
    return -1;
  }
  if (px < kPlayersPanelX || px > kPlayersPanelX + kPlayersPanelWidth) {
    return -1;
  }
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows = std::min<int>(kPlayersMaxRows, static_cast<int>(players));
  const auto first_row_y =
      panel_y + static_cast<float>(kPanelPadding + line_height);
  if (py < first_row_y) {
    return -1;
  }
  const auto row =
      static_cast<int>((py - first_row_y) / static_cast<float>(line_height));
  if (row < 0 || row >= rows) {
    return -1;
  }
  return row;
}

}  // namespace dnd
