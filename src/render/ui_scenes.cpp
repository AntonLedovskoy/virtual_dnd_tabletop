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

auto SceneRowAt(SDL_Renderer* renderer, TextRenderer* text,
                const std::vector<Scene>& scenes, std::size_t selected,
                float px, float py) -> std::size_t {
  if (renderer == nullptr || text == nullptr || scenes.empty()) {
    return kNoScene;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return kNoScene;
  }
  const float x = (static_cast<float>(window_width) - kScenesPanelWidth) / 2.0F;
  const float y =
      (static_cast<float>(window_height) - kScenesPanelHeight) / 2.0F;
  if (px < x || px > x + kScenesPanelWidth || py < y ||
      py > y + kScenesPanelHeight) {
    return kNoScene;
  }
  std::size_t first = 0;
  if (scenes.size() > kVisibleSceneRows) {
    first = selected > kVisibleSceneRows / 2
                ? selected - (kVisibleSceneRows / 2)
                : 0;
    first = std::min(first, scenes.size() - kVisibleSceneRows);
  }
  const float rows_top = y + 18.0F + text->LineHeight() + 10.0F;
  const float row_height =
      (text->LineHeight() + 2.0F) + (text->LineHeight() + 6.0F);
  const float rows_bottom = y + kScenesPanelHeight - 56.0F;
  if (py < rows_top || py >= rows_bottom) {
    return kNoScene;
  }
  const auto row = static_cast<std::size_t>((py - rows_top) / row_height);
  if (row >= kVisibleSceneRows) {
    return kNoScene;
  }
  const std::size_t index = first + row;
  return index < scenes.size() ? index : kNoScene;
}



auto DrawScenesPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Scene>& scenes, std::size_t active,
                     std::size_t selected, const std::string& edit_label,
                     const std::string& edit_text, const std::string& status,
                     std::string_view hint) -> void {
  if (renderer == nullptr || text == nullptr || scenes.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = kScenesPanelWidth;
  constexpr float height = kScenesPanelHeight;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 30.0F;
  const auto content_width = width - 60.0F;
  auto cursor_y = y + 18.0F;
  text->Draw(std::string(strings::kScenesTitle), left, cursor_y, kAuthorText,
             content_width);
  cursor_y += text->LineHeight() + 10.0F;

  // Окно прокрутки держит выбранную сцену в середине списка.
  std::size_t first = 0;
  if (scenes.size() > kVisibleSceneRows) {
    first = selected > kVisibleSceneRows / 2
                ? selected - (kVisibleSceneRows / 2)
                : 0;
    first = std::min(first, scenes.size() - kVisibleSceneRows);
  }
  const float name_step = text->LineHeight() + 2.0F;
  const float note_step = text->LineHeight() + 6.0F;
  for (std::size_t row = 0; row < kVisibleSceneRows; ++row) {
    const std::size_t index = first + row;
    if (index >= scenes.size()) {
      break;
    }
    const Scene& scene = scenes[index];
    const bool is_active = index == active;
    const bool is_selected = index == selected;
    const std::string line = std::to_string(index + 1) +
                             (is_active ? ". * " : ".   ") +
                             (is_selected ? "> " : "  ") + scene.name;
    text->Draw(line, left, cursor_y, is_selected ? kAuthorText : kLogText,
               content_width);
    cursor_y += name_step;
    if (!scene.note.empty()) {
      text->Draw("    " + scene.note, left, cursor_y, kHintText, content_width);
    }
    cursor_y += note_step;
  }
  const float bottom_y = y + height - 56.0F;
  if (!edit_label.empty()) {
    text->Draw(edit_label + edit_text + "_", left, bottom_y, kInputText,
               content_width);
    if (!status.empty()) {
      text->Draw(status, left, bottom_y + text->LineHeight() + 2.0F, kErrorText,
                 content_width);
    }
  } else if (!status.empty()) {
    text->Draw(status, left, bottom_y, kErrorText, content_width);
  } else {
    text->DrawWrapped(hint, left, bottom_y, kHintText, content_width);
  }
}

}  // namespace dnd
