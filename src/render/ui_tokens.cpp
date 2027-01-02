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

namespace {

// Клип области прокрутки пересекается с уже включённым клипом вызывающего:
// строка не вылезает ни из панели, ни из внешнего клипа.
auto SaveClip(SDL_Renderer* renderer) -> SDL_Rect {
  SDL_Rect previous{};
  if (SDL_RenderClipEnabled(renderer) &&
      SDL_GetRenderClipRect(renderer, &previous) && previous.w > 0 &&
      previous.h > 0) {
    return previous;
  }
  return SDL_Rect{};
}

auto ApplyClip(SDL_Renderer* renderer, const SDL_FRect& area,
               const SDL_Rect& previous) -> void {
  SDL_Rect clip{};
  clip.x = static_cast<int>(std::floor(area.x));
  clip.y = static_cast<int>(std::floor(area.y));
  clip.w = std::max(0, static_cast<int>(std::ceil(area.w)));
  clip.h = std::max(0, static_cast<int>(std::ceil(area.h)));
  if (previous.w > 0 && previous.h > 0) {
    const int left = std::max(clip.x, previous.x);
    const int top = std::max(clip.y, previous.y);
    const int right = std::min(clip.x + clip.w, previous.x + previous.w);
    const int bottom = std::min(clip.y + clip.h, previous.y + previous.h);
    clip = SDL_Rect{
        left,
        top,
        std::max(0, right - left),
        std::max(0, bottom - top),
    };
  }
  SDL_SetRenderClipRect(renderer, &clip);
}

auto RestoreClip(SDL_Renderer* renderer, const SDL_Rect& previous) -> void {
  if (previous.w > 0 && previous.h > 0) {
    SDL_SetRenderClipRect(renderer, &previous);
  } else {
    SDL_SetRenderClipRect(renderer, nullptr);
  }
}

}  // namespace

auto DrawTokenPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token* token, const std::string& player_name,
                    bool is_client, bool can_claim, MovementInfo movement,
                    bool in_combat,
                    const std::vector<ActiveEffect>& active_effects,
                    float max_panel_height, std::size_t scroll,
                    ScrollbarMetrics* scrollbar) -> float {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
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

  const float panel_x = kTokenPanelX;
  const float panel_y = kTokenPanelY;
  const float panel_padding = kPanelPadding;
  const float full_text_width = kTokenPanelWidth - (2.0F * panel_padding);
  const auto line_height =
      static_cast<float>(static_cast<int>(text->LineHeight()) + 4);
  // Высота обёрнутых подсказок: одинаковая мера для отрисовки и прокрутки.
  const auto hints_height = [text, &hints](float width) -> float {
    float height = 0.0F;
    for (const std::string& hint : hints) {
      height += text->Measure(hint, width).height + 4.0F;
    }
    return height;
  };
  const float rows_height = line_height * static_cast<float>(1 + lines.size());
  float text_width = full_text_width;
  float content_height = rows_height + hints_height(text_width);
  float panel_height = content_height + (2.0F * panel_padding);
  float scroll_offset = 0.0F;
  if (max_panel_height > 0.0F && panel_height > max_panel_height) {
    // Панель не уходит под чат: высоту режет граница, а содержимое листается
    // полосой прокрутки; под полосу сужается ширина текста.
    const float min_height = (2.0F * panel_padding) + (2.0F * line_height);
    panel_height = std::max(max_panel_height, min_height);
    text_width = full_text_width - kScrollbarWidth - 4.0F;
    content_height = rows_height + hints_height(text_width);
    const float visible_height = panel_height - (2.0F * panel_padding);
    const float max_scroll = std::max(0.0F, content_height - visible_height);
    scroll_offset = std::clamp(static_cast<float>(scroll), 0.0F, max_scroll);
  }
  const float viewport_height =
      std::max(0.0F, panel_height - (2.0F * panel_padding));

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = panel_x,
      .y = panel_y,
      .w = kTokenPanelWidth,
      .h = panel_height,
  };
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float text_x = panel_x + panel_padding;
  const float viewport_top = panel_y + panel_padding;
  const bool clipped = content_height > viewport_height + 0.5F;
  const SDL_Rect previous_clip = clipped ? SaveClip(renderer) : SDL_Rect{};
  if (clipped) {
    ApplyClip(renderer,
              SDL_FRect{
                  panel_x + 1.0F,
                  viewport_top,
                  kTokenPanelWidth - 2.0F,
                  viewport_height,
              },
              previous_clip);
  }
  float y = viewport_top - scroll_offset;
  text->Draw(std::string(strings::kToken), text_x, y, kAuthorText, text_width);
  y += line_height;
  for (const std::string& line : lines) {
    text->Draw(line, text_x, y, kLogText, text_width);
    y += line_height;
  }
  for (const std::string& hint : hints) {
    y = text->DrawWrapped(hint, text_x, y, kHintText, text_width) + 4.0F;
  }
  if (clipped) {
    RestoreClip(renderer, previous_clip);
  }

  if (max_panel_height > 0.0F) {
    const float visible_height = panel_height - (2.0F * panel_padding);
    const ScrollbarMetrics bar = ComputeScrollbar(
        static_cast<std::size_t>(std::ceil(std::max(0.0F, content_height))),
        static_cast<std::size_t>(std::ceil(std::max(0.0F, visible_height))),
        static_cast<std::size_t>(std::ceil(scroll_offset)),
        panel_x + kTokenPanelWidth - panel_padding - kScrollbarWidth + 2.0F,
        viewport_top, kScrollbarWidth, visible_height);
    DrawScrollbar(renderer, bar);
    if (scrollbar != nullptr) {
      *scrollbar = bar;
    }
  }
  return panel_y + panel_height;
}

