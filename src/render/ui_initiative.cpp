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

auto DrawInitiativePanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<Token>& tokens,
                         const Encounter& encounter) -> void {
  if (text == nullptr || tokens.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  if (window_width <= 0 || window_height <= 0) {
    return;
  }

  std::vector<const Token*> sorted = ParticipantsInTurnOrder(tokens, encounter);

  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kInitiativeMaxRows, static_cast<int>(sorted.size()));
  const int panel_height =
      ((rows + 1) * line_height) + static_cast<int>(2 * kPanelPadding);
  const auto panel_x =
      static_cast<float>(window_width - kInitiativePanelWidth - 12);
  const auto panel_top = static_cast<float>(kInitiativePanelTop);
  const SDL_FRect panel{
      .x = panel_x,
      .y = panel_top,
      .w = static_cast<float>(kInitiativePanelWidth),
      .h = static_cast<float>(panel_height),
  };
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = panel_x + static_cast<float>(kPanelPadding);
  const auto max_text_width =
      static_cast<float>(kInitiativePanelWidth - (2 * kPanelPadding));
  auto y = panel_top + static_cast<float>(kPanelPadding);
  const std::string title = encounter.active
                                ? std::string(strings::kInitiative) + " — " +
                                      std::string(strings::kRound) + " " +
                                      std::to_string(encounter.round)
                                : std::string(strings::kInitiative);
  text->Draw(title, text_x, y, kAuthorText, max_text_width);
  y += static_cast<float>(line_height);

  for (int i = 0; i < rows; ++i) {
    const Token& token = *sorted[static_cast<std::size_t>(i)];
    const bool current = encounter.active &&
                         encounter.turn_index < encounter.order.size() &&
                         encounter.order[encounter.turn_index] == token.id;
    const std::string line = (current ? "> " : "  ") +
                             std::to_string(token.initiative) + "  " +
                             token.name + "  " + std::to_string(token.hp) +
                             "/" + std::to_string(token.max_hp);
    text->Draw(line, text_x, y, current ? kAuthorText : kLogText,
               max_text_width);
    y += static_cast<float>(line_height);
  }
}

auto InitiativeTokenAt(SDL_Renderer* renderer, TextRenderer* text,
                       const std::vector<Token>& tokens,
                       const Encounter& encounter, float px, float py)
    -> TokenId {
  if (renderer == nullptr || text == nullptr || tokens.empty()) {
    return 0;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0;
  }
  const auto panel_x =
      static_cast<float>(window_width - kInitiativePanelWidth - 12);
  if (px < panel_x || px > panel_x + kInitiativePanelWidth) {
    return 0;
  }
  std::vector<const Token*> sorted = ParticipantsInTurnOrder(tokens, encounter);
  if (sorted.empty()) {
    return 0;
  }
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kInitiativeMaxRows, static_cast<int>(sorted.size()));
  const auto first_row_y =
      static_cast<float>(kInitiativePanelTop + kPanelPadding + line_height);
  if (py < first_row_y) {
    return 0;
  }
  const auto row =
      static_cast<int>((py - first_row_y) / static_cast<float>(line_height));
  if (row < 0 || row >= rows) {
    return 0;
  }
  return sorted[static_cast<std::size_t>(row)]->id;
}

auto DrawCombatPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Token>& tokens,
                     const Encounter& encounter, std::size_t selected,
                     std::size_t first_row, ScrollbarMetrics* scrollbar)
    -> void {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  if (renderer == nullptr || text == nullptr || tokens.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = kCombatPanelWidth;
  constexpr float height = kCombatPanelHeight;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 30.0F;
  const auto content_width = width - 60.0F;
  auto cursor_y = y + 18.0F;
  text->Draw(std::string(strings::kCombatTitle), left, cursor_y, kAuthorText,
             content_width);
  cursor_y += text->LineHeight() + 6.0F;
  const std::string count = std::string(strings::kCombatRoundPrefix) +
                            std::to_string(encounter.round) +
                            std::string(strings::kCombatJoined) +
                            std::to_string(encounter.order.size()) + "/" +
                            std::to_string(tokens.size());
  text->Draw(count, left, cursor_y, kHintText, content_width);
  cursor_y += text->LineHeight() + 10.0F;

  // Начало окна задаёт полоса прокрутки; выбор приложение держит внутри окна.
  std::size_t first = 0;
  if (tokens.size() > kVisibleCombatRows) {
    first = std::min(first_row, tokens.size() - kVisibleCombatRows);
  }
  const float line_step = text->LineHeight() + 4.0F;
  const ScrollbarMetrics bar = ComputeScrollbar(
      tokens.size(), kVisibleCombatRows, first,
      x + width - kScrollbarWidth - 14.0F, cursor_y, kScrollbarWidth,
      static_cast<float>(kVisibleCombatRows) * line_step - 4.0F);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
  for (std::size_t row = 0; row < kVisibleCombatRows; ++row) {
    const std::size_t index = first + row;
    if (index >= tokens.size()) {
      break;
    }
    const Token& token = tokens[index];
    const bool joined =
        std::ranges::find(encounter.order, token.id) != encounter.order.end();
    const bool is_selected = index == selected;
    const std::string line =
        (joined ? "[+] " : "[ ] ") + token.name + "   " +
        std::string(strings::kInitiativeShort) + " " +
        (joined ? std::to_string(token.initiative) : std::string("—")) + "   " +
        std::string(strings::kHp) + " " + std::to_string(token.hp) + "/" +
        std::to_string(token.max_hp);
    text->Draw(line, left, cursor_y, is_selected ? kAuthorText : kLogText,
               content_width);
    cursor_y += line_step;
  }
  text->DrawWrapped(std::string(strings::kCombatHint), left, y + height - 34.0F,
                    kHintText, content_width);
}

}  // namespace dnd
