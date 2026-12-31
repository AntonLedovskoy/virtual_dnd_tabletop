#pragma once

#include <SDL3/SDL.h>

#include <string_view>

#include "core/button.h"

namespace dnd {

class TextRenderer;

// Плашка виджета: заливка и рамка. Одна палитра на кнопки меню и на строки
// кампании/партии — они рисуются тем же видом, что и кнопки.
struct ButtonBox {
  SDL_Color fill;
  SDL_Color border;
};

// Плашка по виду кнопки; selected — активная вкладка (заливка kActive).
[[nodiscard]] auto ButtonBoxFor(ButtonVisual visual, bool selected)
    -> ButtonBox;

// Кнопка меню: плашка и подпись по виду машины. selected — вкладка сейчас
// активна, focused — на виджете фокус цепочки Tab (кольцо вне рамки, рисуется
// поверх заливки, поэтому hover его не гасит).
auto DrawButton(SDL_Renderer* renderer, TextRenderer* text,
                const SDL_FRect& rect, std::string_view label,
                ButtonVisual visual, bool selected = false,
                bool focused = false) -> void;

}  // namespace dnd
