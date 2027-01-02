#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>

#include "core/client_view.h"
#include "core/token.h"
#include "render/grid_renderer.h"
#include "render/text_renderer.h"

inline constexpr SDL_Color kBackground{
    .r = 0x18,
    .g = 0x18,
    .b = 0x20,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kGridLine{
    .r = 0x3a,
    .g = 0x3a,
    .b = 0x48,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kWallFill{
    .r = 0x52,
    .g = 0x52,
    .b = 0x5e,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kWallEdge{
    .r = 0x6e,
    .g = 0x6e,
    .b = 0x7c,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kTreeCanopy{
    .r = 0x2e,
    .g = 0x6b,
    .b = 0x3a,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kTreeTrunk{
    .r = 0x5a,
    .g = 0x3c,
    .b = 0x22,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kWaterFill{
    .r = 0x1f,
    .g = 0x4f,
    .b = 0x7a,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kWaterWave{
    .r = 0x4f,
    .g = 0x92,
    .b = 0xc8,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kPitFill{
    .r = 0x0a,
    .g = 0x0a,
    .b = 0x0e,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kPitEdge{
    .r = 0x50,
    .g = 0x50,
    .b = 0x5e,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kLavaFill{
    .r = 0xb8,
    .g = 0x38,
    .b = 0x14,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kLavaEdge{
    .r = 0xff,
    .g = 0x9a,
    .b = 0x3c,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kSwampFill{
    .r = 0x2b,
    .g = 0x44,
    .b = 0x2e,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kSwampSpeck{
    .r = 0x4a,
    .g = 0x6b,
    .b = 0x46,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kMudFill{
    .r = 0x4a,
    .g = 0x3a,
    .b = 0x28,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kSnowFill{
    .r = 0xc8,
    .g = 0xd4,
    .b = 0xdc,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kSnowShade{
    .r = 0xa0,
    .g = 0xb0,
    .b = 0xbc,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kBrushFill{
    .r = 0x24,
    .g = 0x52,
    .b = 0x2c,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kLadderRung{
    .r = 0x9a,
    .g = 0x7a,
    .b = 0x50,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kRoadLine{
    .r = 0xd8,
    .g = 0xbc,
    .b = 0x7a,
    .a = 0xb0,
};

inline constexpr SDL_Color kShallowWater{
    .r = 0x3a,
    .g = 0x74,
    .b = 0xa8,
    .a = 0x90,
};

inline constexpr SDL_Color kDeepWaterOverlay{
    .r = 0x1f,
    .g = 0x4f,
    .b = 0x7a,
    .a = 0xb0,
};

inline constexpr SDL_Color kCurrentArrow{
    .r = 0x9a,
    .g = 0xd8,
    .b = 0xff,
    .a = 0xd0,
};

inline constexpr SDL_Color kCoverMark{
    .r = 0xd8,
    .g = 0xb0,
    .b = 0x50,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kHazardMark{
    .r = 0xff,
    .g = 0x6a,
    .b = 0x3a,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kDifficultHatch{
    .r = 0x78,
    .g = 0x66,
    .b = 0x44,
    .a = 0x70,
};

inline constexpr SDL_Color kTurnOutline{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kSelectedOutline{
    .r = 0xf5,
    .g = 0xe0,
    .b = 0x8c,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kHpBarBack{
    .r = 0x20,
    .g = 0x20,
    .b = 0x26,
    .a = 0xcc,
};

inline constexpr SDL_Color kHpHealthy{
    .r = 0x50,
    .g = 0xc8,
    .b = 0x64,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kHpWounded{
    .r = 0xd8,
    .g = 0xb0,
    .b = 0x40,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kHpCritical{
    .r = 0xd8,
    .g = 0x50,
    .b = 0x50,
    .a = SDL_ALPHA_OPAQUE,
};
// Сегмент временных HP справа от текущих — холодный светло-синий.
inline constexpr SDL_Color kHpTemp{
    .r = 0x5a,
    .g = 0xb0,
    .b = 0xe0,
    .a = SDL_ALPHA_OPAQUE,
};
// Зарубка на середине полоски: граница «окровавлен». Яркая — когда токен
// уже окровавлен.
inline constexpr SDL_Color kHpMark{.r = 0xe0, .g = 0xe0, .b = 0xea, .a = 0x60};

inline constexpr SDL_Color kHpMarkActive{
    .r = 0xff,
    .g = 0xf0,
    .b = 0xb0,
    .a = 0xd0,
};

inline constexpr SDL_Color kTokenOutline{
    .r = 0x10,
    .g = 0x10,
    .b = 0x14,
    .a = 0xaa,
};

inline constexpr SDL_Color kLabel{
    .r = 0xf5,
    .g = 0xf5,
    .b = 0xf5,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kDropHighlight{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = 0x50,
};

inline constexpr SDL_Color kDropBorder{
    .r = 0x9c,
    .g = 0xc8,
    .b = 0xff,
    .a = 0xff,
};

inline constexpr SDL_Color kFogUnknown{
    .r = 0x08,
    .g = 0x08,
    .b = 0x0a,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kFogExplored{
    .r = 0x08,
    .g = 0x08,
    .b = 0x0a,
    .a = 0xc0,
};

inline constexpr SDL_Color kMoveFill{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = 0x40,
};

inline constexpr SDL_Color kMoveBorder{
    .r = 0x9c,
    .g = 0xc8,
    .b = 0xff,
    .a = 0xb0,
};

inline constexpr SDL_Color kRuler{.r = 0xf5, .g = 0xe0, .b = 0x8c, .a = 0xff};

inline constexpr SDL_Color kAoeFill{.r = 0xff, .g = 0x6b, .b = 0x4a, .a = 0x48};

inline constexpr SDL_Color kAoeBorder{
    .r = 0xff,
    .g = 0x9a,
    .b = 0x7a,
    .a = 0xc0,
};

inline constexpr SDL_Color kPing{.r = 0xff, .g = 0xe0, .b = 0x5a, .a = 0xff};
// Освещённость: тусклый свет темнит клетку, тьма почти скрывает цвет.

inline constexpr SDL_Color kDimTint{.r = 0x0a, .g = 0x0a, .b = 0x18, .a = 0x50};

inline constexpr SDL_Color kDarkTint{
    .r = 0x04,
    .g = 0x04,
    .b = 0x08,
    .a = 0x9c,
};
// Затемнение: слабое — дымка, сильное — густое облако дыма.

inline constexpr SDL_Color kLightHaze{
    .r = 0xa8,
    .g = 0xa8,
    .b = 0xb0,
    .a = 0x38,
};

inline constexpr SDL_Color kHeavySmoke{
    .r = 0x9a,
    .g = 0x9a,
    .b = 0xa4,
    .a = 0x98,
};

inline constexpr SDL_Color kSmokePuff{
    .r = 0xc8,
    .g = 0xc8,
    .b = 0xd0,
    .a = 0x60,
};

inline constexpr std::array<SDL_Color, 4> kTokenColors{
    {
        {.r = 0xc8, .g = 0x50, .b = 0x46, .a = SDL_ALPHA_OPAQUE},
        {.r = 0x46, .g = 0xa8, .b = 0x64, .a = SDL_ALPHA_OPAQUE},
        {.r = 0x50, .g = 0x7a, .b = 0xc8, .a = SDL_ALPHA_OPAQUE},
        {.r = 0xc8, .g = 0xa8, .b = 0x3c, .a = SDL_ALPHA_OPAQUE},
    },
};

inline constexpr float kTokenInset = 4.0F;

inline constexpr float kWallInset = 1.0F;

inline constexpr float kWallEdgeWidth = 3.0F;
// Круг токена строится веером треугольников: SDL не умеет рисовать круги сам.

inline constexpr int kCircleSegments = 48;

inline constexpr std::size_t kCircleIndexCount =
    static_cast<std::size_t>(kCircleSegments) * 3;

inline constexpr float kFullTurn = 6.28318530718F;

inline auto SetDrawColor(SDL_Renderer* renderer, SDL_Color color) -> void {
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

inline auto ToFColor(SDL_Color color) -> SDL_FColor {
  return SDL_FColor{
      .r = static_cast<float>(color.r) / 255.0F,
      .g = static_cast<float>(color.g) / 255.0F,
      .b = static_cast<float>(color.b) / 255.0F,
      .a = static_cast<float>(color.a) / 255.0F,
  };
}

inline auto BuildCircle(SDL_FPoint center, float radius, SDL_Color color,
                        std::array<SDL_Vertex, kCircleSegments + 1>& vertices)
    -> void {
  const SDL_FPoint middle{.x = 0.5F, .y = 0.5F};
  const SDL_FColor vertex_color = ToFColor(color);
  vertices[0] = SDL_Vertex{
      .position = center,
      .color = vertex_color,
      .tex_coord = middle,
  };
  for (int i = 0; i < kCircleSegments; ++i) {
    const float angle =
        kFullTurn * static_cast<float>(i) / static_cast<float>(kCircleSegments);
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
                .x = middle.x + (cosine * 0.5F),
                .y = middle.y + (sine * 0.5F),
            },
    };
  }
}

inline auto CircleIndices() -> const std::array<int, kCircleIndexCount>& {
  static const std::array<int, kCircleIndexCount> indices =
      []() -> std::array<int, kCircleIndexCount> {
    std::array<int, kCircleIndexCount> built{};
    for (int i = 0; i < kCircleSegments; ++i) {
      const auto base = static_cast<std::size_t>(i) * 3;
      built[base] = 0;
      built[base + 1] = i + 1;
      built[base + 2] = ((i + 1) % kCircleSegments) + 1;
    }
    return built;
  }();
  return indices;
}

inline auto DrawCircle(SDL_Renderer* renderer, SDL_FPoint center, float radius,
                       SDL_Color color) -> void {
  std::array<SDL_Vertex, kCircleSegments + 1> vertices{};
  BuildCircle(center, radius, color, vertices);
  const auto& indices = CircleIndices();
  SDL_RenderGeometry(renderer, nullptr, vertices.data(),
                     static_cast<int>(vertices.size()), indices.data(),
                     static_cast<int>(indices.size()));
}

inline auto DrawTexturedCircle(SDL_Renderer* renderer, SDL_Texture* texture,
                               SDL_FPoint center, float radius) -> void {
  constexpr SDL_Color white{
      .r = 0xff,
      .g = 0xff,
      .b = 0xff,
      .a = SDL_ALPHA_OPAQUE,
  };
  std::array<SDL_Vertex, kCircleSegments + 1> vertices{};
  BuildCircle(center, radius, white, vertices);
  const auto& indices = CircleIndices();
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  SDL_RenderGeometry(renderer, texture, vertices.data(),
                     static_cast<int>(vertices.size()), indices.data(),
                     static_cast<int>(indices.size()));
}

inline auto CellCenter(Cell cell, float cell_size, float offset_x,
                       float offset_y) -> SDL_FPoint {
  return SDL_FPoint{
      .x = offset_x + ((static_cast<float>(cell.x) + 0.5F) * cell_size),
      .y = offset_y + ((static_cast<float>(cell.y) + 0.5F) * cell_size),
  };
}

inline auto CellRect(Cell cell, float cell_size, float offset_x, float offset_y,
                     float inset) -> SDL_FRect {
  return SDL_FRect{
      .x = offset_x + (static_cast<float>(cell.x) * cell_size) + inset,
      .y = offset_y + (static_cast<float>(cell.y) * cell_size) + inset,
      .w = cell_size - (2.0F * inset),
      .h = cell_size - (2.0F * inset),
  };
}

inline auto TokenColor(const Token& token) -> SDL_Color {
  if (token.color != 0) {
    return SDL_Color{
        .r = static_cast<std::uint8_t>((token.color >> 16U) & 0xFFU),
        .g = static_cast<std::uint8_t>((token.color >> 8U) & 0xFFU),
        .b = static_cast<std::uint8_t>(token.color & 0xFFU),
        .a = SDL_ALPHA_OPAQUE,
    };
  }
  if (token.id == 0) {
    return kTokenColors.front();
  }
  const std::size_t index =
      static_cast<std::size_t>(token.id - 1) % kTokenColors.size();
  return kTokenColors[index];
}
