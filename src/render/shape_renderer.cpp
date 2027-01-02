#include "render/shape_renderer.h"

#include <algorithm>
#include <array>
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
// альфы, геометрия 9-grid у них общая. Круги — те же три вида, но тайл
// рисуется один в один (9-grid круг растянуть нельзя).
enum class ShapeKind : std::uint8_t {
  kFill = 0,
  kBorder = 1,
  kShadow = 2,
  kCircleFill = 3,
  kCircleBorder = 4,
  kCircleShadow = 5,
};

auto IsCircleShape(ShapeKind kind) -> bool {
  return kind == ShapeKind::kCircleFill || kind == ShapeKind::kCircleBorder ||
         kind == ShapeKind::kCircleShadow;
}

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
  const auto kind = static_cast<ShapeKind>(spec.kind);
  return kind == ShapeKind::kShadow || kind == ShapeKind::kCircleShadow
             ? spec.border
             : 0;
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

// Сторона текстуры: две угловые доли и прямая полоса между ними. Кругу
// прямая полоса не нужна: квадрат под диаметр с запасом в пиксель на
// сглаженную кромку.
auto TextureSide(const ShapeSpec& spec) -> int {
  switch (static_cast<ShapeKind>(spec.kind)) {
    case ShapeKind::kCircleFill:
    case ShapeKind::kCircleBorder:
      return (2 * spec.radius) + 2;
    case ShapeKind::kCircleShadow:
      return 2 * (spec.radius + ShapePad(spec));
    case ShapeKind::kFill:
    case ShapeKind::kBorder:
    case ShapeKind::kShadow:
      break;
  }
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
    case ShapeKind::kCircleFill:
    case ShapeKind::kCircleBorder:
    case ShapeKind::kCircleShadow: {
      // Расстояние до центра квада: круг не зависит от сторон и не режется
      // полем, как скругление с 9-grid.
      const auto radius = static_cast<float>(spec.radius);
      const float distance = std::hypot(x - (width / 2.0F), y - (width / 2.0F));
      if (static_cast<ShapeKind>(spec.kind) == ShapeKind::kCircleFill) {
        return Coverage(distance - radius);
      }
      if (static_cast<ShapeKind>(spec.kind) == ShapeKind::kCircleBorder) {
        const float outer = Coverage(distance - radius);
        const float inner_radius =
            std::max(0.0F, radius - static_cast<float>(spec.border));
        const float inner = Coverage(distance - inner_radius);
        return std::max(0.0F, outer - inner);
      }
      return ShadowAlpha(distance - radius, spec.border);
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
  // Круги рисуются один в один, доля им не нужна.
  shape.slice = IsCircleShape(static_cast<ShapeKind>(spec.kind))
                    ? 0
                    : spec.radius + ShapePad(spec);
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
// записей десятки, каждая в пару сотен пикселей по стороне. Круги ключуются
// целым радиусом: при зуме он меняется, поэтому кэш ограничен — переполнение
// просто чистит его и печёт тайлы заново.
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
    if (textures_.size() >= kMaxTextures) {
      Release();
      renderer_ = renderer;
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

  // Потолок записей: десятки фигур интерфейса плюс несколько радиусов
  // токенов при зуме.
  static constexpr std::size_t kMaxTextures = 256;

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

// Радиус, который влезает в прямоугольник: половина меньшей стороны — это
// капсула (полоска здоровья, бегунок). Центральная доля 9-grid тогда нулевой
// толщины и просто не рисуется: края капсулы собираются из угловых долей.
auto FitCorner(const SDL_FRect& rect, float radius) -> int {
  const float limit = std::min(rect.w, rect.h) / 2.0F;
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

// Круглый тайл рисуется один в один: 9-grid растянул бы дугу в овал.
// side — сторона текстуры (2·r + 2 у заливки и кольца, 2·(r + размах) у тени).
auto DrawCircleTile(SDL_Renderer* renderer, const ShapeTexture& shape,
                    SDL_FPoint center, float side, SDL_Color color) -> bool {
  if (shape.texture == nullptr) {
    return false;
  }
  const SDL_FRect dst{
      center.x - (side / 2.0F),
      center.y - (side / 2.0F),
      side,
      side,
  };
  SDL_SetTextureColorMod(shape.texture, color.r, color.g, color.b);
  SDL_SetTextureAlphaMod(shape.texture, color.a);
  return SDL_RenderTexture(renderer, shape.texture, nullptr, &dst);
}

// Страховка для круга, когда нет ни шейдера, ни запечённой текстуры: веер
// из 48 треугольников (SDL не рисует круги сам).
constexpr int kFanSegments = 48;

constexpr float kFullTurn = 6.28318530718F;

auto ToFColor(SDL_Color color) -> SDL_FColor {
  return SDL_FColor{
      .r = static_cast<float>(color.r) / 255.0F,
      .g = static_cast<float>(color.g) / 255.0F,
      .b = static_cast<float>(color.b) / 255.0F,
      .a = static_cast<float>(color.a) / 255.0F,
  };
}

auto BuildFan(SDL_FPoint center, float radius, SDL_Color color,
              std::array<SDL_Vertex, kFanSegments + 1>& vertices) -> void {
  const SDL_FColor vertex_color = ToFColor(color);
  vertices[0] = SDL_Vertex{
      .position = center,
      .color = vertex_color,
      .tex_coord = SDL_FPoint{.x = 0.5F, .y = 0.5F},
  };
  for (int i = 0; i < kFanSegments; ++i) {
    const float angle =
        kFullTurn * static_cast<float>(i) / static_cast<float>(kFanSegments);
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    vertices[static_cast<std::size_t>(i) + 1] = SDL_Vertex{
        .position =
            SDL_FPoint{
                .x = center.x + (radius * cosine),
                .y = center.y + (radius * sine),
            },
        .color = vertex_color,
        .tex_coord =
            SDL_FPoint{
                .x = 0.5F + (cosine * 0.5F),
                .y = 0.5F + (sine * 0.5F),
            },
    };
  }
}

auto FanIndices()
    -> const std::array<int, static_cast<std::size_t>(kFanSegments) * 3>& {
  static const std::array<int, static_cast<std::size_t>(kFanSegments) * 3>
      indices =
          []()->std::array<int, static_cast<std::size_t>(kFanSegments) * 3> {
    std::array<int, static_cast<std::size_t>(kFanSegments) * 3> built{};
    for (int i = 0; i < kFanSegments; ++i) {
      const auto base = static_cast<std::size_t>(i) * 3;
      built[base] = 0;
      built[base + 1] = i + 1;
      built[base + 2] = ((i + 1) % kFanSegments) + 1;
    }
    return built;
  }
  ();
  return indices;
}

auto DrawCircleFan(SDL_Renderer* renderer, SDL_FPoint center, float radius,
                   SDL_Color color) -> void {
  std::array<SDL_Vertex, kFanSegments + 1> vertices{};
  BuildFan(center, radius, color, vertices);
  const auto& indices = FanIndices();
  SDL_RenderGeometry(renderer, nullptr, vertices.data(),
                     static_cast<int>(vertices.size()), indices.data(),
                     static_cast<int>(indices.size()));
}

// Кольцо веером: полоса между внешним и внутренним радиусом, по два
// треугольника на сегмент.
auto DrawRingFan(SDL_Renderer* renderer, SDL_FPoint center, float outer,
                 float inner, SDL_Color color) -> void {
  constexpr int k_max_vertices = (kFanSegments + 1) * 2;
  std::array<SDL_Vertex, k_max_vertices> vertices{};
  std::array<int, static_cast<std::size_t>(kFanSegments) * 6> indices{};
  const SDL_FColor vertex_color = ToFColor(color);
  for (int i = 0; i <= kFanSegments; ++i) {
    const float angle =
        kFullTurn * static_cast<float>(i) / static_cast<float>(kFanSegments);
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    const auto index = static_cast<std::size_t>(i) * 2;
    vertices[index] = SDL_Vertex{
        .position =
            SDL_FPoint{
                .x = center.x + (outer * cosine),
                .y = center.y + (outer * sine),
            },
        .color = vertex_color,
        .tex_coord = SDL_FPoint{.x = 0.5F, .y = 0.5F},
    };
    vertices[index + 1] = SDL_Vertex{
        .position =
            SDL_FPoint{
                .x = center.x + (inner * cosine),
                .y = center.y + (inner * sine),
            },
        .color = vertex_color,
        .tex_coord = SDL_FPoint{.x = 0.5F, .y = 0.5F},
    };
  }
  for (int i = 0; i < kFanSegments; ++i) {
    const auto base = static_cast<std::size_t>(i) * 6;
    const int outer_now = i * 2;
    const int inner_now = (i * 2) + 1;
    const int outer_next = ((i + 1) % kFanSegments) * 2;
    const int inner_next = (((i + 1) % kFanSegments) * 2) + 1;
    indices[base] = outer_now;
    indices[base + 1] = inner_now;
    indices[base + 2] = outer_next;
    indices[base + 3] = inner_now;
    indices[base + 4] = inner_next;
    indices[base + 5] = outer_next;
  }
  SDL_RenderGeometry(renderer, nullptr, vertices.data(), k_max_vertices,
                     indices.data(), kFanSegments * 6);
}

auto DrawTexturedFan(SDL_Renderer* renderer, SDL_Texture* texture,
                     SDL_FPoint center, float radius) -> void {
  constexpr SDL_Color white{
      .r = 0xff,
      .g = 0xff,
      .b = 0xff,
      .a = SDL_ALPHA_OPAQUE,
  };
  std::array<SDL_Vertex, kFanSegments + 1> vertices{};
  BuildFan(center, radius, white, vertices);
  const auto& indices = FanIndices();
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(renderer, texture, vertices.data(),
                     static_cast<int>(vertices.size()), indices.data(),
                     static_cast<int>(indices.size()));
}

// Радиус тайла — целое число логических пикселей: при зуме он меняется
// каждый кадр, поэтому кэш ключуется целым и не растёт на доли пикселя.
auto CircleRadius(float radius) -> int {
  return std::max(1, static_cast<int>(std::lround(radius)));
}

// Квад шейдерного круга: на пиксель шире диаметра с каждой стороны. Иначе
// квад обрезал бы внешнюю половину сглаженной кромки, и край круга вышел бы
// ступенькой.
auto CircleShaderRect(SDL_FPoint center, float radius) -> SDL_FRect {
  const float outer = radius + 1.0F;
  return SDL_FRect{
      center.x - outer,
      center.y - outer,
      outer * 2.0F,
      outer * 2.0F,
  };
}

}  // namespace

auto FillRoundedRect(SDL_Renderer* renderer, const SDL_FRect& rect,
                     float radius, SDL_Color color) -> void {
  if (renderer == nullptr || rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  if (radius <= 0.0F) {
    // Нулевой радиус — честный прямоугольник, без скругления углов.
    FillSharp(renderer, rect, color);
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
  const int corner = radius <= 0.0F ? 0 : FitCorner(rect, radius);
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

auto FillCircle(SDL_Renderer* renderer, SDL_FPoint center, float radius,
                SDL_Color color) -> void {
  if (renderer == nullptr || radius <= 0.0F) {
    return;
  }
  if (g_use_shader &&
      DrawShapeShader(renderer, CircleShaderRect(center, radius),
                      ShapeMode::kCircle, radius, 0.0F, 0.0F, color)) {
    return;
  }
  const int pixels = CircleRadius(radius);
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kCircleFill),
      .radius = pixels,
      .border = 0,
  };
  const auto side = static_cast<float>((2 * pixels) + 2);
  if (!DrawCircleTile(renderer, g_shape_cache.Get(renderer, spec), center, side,
                      color)) {
    DrawCircleFan(renderer, center, radius, color);
  }
}

auto StrokeCircle(SDL_Renderer* renderer, SDL_FPoint center, float radius,
                  float border, SDL_Color color) -> void {
  if (renderer == nullptr || radius <= 0.0F || border <= 0.0F) {
    return;
  }
  if (g_use_shader &&
      DrawShapeShader(renderer, CircleShaderRect(center, radius),
                      ShapeMode::kCircleBorder, radius, border, 0.0F, color)) {
    return;
  }
  const int pixels = CircleRadius(radius);
  const int thickness =
      std::clamp(static_cast<int>(std::lround(border)), 1, pixels);
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kCircleBorder),
      .radius = pixels,
      .border = thickness,
  };
  const auto side = static_cast<float>((2 * pixels) + 2);
  if (!DrawCircleTile(renderer, g_shape_cache.Get(renderer, spec), center, side,
                      color)) {
    DrawRingFan(renderer, center, radius, std::max(0.0F, radius - border),
                color);
  }
}

auto FillCircleShadow(SDL_Renderer* renderer, SDL_FPoint center, float radius,
                      float spread, SDL_Color color) -> void {
  if (renderer == nullptr || radius <= 0.0F || spread <= 0.0F) {
    return;
  }
  const auto spread_px = static_cast<float>(
      std::clamp(static_cast<int>(std::lround(spread)), 1, 64));
  const float outer = radius + spread_px;
  if (g_use_shader && DrawShapeShader(renderer,
                                      SDL_FRect{
                                          center.x - outer,
                                          center.y - outer,
                                          outer * 2.0F,
                                          outer * 2.0F,
                                      },
                                      ShapeMode::kCircleShadow, radius, 0.0F,
                                      spread_px, color)) {
    return;
  }
  const int pixels = CircleRadius(radius);
  const ShapeSpec spec{
      .kind = static_cast<int>(ShapeKind::kCircleShadow),
      .radius = pixels,
      .border = static_cast<int>(spread_px),
  };
  const auto side = static_cast<float>(2 * (pixels + spec.border));
  (void)DrawCircleTile(renderer, g_shape_cache.Get(renderer, spec), center,
                       side, color);
}

auto FillCircleTexture(SDL_Renderer* renderer, SDL_Texture* texture,
                       SDL_FPoint center, float radius) -> void {
  if (renderer == nullptr || texture == nullptr || radius <= 0.0F) {
    return;
  }
  constexpr SDL_Color white{
      .r = 0xff,
      .g = 0xff,
      .b = 0xff,
      .a = SDL_ALPHA_OPAQUE,
  };
  // Портреты грузятся с блендингом NONE; и шейдерный путь, и веер берут
  // режим смешивания из текстуры.
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  if (g_use_shader && DrawShapeShaderTexture(
                          renderer, texture, CircleShaderRect(center, radius),
                          ShapeMode::kCircle, radius, 0.0F, 0.0F, white)) {
    return;
  }
  DrawTexturedFan(renderer, texture, center, radius);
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
