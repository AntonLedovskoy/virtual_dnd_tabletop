#include "render/shape_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

#include "render/shape_shader.h"

namespace dnd {
namespace {

// Виды запекаемых фигур: заливка, рамка и тень различаются генерацией
// альфы, геометрия 9-grid у них общая.
enum class ShapeKind : std::uint8_t { kFill = 0, kBorder = 1, kShadow = 2 };

// Полупрозрачная кромка шириной в один пиксель текстуры: этого хватает,
// чтобы скругление не выглядело ступеньками.
constexpr float kEdgeSoftness = 1.0F;

// Прямая полоса в середине текстуры. Без неё центральная доля 9-grid была бы
// нулевой ширины, и середина виджета осталась бы незаполненной.
constexpr int kCenterBand = 4;

// Шейдерный путь включается из App после создания рендерера: если SDL_GPU
// недоступен, работают запечённые тайлы, и поведение не меняется.
bool g_use_shader = false;

struct ShapeSpec {
  int kind = static_cast<int>(ShapeKind::kFill);
  int radius = 1;
  // Толщина рамки или размах тени; для заливки не используется.
  int border = 0;
};

struct ShapeTexture {
  SDL_Texture* texture = nullptr;
  // Сторона угловой доли в текстуре: 9-grid не масштабирует её, поэтому
  // сглаживание угла сохраняется на любом размере виджета.
  int slice = 0;
};

// Поле вокруг фигуры внутри текстуры: у тени это размах размытия, у заливки
// и рамки ноль.
auto ShapePad(const ShapeSpec& spec) -> int {
  return spec.kind == static_cast<int>(ShapeKind::kShadow) ? spec.border : 0;
}

// Знаковое расстояние до скруглённого прямоугольника: < 0 внутри.
auto RoundedDistance(float x, float y, float left, float top, float width,
                     float height, float radius) -> float {
  const float half_width = width / 2.0F;
  const float half_height = height / 2.0F;
  const float center_x = left + half_width;
  const float center_y = top + half_height;
  const float inner_width = std::max(0.0F, half_width - radius);
  const float inner_height = std::max(0.0F, half_height - radius);
  const float qx = std::abs(x - center_x) - inner_width;
  const float qy = std::abs(y - center_y) - inner_height;
  const float outer = std::hypot(std::max(qx, 0.0F), std::max(qy, 0.0F));
  return outer + std::min(std::max(qx, qy), 0.0F) - radius;
}

auto Coverage(float distance) -> float {
  return std::clamp((kEdgeSoftness / 2.0F) - distance, 0.0F, 1.0F);
}

auto ToAlpha(float coverage) -> std::uint8_t {
  return static_cast<std::uint8_t>(
      std::lround(std::clamp(coverage, 0.0F, 1.0F) * 255.0F));
}

// Сторона текстуры: две угловые доли и прямая полоса между ними.
auto TextureSide(const ShapeSpec& spec) -> int {
  return (2 * (spec.radius + ShapePad(spec))) + kCenterBand;
}

auto ShadowAlpha(float distance, int spread) -> float {
  if (distance <= 0.0F) {
    return 1.0F;
  }
  const float falloff =
      std::clamp(1.0F - (distance / static_cast<float>(spread)), 0.0F, 1.0F);
  // Квадрат даёт плавный край без резкой границы «плашки» под панелью.
  return falloff * falloff;
}

auto PixelAlpha(const ShapeSpec& spec, float x, float y, int side) -> float {
  const auto width = static_cast<float>(side);
  switch (static_cast<ShapeKind>(spec.kind)) {
    case ShapeKind::kFill:
      return Coverage(RoundedDistance(x, y, 0.0F, 0.0F, width, width,
                                      static_cast<float>(spec.radius)));
    case ShapeKind::kBorder: {
      const auto border = static_cast<float>(spec.border);
      const float outer = Coverage(RoundedDistance(
          x, y, 0.0F, 0.0F, width, width, static_cast<float>(spec.radius)));
      const float inner_radius =
          std::max(0.0F, static_cast<float>(spec.radius) - border);
      const float inner =
          Coverage(RoundedDistance(x, y, border, border, width - (2 * border),
                                   width - (2 * border), inner_radius));
      return std::max(0.0F, outer - inner);
    }
    case ShapeKind::kShadow: {
      // Фигура сжата на spread: тень рисуется в прямоугольник, расширенный
      // на столько же.
      const auto spread = static_cast<float>(spec.border);
      const float distance = RoundedDistance(
          x, y, spread, spread, width - (2 * spread), width - (2 * spread),
          static_cast<float>(spec.radius));
      return ShadowAlpha(distance, spec.border);
    }
  }
  return 0.0F;
}

auto BuildTexture(SDL_Renderer* renderer, const ShapeSpec& spec)
    -> ShapeTexture {
  const int side = TextureSide(spec);
  const auto pixel_count = static_cast<std::size_t>(side) * side * 4U;
  std::vector<std::uint8_t> pixels(pixel_count, 0U);
  for (int y = 0; y < side; ++y) {
    for (int x = 0; x < side; ++x) {
      const float px = static_cast<float>(x) + 0.5F;
      const float py = static_cast<float>(y) + 0.5F;
      const float alpha = PixelAlpha(spec, px, py, side);
      if (alpha <= 0.0F) {
        continue;
      }
      const auto offset =
          ((static_cast<std::size_t>(y) * side) + static_cast<std::size_t>(x)) *
          4U;
      // RGB белый: цвет задаётся модификатором текстуры при рисовании.
      pixels[offset] = 0xffU;
      pixels[offset + 1U] = 0xffU;
      pixels[offset + 2U] = 0xffU;
      pixels[offset + 3U] = ToAlpha(alpha);
    }
  }
  ShapeTexture shape;
  // Угловая доля — радиус плюс поле: сама дуга растяжению не подлежит.
  shape.slice = spec.radius + ShapePad(spec);
  shape.texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                    SDL_TEXTUREACCESS_STATIC, side, side);
  if (shape.texture == nullptr) {
    return {};
  }
  if (!SDL_UpdateTexture(shape.texture, nullptr, pixels.data(), side * 4) ||
      !SDL_SetTextureBlendMode(shape.texture, SDL_BLENDMODE_BLEND)) {
    SDL_Log("sdf shape texture failed: %s", SDL_GetError());
    SDL_DestroyTexture(shape.texture);
    return {};
  }
  return shape;
}

// Кэш текстур на рендерер. Ключ — вид фигуры и две геометрические величины:
// записей десятки, каждая в пару сотен пикселей по стороне.
class ShapeCache {
 public:
  auto Get(SDL_Renderer* renderer, const ShapeSpec& spec)
      -> const ShapeTexture& {
    if (renderer != renderer_) {
      // Рендерер пересоздали: старые текстуры принадлежали ему.
      Release();
      renderer_ = renderer;
    }
    const Key key{spec.kind, spec.radius, spec.border};
    const auto found = textures_.find(key);
    if (found != textures_.end()) {
      return found->second;
    }
    return textures_.emplace(key, BuildTexture(renderer, spec)).first->second;
  }

