#pragma once

#include <SDL3/SDL.h>

namespace dnd {

// Радиусы виджетов: общие токены, чтобы панель, поле и кнопка выглядели
// одной семьёй. Сглаживание держится на любом размере — см. ниже.
inline constexpr float kPanelRadius = 10.0F;

inline constexpr float kFieldRadius = 6.0F;

inline constexpr float kButtonRadius = 8.0F;

inline constexpr float kChipRadius = 4.0F;
// Толщина рамки виджета и размах тени по умолчанию.
inline constexpr float kShapeBorder = 1.0F;

inline constexpr float kShadowSpread = 8.0F;

// Скруглённый прямоугольник рисуется запечённой SDF-текстурой через 9-grid:
// углы не масштабируются, поэтому сглаживание не зависит от размера виджета
// и от логического масштаба интерфейса. Если текстуру создать не удалось,
// рисуется обычный прямоугольник — панель не должна пропадать.
auto FillRoundedRect(SDL_Renderer* renderer, const SDL_FRect& rect,
                     float radius, SDL_Color color) -> void;

// Рамка внутри прямоугольника: кольцо между внешним и внутренним контуром,
// background не трогает.
auto StrokeRoundedRect(SDL_Renderer* renderer, const SDL_FRect& rect,
                       float radius, float border, SDL_Color color) -> void;

// Фон и рамка одной панели: раньше это была пара SDL_RenderFillRect и
// SDL_RenderRect с двумя SetDrawColor.
auto FillRoundedRectWithBorder(SDL_Renderer* renderer, const SDL_FRect& rect,
                               float radius, float border, SDL_Color fill,
                               SDL_Color border_color) -> void;

// Мягкая тень под прямоугольником: выходит за его границы на spread.
auto FillRoundedShadow(SDL_Renderer* renderer, const SDL_FRect& rect,
                       float radius, float spread, SDL_Color color) -> void;

// Освобождает кэш SDF-тайлов и шейдерное состояние. Звать до
// SDL_DestroyRenderer: текстуры и состояния принадлежат рендереру.
auto ReleaseShapeTextures() -> void;

// Шейдерный путь отрисовки фигур: включается, когда на рендерере поднялся
// SDF-шейдер (render/shape_shader.h). Пока выключен, работают запечённые тайлы,
// а без них — обычные прямоугольники.
auto SetShapeShaderEnabled(bool enabled) -> void;

auto ShapeShaderEnabled() -> bool;

// Панель интерфейса: скругление и рамка одним вызовом. Заменяет пару
// fill+rect, поэтому её и зовут все Draw*-функции.
inline auto DrawPanelBox(SDL_Renderer* renderer, const SDL_FRect& rect,
                         SDL_Color fill, SDL_Color border,
                         float radius = kPanelRadius) -> void {
  FillRoundedRectWithBorder(renderer, rect, radius, kShapeBorder, fill, border);
}

}  // namespace dnd