auto DrawPlayersPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const std::vector<std::string>& players, float panel_y,
                      std::size_t scroll, float max_panel_height,
                      ScrollbarMetrics* scrollbar) -> float {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  if (renderer == nullptr || text == nullptr || players.empty()) {
    return 0.0F;
  }
  const float panel_padding = kPanelPadding;
  const auto line_height =
      static_cast<float>(static_cast<int>(text->LineHeight()) + 4);
  const std::size_t rows =
      std::min<std::size_t>(kPlayersPanelMaxRows, players.size());
  float panel_height =
      (static_cast<float>(rows + 1) * line_height) + (2.0F * panel_padding);
  float text_width = kPlayersPanelWidth - (2.0F * panel_padding);
  std::size_t visible_rows = rows;
  std::size_t first_row = 0;
  if (max_panel_height > 0.0F && panel_height > max_panel_height) {
    // Панель не уходит под чат: видимых строк меньше, остальные — за полосой.
    const float free_height =
        max_panel_height - (2.0F * panel_padding) - line_height;
    const std::size_t fit = VisibleRowsInHeight(free_height, line_height, rows);
    visible_rows = std::clamp<std::size_t>(fit == 0 ? 1 : fit, 1, rows);
    panel_height = (static_cast<float>(visible_rows + 1) * line_height) +
                   (2.0F * panel_padding);
    text_width -= kScrollbarWidth + 4.0F;
    first_row = std::min(scroll, rows - visible_rows);
  }

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = kPlayersPanelX,
      .y = panel_y,
      .w = kPlayersPanelWidth,
      .h = panel_height,
  };
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float text_x = kPlayersPanelX + panel_padding;
  float y = panel_y + panel_padding;
  text->Draw(std::string(strings::kPlayers), text_x, y, kAuthorText,
             text_width);
  y += line_height;
  for (std::size_t i = 0; i < visible_rows; ++i) {
    text->Draw(players[first_row + i], text_x, y, kLogText, text_width);
    y += line_height;
  }
  const ScrollbarMetrics bar =
      ComputeScrollbar(rows, visible_rows, first_row,
                       kPlayersPanelX + kPlayersPanelWidth - panel_padding -
                           kScrollbarWidth + 2.0F,
                       panel_y + panel_padding + line_height, kScrollbarWidth,
                       static_cast<float>(visible_rows) * line_height);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
  return panel_y + panel_height;
}

auto PlayerRowAt(SDL_Renderer* renderer, TextRenderer* text,
                 std::size_t players, float panel_y, std::size_t first_row,
                 std::size_t visible_rows, float px, float py) -> int {
  if (renderer == nullptr || text == nullptr || players == 0 ||
      visible_rows == 0) {
    return -1;
  }
  if (px < kPlayersPanelX || px > kPlayersPanelX + kPlayersPanelWidth) {
    return -1;
  }
  const auto line_height =
      static_cast<float>(static_cast<int>(text->LineHeight()) + 4);
  const float first_row_y = panel_y + kPanelPadding + line_height;
  if (py < first_row_y) {
    return -1;
  }
  const auto row = static_cast<std::size_t>((py - first_row_y) / line_height);
  if (row >= visible_rows) {
    return -1;
  }
  const std::size_t index = first_row + row;
  if (index >= players) {
    return -1;
  }
  return static_cast<int>(index);
}

}  // namespace dnd