  auto Release() -> void {
    for (auto const& entry : textures_) {
      if (entry.second.texture != nullptr) {
        SDL_DestroyTexture(entry.second.texture);
      }
    }
    textures_.clear();
    renderer_ = nullptr;
  }

 private:
  using Key = std::tuple<int, int, int>;

  SDL_Renderer* renderer_ = nullptr;
  std::map<Key, ShapeTexture> textures_;
};

ShapeCache g_shape_cache;

auto FillSharp(SDL_Renderer* renderer, const SDL_FRect& rect, SDL_Color color)
    -> void {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
  SDL_RenderFillRect(renderer, &rect);
}

// Радиус, который влезает в прямоугольник: иначе 9-grid не оставит места
// центральной доле и растянет угол.
auto FitCorner(const SDL_FRect& rect, float radius) -> int {
  const float limit =
      (std::min(rect.w, rect.h) / 2.0F) - static_cast<float>(kEdgeSoftness * 2);
  if (limit < 1.0F) {
    return 0;
  }
  return std::clamp(static_cast<int>(std::lround(radius)), 1,
                    static_cast<int>(std::floor(limit)));
}

auto DrawShape(SDL_Renderer* renderer, const ShapeTexture& shape,
               const SDL_FRect& rect, SDL_Color color) -> bool {
  if (shape.texture == nullptr) {
    return false;
  }
  SDL_SetTextureColorMod(shape.texture, color.r, color.g, color.b);
  SDL_SetTextureAlphaMod(shape.texture, color.a);
  const auto slice = static_cast<float>(shape.slice);
  return SDL_RenderTexture9Grid(renderer, shape.texture, nullptr, slice, slice,
                                slice, slice, 1.0F, &rect);
}

}  // namespace

