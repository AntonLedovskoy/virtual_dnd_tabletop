#include "render/ui_renderer.h"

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
#include "render/text_renderer.h"

namespace dnd {

#include "render/ui_common.h"

auto RenderSize(SDL_Renderer* renderer, int& width, int& height) -> bool {
  if (renderer == nullptr) {
    return false;
  }
  int logical_width = 0;
  int logical_height = 0;
  SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
  if (SDL_GetRenderLogicalPresentation(renderer, &logical_width,
                                       &logical_height, &mode) &&
      mode != SDL_LOGICAL_PRESENTATION_DISABLED && logical_width > 0 &&
      logical_height > 0) {
    width = logical_width;
    height = logical_height;
    return true;
  }
  return SDL_GetRenderOutputSize(renderer, &width, &height);
}


auto DrawConnectionBanner(SDL_Renderer* renderer, TextRenderer* text,
                          std::string_view message) -> void {
  if (renderer == nullptr || text == nullptr || message.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 520.0F;
  constexpr float padding = 12.0F;
  const float height = text->LineHeight() + (2.0F * padding);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = 72.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  // Красная рамка: это не подсказка, а предупреждение о потере связи.
  SetDrawColor(
      renderer,
      SDL_Color{.r = 0xd0, .g = 0x50, .b = 0x50, .a = SDL_ALPHA_OPAQUE});
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
  text->DrawCentered(
      message, panel,
      SDL_Color{.r = 0xff, .g = 0xd0, .b = 0xd0, .a = SDL_ALPHA_OPAQUE});
}


auto DrawHelpPanel(SDL_Renderer* renderer, TextRenderer* text, bool is_dm)
    -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const std::span<const std::string_view> role_lines =
      is_dm ? std::span<const std::string_view>(strings::kHelpDm)
            : std::span<const std::string_view>(strings::kHelpPlayer);
  const std::size_t rows =
      std::max(strings::kHelpCommon.size(), role_lines.size());

  constexpr float padding = 24.0F;
  constexpr float column_gap = 28.0F;
  const float line_height = text->LineHeight() + 6.0F;
  const float width =
      std::clamp(static_cast<float>(window_width) - 40.0F, 520.0F, 980.0F);
  const float height =
      (2.0F * padding) + (line_height * static_cast<float>(rows + 3));
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + padding;
  const float column_width = (width - (2.0F * padding) - column_gap) / 2.0F;
  const float right = left + column_width + column_gap;
  float top = y + padding;
  text->Draw(strings::kHelpTitle, left, top, kInputText,
             width - (2.0F * padding));
  top += line_height;
  text->Draw(strings::kHelpCommonTitle, left, top, kAuthorText, column_width);
  text->Draw(is_dm ? strings::kHelpDmTitle : strings::kHelpPlayerTitle, right,
             top, kAuthorText, column_width);
  top += line_height;
  for (std::size_t i = 0; i < rows; ++i) {
    const float row_y = top + (static_cast<float>(i) * line_height);
    if (i < strings::kHelpCommon.size()) {
      text->Draw(std::string("• ") + std::string(strings::kHelpCommon[i]), left,
                 row_y, kLogText, column_width);
    }
    if (i < role_lines.size()) {
      text->Draw(std::string("• ") + std::string(role_lines[i]), right, row_y,
                 kLogText, column_width);
    }
  }
  const float hint_y = y + height - padding - line_height;
  text->Draw(strings::kHelpClose, left, hint_y, kHintText,
             width - (2.0F * padding));
}


auto DrawExitToMenuPanel(SDL_Renderer* renderer, TextRenderer* text,
                         bool is_host) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float padding = 24.0F;
  constexpr float gap = 10.0F;
  const float width =
      std::min(560.0F, static_cast<float>(window_width) - 40.0F);
  const float content_width = width - (2.0F * padding);
  const std::string_view message =
      is_host ? strings::kExitMenuHost : strings::kExitMenuClient;
  const float line_height = text->LineHeight();
  const float message_height = text->Measure(message, content_width).height;
  const float height =
      (2.0F * padding) + (2.0F * line_height) + message_height + (2.0F * gap);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + padding;
  float top = y + padding;
  text->Draw(strings::kExitMenuTitle, left, top, kInputText, content_width);
  top += line_height + gap;
  top = text->DrawWrapped(message, left, top, kLogText, content_width);
  top += gap;
  text->Draw(strings::kExitMenuHint, left, top, kHintText, content_width);
}

}  // namespace dnd
