#include "render/button.h"

#include <string>

#include "render/shape_renderer.h"
#include "render/text_renderer.h"

namespace dnd {
namespace {

// Палитра кнопок — та же семья, что у панелей и полей меню (menu_renderer).
constexpr SDL_Color kButtonIdleFill{
    .r = 0x0c,
    .g = 0x0c,
    .b = 0x12,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonHoverFill{
    .r = 0x26,
    .g = 0x26,
    .b = 0x32,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonPressedFill{
    .r = 0x1e,
    .g = 0x1e,
    .b = 0x28,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonDisabledFill{
    .r = 0x32,
    .g = 0x32,
    .b = 0x40,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonActiveFill{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonActivePressedFill{
    .r = 0x46,
    .g = 0x86,
    .b = 0xe0,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonBorder{
    .r = 0x3a,
    .g = 0x3a,
    .b = 0x48,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonActiveBorder{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonText{
    .r = 0xff,
    .g = 0xff,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonIdleText{
    .r = 0xdc,
    .g = 0xdc,
    .b = 0xe4,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kButtonDisabledText{
    .r = 0x80,
    .g = 0x80,
    .b = 0x90,
    .a = SDL_ALPHA_OPAQUE,
};

// Рамка одна для всех видов; активная вкладка и hover красят её цветом
// активного состояния.
auto BorderColor(ButtonVisual visual, bool selected) -> SDL_Color {
  if (selected || visual == ButtonVisual::kHover ||
      visual == ButtonVisual::kPressed) {
    return kButtonActiveBorder;
  }
  return kButtonBorder;
}

auto TextColor(ButtonVisual visual, bool selected) -> SDL_Color {
  if (visual == ButtonVisual::kDisabled) {
    return kButtonDisabledText;
  }
  return selected ? kButtonText : kButtonIdleText;
}

}  // namespace

auto ButtonBoxFor(ButtonVisual visual, bool selected) -> ButtonBox {
  SDL_Color fill = selected ? kButtonActiveFill : kButtonIdleFill;
  switch (visual) {
    case ButtonVisual::kDisabled:
      fill = kButtonDisabledFill;
      break;
    case ButtonVisual::kHover:
      fill = selected ? kButtonActiveFill : kButtonHoverFill;
      break;
    case ButtonVisual::kPressed:
      fill = selected ? kButtonActivePressedFill : kButtonPressedFill;
      break;
    case ButtonVisual::kPressedOutside:
      // Жест отменён: кнопка выглядит как в покое.
      fill = selected ? kButtonActiveFill : kButtonIdleFill;
      break;
    case ButtonVisual::kIdle:
      break;
  }
  return ButtonBox{.fill = fill, .border = BorderColor(visual, selected)};
}

auto DrawButton(SDL_Renderer* renderer, TextRenderer* text,
                const SDL_FRect& rect, std::string_view label,
                ButtonVisual visual, bool selected, bool focused) -> void {
  if (renderer == nullptr || text == nullptr || rect.w <= 0.0F ||
      rect.h <= 0.0F) {
    return;
  }
  const ButtonBox box = ButtonBoxFor(visual, selected);
  DrawPanelBox(renderer, rect, box.fill, box.border, kButtonRadius);
  // «Продавленная» кнопка: подпись сдвигается на пиксель вниз-вправо.
  const bool pressed = visual == ButtonVisual::kPressed;
  const SDL_FRect label_rect{
      .x = rect.x + (pressed ? 1.0F : 0.0F),
      .y = rect.y + (pressed ? 1.0F : 0.0F),
      .w = rect.w,
      .h = rect.h,
  };
  text->DrawCentered(label, label_rect, TextColor(visual, selected));
  if (focused) {
    // Кольцо фокуса вне рамки: виджет, который заберёт Enter/Space.
    const SDL_FRect ring{
        .x = rect.x - 2.0F,
        .y = rect.y - 2.0F,
        .w = rect.w + 4.0F,
        .h = rect.h + 4.0F,
    };
    StrokeRoundedRect(renderer, ring, kButtonRadius + 2.0F, 2.0F,
                      kButtonActiveBorder);
  }
}

}  // namespace dnd