auto FillRoundedRect(SDL_Renderer* renderer, const SDL_FRect& rect,
                     float radius, SDL_Color color) -> void {
  if (renderer == nullptr || rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  const int corner = FitCorner(rect, radius);
  if (corner == 0) {
    FillSharp(renderer, rect, color);
    return;
  }
  if (g_use_shader &&
      DrawShapeShader(renderer, rect, ShapeMode::kFill,
                      static_cast<float>(corner), 0.0F, 0.0F, color)) {
    return;
  }
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kFill),
      .radius = corner,
      .border = 0,
  };
  if (!DrawShape(renderer, g_shape_cache.Get(renderer, spec), rect, color)) {
    FillSharp(renderer, rect, color);
  }
}

auto StrokeRoundedRect(SDL_Renderer* renderer, const SDL_FRect& rect,
                       float radius, float border, SDL_Color color) -> void {
  if (renderer == nullptr || rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  const int corner = FitCorner(rect, radius);
  if (corner == 0) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderRect(renderer, &rect);
    return;
  }
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kBorder),
      .radius = corner,
      .border = std::clamp(static_cast<int>(std::lround(border)), 1, corner),
  };
  if (g_use_shader &&
      DrawShapeShader(renderer, rect, ShapeMode::kBorder,
                      static_cast<float>(corner),
                      static_cast<float>(spec.border), 0.0F, color)) {
    return;
  }
  if (!DrawShape(renderer, g_shape_cache.Get(renderer, spec), rect, color)) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderRect(renderer, &rect);
  }
}

auto FillRoundedRectWithBorder(SDL_Renderer* renderer, const SDL_FRect& rect,
                               float radius, float border, SDL_Color fill,
                               SDL_Color border_color) -> void {
  FillRoundedRect(renderer, rect, radius, fill);
  StrokeRoundedRect(renderer, rect, radius, border, border_color);
}

auto FillRoundedShadow(SDL_Renderer* renderer, const SDL_FRect& rect,
                       float radius, float spread, SDL_Color color) -> void {
  if (renderer == nullptr || rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  const int spread_px =
      std::clamp(static_cast<int>(std::lround(spread)), 1, 64);
  const float limit =
      (std::min(rect.w, rect.h) / 2.0F) - static_cast<float>(kEdgeSoftness * 2);
  if (limit < 1.0F) {
    return;
  }
  const int corner = std::clamp(static_cast<int>(std::lround(radius)), 1,
                                static_cast<int>(std::floor(limit)));
  const auto offset = static_cast<float>(spread_px);
  const SDL_FRect shadow{
      .x = rect.x - offset,
      .y = rect.y - offset,
      .w = rect.w + (2.0F * offset),
      .h = rect.h + (2.0F * offset),
  };
  if (g_use_shader &&
      DrawShapeShader(renderer, shadow, ShapeMode::kShadow,
                      static_cast<float>(corner), 0.0F, offset, color)) {
    return;
  }
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kShadow),
      .radius = corner,
      .border = spread_px,
  };
  (void)DrawShape(renderer, g_shape_cache.Get(renderer, spec), shadow, color);
}

auto SetShapeShaderEnabled(bool enabled) -> void {
  g_use_shader = enabled && ShapeShaderReady();
}

auto ShapeShaderEnabled() -> bool { return g_use_shader; }

auto ReleaseShapeTextures() -> void {
  ReleaseShapeShader();
  g_use_shader = false;
  g_shape_cache.Release();
}

}  // namespace dnd
