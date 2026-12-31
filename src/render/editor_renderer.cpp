#include "render/editor_renderer.h"

#include <string>
#include <string_view>

#include "app/strings.h"
#include "render/shape_renderer.h"
#include "render/text_field.h"
#include "render/text_renderer.h"

namespace dnd {
namespace {

constexpr SDL_Color kPanelBackground{
    .r = 0x0c, .g = 0x0c, .b = 0x12, .a = 0xd0};
constexpr SDL_Color kPanelBorder{
    .r = 0x3a, .g = 0x3a, .b = 0x48, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kTitleText{
    .r = 0x9c, .g = 0xc8, .b = 0xff, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kText{
    .r = 0xdc, .g = 0xdc, .b = 0xe4, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kHint{
    .r = 0x80, .g = 0x80, .b = 0x90, .a = SDL_ALPHA_OPAQUE};

constexpr int kPanelX = 12;
constexpr int kPanelY = 12;
constexpr int kPanelWidth = 350;
// Высота с запасом: обёрнутые подсказки клавиш занимают больше строк, чем
// фиксированная высота прежних версий, и последняя строка уходила за рамку.
constexpr int kPanelHeight = 580;
constexpr int kPadding = 12;

auto BrushLabel(EditorBrush brush) -> std::string_view {
  switch (brush) {
    case EditorBrush::kWall:
      return strings::kBrushWall;
    case EditorBrush::kFloor:
      return strings::kBrushFloor;
    case EditorBrush::kTree:
      return strings::kBrushTree;
    case EditorBrush::kWater:
      return strings::kBrushWater;
    case EditorBrush::kPit:
      return strings::kBrushPit;
    case EditorBrush::kLava:
      return strings::kBrushLava;
    case EditorBrush::kRoad:
      return strings::kBrushRoad;
    case EditorBrush::kSwamp:
      return strings::kBrushSwamp;
    case EditorBrush::kBrush:
      return strings::kBrushBrush;
    case EditorBrush::kSnow:
      return strings::kBrushSnow;
    case EditorBrush::kMud:
      return strings::kBrushMud;
    case EditorBrush::kLight:
      return strings::kBrushLight;
    case EditorBrush::kObscurement:
      return strings::kBrushObscurement;
    case EditorBrush::kLightClear:
      return strings::kBrushLightClear;
  }
  return strings::kBrushWall;
}

}  // namespace

auto EditorPanelBounds() -> SDL_FRect {
  return SDL_FRect{.x = static_cast<float>(kPanelX),
                   .y = static_cast<float>(kPanelY),
                   .w = static_cast<float>(kPanelWidth),
                   .h = static_cast<float>(kPanelHeight)};
}

auto DrawEditorPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const GameSnapshot& scene, EditorBrush brush,
                     std::size_t scene_index, std::size_t scene_count,
                     const std::string& scene_name, const std::string& status,
                     std::uint32_t selected_id, const std::string& edit_label,
                     TextFieldState* edit_field, TextFieldCache& cache,
                     double now) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  const SDL_FRect panel = EditorPanelBounds();
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = static_cast<float>(kPanelX + kPadding);
  const auto max_text_width = static_cast<float>(kPanelWidth - (2 * kPadding));
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  auto y = static_cast<float>(kPanelY + kPadding);

  text->Draw(std::string(strings::kEditorTitle), text_x, y, kTitleText,
             max_text_width);
  y += static_cast<float>(line_height);
  const std::string map_name =
      scene_name.empty() ? std::string(strings::kEditorNoMap) : scene_name;
  std::string map_line = std::string(strings::kEditorMap) + ": " + map_name;
  if (scene_count > 0) {
    map_line += "   " + std::to_string(scene_index + 1) + " " +
                std::string(strings::kEditorMapOf) + " " +
                std::to_string(scene_count);
  }
  text->Draw(map_line, text_x, y, kTitleText, max_text_width);
  y += static_cast<float>(line_height);
  y = text->DrawWrapped(std::string(strings::kEditorDescription), text_x, y,
                        kHint, max_text_width) +
      8.0F;

  const std::string size = std::string(strings::kEditorSize) + ": " +
                           std::to_string(scene.map.Width()) + " x " +
                           std::to_string(scene.map.Height());
  text->Draw(size, text_x, y, kText, max_text_width);
  y += static_cast<float>(line_height);
  text->Draw(std::string(strings::kEditorSizeHint), text_x, y, kHint,
             max_text_width);
  y += static_cast<float>(line_height);

  std::string token_line = "Токенов: " + std::to_string(scene.tokens.size());
  for (const Token& token : scene.tokens) {
    if (token.id == selected_id) {
      token_line += "   выбран: " + token.name;
      break;
    }
  }
  text->Draw(token_line, text_x, y, kText, max_text_width);
  y += static_cast<float>(line_height);

  const std::string brush_line = std::string(strings::kEditorBrush) + ": " +
                                 std::string(BrushLabel(brush));
  text->Draw(brush_line, text_x, y, kTitleText, max_text_width);
  y += static_cast<float>(line_height) + 8.0F;

  y = text->DrawWrapped(std::string(strings::kEditorMouseHint), text_x, y,
                        kHint, max_text_width) +
      6.0F;
  y = text->DrawWrapped(std::string(strings::kEditorKeyHint), text_x, y, kHint,
                        max_text_width) +
      6.0F;

  if (!edit_label.empty() && edit_field != nullptr) {
    // Поле переименования — общий виджет поля ввода: подпись сверху, рамка
    // фокуса, каретка, выделение, прокрутка и IME композиции.
    y += 20.0F;
    const SDL_FRect field_rect{
        .x = text_x,
        .y = y,
        .w = max_text_width,
        .h = text->LineHeight() + 8.0F,
    };
    DrawFieldWidget(
        renderer, text, cache, field_rect, edit_field, {}, now,
        TextFieldWidgetOptions{.label = edit_label, .label_offset = 20.0F});
    y += field_rect.h + 6.0F;
    if (!status.empty()) {
      text->DrawWrapped(status, text_x, y, kHint, max_text_width);
    }
  } else if (!status.empty()) {
    text->DrawWrapped(status, text_x, y, kTitleText, max_text_width);
  }
}

auto DrawEditorInspector(SDL_Renderer* renderer, TextRenderer* text,
                         const EditorInspectorView& view) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  constexpr int inspector_x = 380;
  constexpr int inspector_y = 12;
  constexpr int inspector_width = 380;
  constexpr int inspector_padding = 12;
  const int line_height = static_cast<int>(text->LineHeight()) + 2;
  const auto height = static_cast<float>(
      (inspector_padding * 2) +
      (line_height * static_cast<int>(view.fields.size() + 3)));
  const SDL_FRect panel{
      .x = static_cast<float>(inspector_x),
      .y = static_cast<float>(inspector_y),
      .w = static_cast<float>(inspector_width),
      .h = height,
  };
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = static_cast<float>(inspector_x + inspector_padding);
  const auto max_text_width =
      static_cast<float>(inspector_width - (2 * inspector_padding));
  auto y = static_cast<float>(inspector_y + inspector_padding);
  text->Draw(std::string(strings::kInspectorTitle) + " (" +
                 std::to_string(view.cell.x) + ", " +
                 std::to_string(view.cell.y) + ")",
             text_x, y, kTitleText, max_text_width);
  y += static_cast<float>(line_height);
  for (std::size_t index = 0; index < view.fields.size(); ++index) {
    const bool active = std::cmp_equal(index, view.active);
    text->Draw(view.fields[index].first + ": " + view.fields[index].second,
               text_x, y, active ? kTitleText : kText, max_text_width);
    y += static_cast<float>(line_height);
  }
  text->DrawWrapped(std::string(strings::kInspectorHint), text_x, y, kHint,
                    max_text_width);
}

}  // namespace dnd
