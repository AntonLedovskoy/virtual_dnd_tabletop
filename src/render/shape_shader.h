#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

namespace dnd {

// Фигура, которую рисует SDF-шейдер. Числа совпадают с режимом в юниформах
// шейдера (src/render/shaders/rounded_rect.frag).
enum class ShapeMode : std::uint8_t {
  kFill = 0,
  kBorder = 1,
  kShadow = 2,
  kCircle = 3,
  kCircleBorder = 4,
  kCircleShadow = 5,
};

// Поднимает SDF-шейдер на GPU-бэкенде рендерера. Возвращает false, если
// рендерер не связан с SDL_GPU (d3d11/opengl) или шейдер не был собран
// (нет glslangValidator на машине сборки) — тогда остаются запечённые тайлы.
auto InitShapeShader(SDL_Renderer* renderer) -> bool;

// Готов ли шейдерный путь: нужен до любой попытки рисования.
auto ShapeShaderReady() -> bool;

// Освобождает состояние и текстуру. Звать до SDL_DestroyRenderer.
auto ReleaseShapeShader() -> void;

// Одна фигура: квад rect целиком, внутри него — скруглённый прямоугольник,
// сжатый на inset с каждой стороны (для тени это и есть размах размытия).
// inset = 0 и mode = kFill дают обычную заливку со скруглением.
// Круги (kCircle/kCircleBorder/kCircleShadow) считают расстояние до центра
// квада и radius берут как радиус круга; для тени rect уже расширен на inset.
auto DrawShapeShader(SDL_Renderer* renderer, const SDL_FRect& rect,
                     ShapeMode mode, float radius, float border, float inset,
                     SDL_Color color) -> bool;

// То же, но фигуру рисует текстура (белый 1x1 заменяется на неё). Нужно
// круглому портрету токена: маска-круг умножает альфу текстуры, и край
// остаётся сглаженным на любом масштабе.
auto DrawShapeShaderTexture(SDL_Renderer* renderer, SDL_Texture* texture,
                            const SDL_FRect& rect, ShapeMode mode, float radius,
                            float border, float inset, SDL_Color color) -> bool;

}  // namespace dnd
