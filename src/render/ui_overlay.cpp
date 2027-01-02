#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <system_error>

#include "app/strings.h"
#include "core/abilities.h"
#include "core/attack.h"
#include "core/conditions.h"
#include "core/exit_dialog.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/snapshot.h"
#include "core/spell.h"
#include "core/units.h"
#include "render/button.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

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
  // Красная рамка: это не подсказка, а предупреждение о потере связи.
  DrawPanelBox(
      renderer, panel, kPanelBackground,
      SDL_Color{.r = 0xd0, .g = 0x50, .b = 0x50, .a = SDL_ALPHA_OPAQUE});
  text->DrawCentered(
      message, panel,
      SDL_Color{.r = 0xff, .g = 0xd0, .b = 0xd0, .a = SDL_ALPHA_OPAQUE});
}

namespace {

// Раскладка панели справки: одна геометрия для отрисовки и клика мимо.
struct HelpPanelLayout {
  SDL_FRect panel{};
  float line_height = 0.0F;
  float padding = 24.0F;
  float column_gap = 28.0F;
};

constexpr float kHelpPadding = 24.0F;
constexpr float kHelpColumnGap = 28.0F;

auto ComputeHelpPanelLayout(int window_width, int window_height,
                            const TextRenderer* text, bool is_dm)
    -> HelpPanelLayout {
  const std::span<const std::string_view> role_lines =
      is_dm ? std::span<const std::string_view>(strings::kHelpDm)
            : std::span<const std::string_view>(strings::kHelpPlayer);
  const std::size_t rows =
      std::max(strings::kHelpCommon.size(), role_lines.size());
  HelpPanelLayout layout;
  layout.line_height = text->LineHeight() + 6.0F;
  layout.padding = kHelpPadding;
  layout.column_gap = kHelpColumnGap;
  const float width =
      std::clamp(static_cast<float>(window_width) - 40.0F, 520.0F, 980.0F);
  const float height = (2.0F * kHelpPadding) +
                       (layout.line_height * static_cast<float>(rows + 3));
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  layout.panel = SDL_FRect{x, y, width, height};
  return layout;
}

}  // namespace

auto HelpPanelBounds(SDL_Renderer* renderer, const TextRenderer* text,
                     bool is_dm) -> SDL_FRect {
  if (renderer == nullptr || text == nullptr) {
    return SDL_FRect{};
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return SDL_FRect{};
  }
  return ComputeHelpPanelLayout(window_width, window_height, text, is_dm).panel;
}

auto DrawHelpPanel(SDL_Renderer* renderer, TextRenderer* text, bool is_dm)
    -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return;
  }
  const HelpPanelLayout layout =
      ComputeHelpPanelLayout(window_width, window_height, text, is_dm);
  const SDL_FRect panel = layout.panel;
  const float line_height = layout.line_height;
  const float padding = layout.padding;
  const float column_gap = layout.column_gap;
  const std::span<const std::string_view> role_lines =
      is_dm ? std::span<const std::string_view>(strings::kHelpDm)
            : std::span<const std::string_view>(strings::kHelpPlayer);
  const std::size_t rows =
      std::max(strings::kHelpCommon.size(), role_lines.size());
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = panel.x + padding;
  const float column_width = (panel.w - (2.0F * padding) - column_gap) / 2.0F;
  const float right = left + column_width + column_gap;
  float top = panel.y + padding;
  text->Draw(strings::kHelpTitle, left, top, kInputText,
             panel.w - (2.0F * padding));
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
  const float hint_y = panel.y + panel.h - padding - line_height;
  text->Draw(strings::kHelpClose, left, hint_y, kHintText,
             panel.w - (2.0F * padding));
}

auto ComputeExitDialogLayout(SDL_Renderer* renderer, TextRenderer* text,
                             bool is_host) -> std::optional<ExitDialogLayout> {
  if (renderer == nullptr || text == nullptr) {
    return std::nullopt;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return std::nullopt;
  }
  constexpr float padding = 24.0F;
  constexpr float gap = 10.0F;
  constexpr float button_gap = 12.0F;
  constexpr float button_height = 40.0F;
  const float width =
      std::min(560.0F, static_cast<float>(window_width) - 40.0F);
  const float content_width = width - (2.0F * padding);
  const std::string_view message =
      is_host ? strings::kExitMenuHost : strings::kExitMenuClient;
  const float line_height = text->LineHeight();
  const float message_height = text->Measure(message, content_width).height;
  // Заголовок, сообщение и ряд из двух кнопок вместо прежней подсказки.
  const float height = (2.0F * padding) + line_height + gap + message_height +
                       gap + button_height;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const float button_width = (content_width - button_gap) / 2.0F;
  const float button_y = y + height - padding - button_height;
  ExitDialogLayout layout{};
  layout.panel = SDL_FRect{x, y, width, height};
  layout.exit_button =
      SDL_FRect{x + padding, button_y, button_width, button_height};
  layout.stay_button = SDL_FRect{
      x + padding + button_width + button_gap,
      button_y,
      button_width,
      button_height,
  };
  return layout;
}

auto ExitDialogHitTest(const ExitDialogLayout& layout, float px, float py)
    -> ExitDialogButton {
  const auto inside = [px, py](const SDL_FRect& rect) -> bool {
    return px >= rect.x && py >= rect.y && px < rect.x + rect.w &&
           py < rect.y + rect.h;
  };
  if (inside(layout.exit_button)) {
    return ExitDialogButton::kExit;
  }
  if (inside(layout.stay_button)) {
    return ExitDialogButton::kStay;
  }
  return ExitDialogButton::kNone;
}

auto DrawExitToMenuPanel(SDL_Renderer* renderer, TextRenderer* text,
                         bool is_host, const ExitDialogState& dialog) -> void {
  const std::optional<ExitDialogLayout> layout =
      ComputeExitDialogLayout(renderer, text, is_host);
  if (!layout.has_value() || renderer == nullptr || text == nullptr) {
    return;
  }
  constexpr float padding = 24.0F;
  constexpr float gap = 10.0F;
  const SDL_FRect& panel = layout->panel;
  const float content_width = panel.w - (2.0F * padding);
  const float line_height = text->LineHeight();
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = panel.x + padding;
  float top = panel.y + padding;
  text->Draw(strings::kExitMenuTitle, left, top, kInputText, content_width);
  top += line_height + gap;
  text->DrawWrapped(is_host ? strings::kExitMenuHost : strings::kExitMenuClient,
                    left, top, kLogText, content_width);
  const auto draw_button = [&](const SDL_FRect& rect, std::string_view label,
                               ExitDialogButton which) -> void {
    const ButtonState& button = dialog.Button(which);
    DrawButton(renderer, text, rect, label, button.Visual(), false,
               button.Focused());
  };
  draw_button(layout->exit_button, strings::kExitMenuExit,
              ExitDialogButton::kExit);
  draw_button(layout->stay_button, strings::kExitMenuStay,
              ExitDialogButton::kStay);
}

}  // namespace dnd
