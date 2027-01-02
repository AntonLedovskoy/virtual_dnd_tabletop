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

namespace dnd {

#include "render/grid_common.h"

auto ClearBoard(SDL_Renderer* renderer) -> void {
  SetDrawColor(renderer, kBackground);
  SDL_RenderClear(renderer);
}

auto DrawCellHighlight(SDL_Renderer* renderer, Cell cell, float cell_size,
                       float offset_x, float offset_y) -> void {
  const SDL_FRect rect = CellRect(cell, cell_size, offset_x, offset_y, 0.0F);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kDropHighlight);
  SDL_RenderFillRect(renderer, &rect);
  SetDrawColor(renderer, kDropBorder);
  SDL_RenderRect(renderer, &rect);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

auto DrawMapBackground(SDL_Renderer* renderer, SDL_Texture* texture,
                       const GridMap& map, int opacity, int scale,
                       float cell_size, float offset_x, float offset_y)
    -> void {
  if (texture == nullptr || opacity <= 0) {
    return;
  }
  float texture_width = 0.0F;
  float texture_height = 0.0F;
  if (!SDL_GetTextureSize(texture, &texture_width, &texture_height) ||
      texture_width <= 0.0F || texture_height <= 0.0F) {
    return;
  }
  const float map_width = static_cast<float>(map.Width()) * cell_size;
  const float map_height = static_cast<float>(map.Height()) * cell_size;
  // Вписываем картинку в карту целиком, затем применяем масштаб. Пропорции
  // сохраняются, картинка центрируется.
  const float fit =
      std::min(map_width / texture_width, map_height / texture_height) *
      (static_cast<float>(scale) / 100.0F);
  const SDL_FRect destination{
      .x = offset_x + ((map_width - (texture_width * fit)) / 2.0F),
      .y = offset_y + ((map_height - (texture_height * fit)) / 2.0F),
      .w = texture_width * fit,
      .h = texture_height * fit,
  };
  const SDL_Rect clip{
      .x = static_cast<int>(offset_x),
      .y = static_cast<int>(offset_y),
      .w = static_cast<int>(map_width),
      .h = static_cast<int>(map_height),
  };
  SDL_SetRenderClipRect(renderer, &clip);
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  const auto alpha =
      static_cast<std::uint8_t>((opacity * SDL_ALPHA_OPAQUE + 50) / 100);
  SDL_SetTextureAlphaMod(texture, alpha);
  SDL_RenderTexture(renderer, texture, nullptr, &destination);
  SDL_SetTextureAlphaMod(texture, SDL_ALPHA_OPAQUE);
  SDL_SetRenderClipRect(renderer, nullptr);
}

auto DrawGrid(SDL_Renderer* renderer, const GridMap& map, float cell_size,
              float offset_x, float offset_y) -> void {
  SetDrawColor(renderer, kGridLine);
  const auto width = static_cast<float>(map.Width()) * cell_size;
  const auto height = static_cast<float>(map.Height()) * cell_size;
  for (int x = 0; x <= map.Width(); ++x) {
    const auto px = offset_x + (static_cast<float>(x) * cell_size);
    SDL_RenderLine(renderer, px, offset_y, px, offset_y + height);
  }
  for (int y = 0; y <= map.Height(); ++y) {
    const auto py = offset_y + (static_cast<float>(y) * cell_size);
    SDL_RenderLine(renderer, offset_x, py, offset_x + width, py);
  }
}

auto DrawTerrain(SDL_Renderer* renderer, const GridMap& map, float cell_size,
                 float offset_x, float offset_y) -> void {
  for (int y = 0; y < map.Height(); ++y) {
    for (int x = 0; x < map.Width(); ++x) {
      const Cell cell{.x = x, .y = y};
      const Terrain terrain = map.TerrainAt(cell);
      const SDL_FRect rect =
          CellRect(cell, cell_size, offset_x, offset_y, kWallInset);
      switch (terrain) {
        case Terrain::kFloor:
          break;
        case Terrain::kWall: {
          SetDrawColor(renderer, kWallFill);
          SDL_RenderFillRect(renderer, &rect);
          const SDL_FRect inner{
              .x = rect.x + kWallEdgeWidth,
              .y = rect.y + kWallEdgeWidth,
              .w = rect.w - (2.0F * kWallEdgeWidth),
              .h = rect.h - (2.0F * kWallEdgeWidth),
          };
          SetDrawColor(renderer, kWallEdge);
          if (inner.w > 0.0F && inner.h > 0.0F) {
            SDL_RenderRect(renderer, &inner);
          }
          break;
        }
        case Terrain::kTree: {
          // Ствол у нижнего края и крона: клетка проходима, но закрывает
          // обзор на две клетки за собой.
          const SDL_FRect trunk{
              .x = rect.x + (rect.w * 0.44F),
              .y = rect.y + (rect.h * 0.58F),
              .w = rect.w * 0.12F,
              .h = rect.h * 0.36F,
          };
          SetDrawColor(renderer, kTreeTrunk);
          SDL_RenderFillRect(renderer, &trunk);
          const SDL_FPoint center{
              .x = rect.x + (rect.w * 0.5F),
              .y = rect.y + (rect.h * 0.42F),
          };
          DrawCircle(renderer, center, rect.w * 0.34F, kTreeCanopy);
          break;
        }
        case Terrain::kWater: {
          SetDrawColor(renderer, kWaterFill);
          SDL_RenderFillRect(renderer, &rect);
          SetDrawColor(renderer, kWaterWave);
          for (int line = 1; line <= 2; ++line) {
            const float y_line =
                rect.y + (rect.h * (static_cast<float>(line) * 0.3F));
            SDL_RenderLine(renderer, rect.x + (rect.w * 0.15F), y_line,
                           rect.x + (rect.w * 0.85F), y_line);
          }
          break;
        }
        case Terrain::kPit: {
          SetDrawColor(renderer, kPitFill);
          SDL_RenderFillRect(renderer, &rect);
          const SDL_FRect edge{
              .x = rect.x + (rect.w * 0.12F),
              .y = rect.y + (rect.h * 0.12F),
              .w = rect.w * 0.76F,
              .h = rect.h * 0.76F,
          };
          SetDrawColor(renderer, kPitEdge);
          SDL_RenderRect(renderer, &edge);
          break;
        }
        case Terrain::kLava: {
          SetDrawColor(renderer, kLavaFill);
          SDL_RenderFillRect(renderer, &rect);
          SetDrawColor(renderer, kLavaEdge);
          const SDL_FRect crack{
              .x = rect.x + (rect.w * 0.28F),
              .y = rect.y + (rect.h * 0.28F),
              .w = rect.w * 0.2F,
              .h = rect.h * 0.12F,
          };
          SDL_RenderFillRect(renderer, &crack);
          const SDL_FRect crack2{
              .x = rect.x + (rect.w * 0.58F),
              .y = rect.y + (rect.h * 0.62F),
              .w = rect.w * 0.18F,
              .h = rect.h * 0.12F,
          };
          SDL_RenderFillRect(renderer, &crack2);
          break;
        }
        case Terrain::kSwamp: {
          SetDrawColor(renderer, kSwampFill);
          SDL_RenderFillRect(renderer, &rect);
          SetDrawColor(renderer, kSwampSpeck);
          for (int spot = 0; spot < 3; ++spot) {
            const float spot_x =
                rect.x +
                (rect.w * (0.25F + (0.22F * static_cast<float>(spot))));
            const float spot_y =
                rect.y + (rect.h * (spot % 2 == 0 ? 0.4F : 0.7F));
            const SDL_FRect speck{
                .x = spot_x,
                .y = spot_y,
                .w = 3.0F,
                .h = 3.0F,
            };
            SDL_RenderFillRect(renderer, &speck);
          }
          break;
        }
        case Terrain::kMud: {
          SetDrawColor(renderer, kMudFill);
          SDL_RenderFillRect(renderer, &rect);
          break;
        }
        case Terrain::kSnow: {
          SetDrawColor(renderer, kSnowFill);
          SDL_RenderFillRect(renderer, &rect);
          SetDrawColor(renderer, kSnowShade);
          SDL_RenderLine(renderer, rect.x + (rect.w * 0.2F),
                         rect.y + (rect.h * 0.7F), rect.x + (rect.w * 0.8F),
                         rect.y + (rect.h * 0.7F));
          break;
        }
        case Terrain::kBrush: {
          SetDrawColor(renderer, kBrushFill);
          SDL_RenderFillRect(renderer, &rect);
          SetDrawColor(renderer, kTreeCanopy);
          const SDL_FPoint center{
              .x = rect.x + (rect.w * 0.5F),
              .y = rect.y + (rect.h * 0.5F),
          };
          DrawCircle(renderer, center, rect.w * 0.28F, kTreeCanopy);
          break;
        }
        case Terrain::kLadder: {
          SetDrawColor(renderer, kLadderRung);
          SDL_RenderLine(renderer, rect.x + (rect.w * 0.2F),
                         rect.y + (rect.h * 0.2F), rect.x + (rect.w * 0.8F),
                         rect.y + (rect.h * 0.2F));
          SDL_RenderLine(renderer, rect.x + (rect.w * 0.2F),
                         rect.y + (rect.h * 0.5F), rect.x + (rect.w * 0.8F),
                         rect.y + (rect.h * 0.5F));
          SDL_RenderLine(renderer, rect.x + (rect.w * 0.2F),
                         rect.y + (rect.h * 0.8F), rect.x + (rect.w * 0.8F),
                         rect.y + (rect.h * 0.8F));
          break;
        }
      }
    }
  }
}

auto DrawCellProps(SDL_Renderer* renderer, const GridMap& map, float cell_size,
                   float offset_x, float offset_y) -> void {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (int y = 0; y < map.Height(); ++y) {
    for (int x = 0; x < map.Width(); ++x) {
      const Cell cell{.x = x, .y = y};
      const CellProps& props = map.PropsAt(cell);
      const Terrain terrain = map.TerrainAt(cell);
      if (terrain == Terrain::kWall) {
        continue;
      }
      const SDL_FRect rect =
          CellRect(cell, cell_size, offset_x, offset_y, 0.0F);
      // Глубина воды: мелкая — светлая заливка, глубокая — тёмная поверх
      // любого рельефа (старый kWater уже нарисован рельефом).
      if (props.water == WaterDepth::kShallow && terrain != Terrain::kWater) {
        SetDrawColor(renderer, kShallowWater);
        SDL_RenderFillRect(renderer, &rect);
      } else if (props.water == WaterDepth::kDeep &&
                 terrain != Terrain::kWater) {
        SetDrawColor(renderer, kDeepWaterOverlay);
        SDL_RenderFillRect(renderer, &rect);
      }
      // Штриховка трудной местности поверх рельефа.
      if (map.IsDifficultTerrain(cell)) {
        SetDrawColor(renderer, kDifficultHatch);
        for (int mark = 0; mark < 2; ++mark) {
          const float at = 0.25F + (0.4F * static_cast<float>(mark));
          SDL_RenderLine(
              renderer, rect.x + (rect.w * at), rect.y + (rect.h * 0.12F),
              rect.x + (rect.w * (at + 0.12F)), rect.y + (rect.h * 0.38F));
        }
      }
      // Дорога: две светлые линии вдоль клетки.
      if ((props.flags & kCellRoad) != 0) {
        SetDrawColor(renderer, kRoadLine);
        SDL_RenderLine(renderer, rect.x + (rect.w * 0.08F),
                       rect.y + (rect.h * 0.38F), rect.x + (rect.w * 0.92F),
                       rect.y + (rect.h * 0.38F));
        SDL_RenderLine(renderer, rect.x + (rect.w * 0.08F),
                       rect.y + (rect.h * 0.62F), rect.x + (rect.w * 0.92F),
                       rect.y + (rect.h * 0.62F));
      }
      // Стрелка течения в сторону сдвига.
      if (props.current_dir != 0 && props.current_strength > 0) {
        const Cell offset = CurrentDirectionOffset(props.current_dir);
        if (offset.x != 0 || offset.y != 0) {
          const float center_x = rect.x + (rect.w * 0.5F);
          const float center_y = rect.y + (rect.h * 0.5F);
          const float reach = rect.w * 0.22F;
          const float dx = static_cast<float>(offset.x) * reach;
          const float dy = static_cast<float>(offset.y) * reach;
          SetDrawColor(renderer, kCurrentArrow);
          SDL_RenderLine(renderer, center_x - dx, center_y - dy, center_x + dx,
                         center_y + dy);
          SDL_RenderLine(renderer, center_x + dx, center_y + dy,
                         center_x + (dx * 0.55F), center_y + dy);
          SDL_RenderLine(renderer, center_x + dx, center_y + dy, center_x + dx,
                         center_y + (dy * 0.55F));
        }
      }
      // Укрытие на гранях: половина — короткий отрезок, три четверти —
      // длинный, полное — вся грань.
      const auto draw_cover = [&](int side, int level) -> void {
        if (level <= 0) {
          return;
        }
        float length = 0.96F;
        if (level == 1) {
          length = 0.4F;
        } else if (level == 2) {
          length = 0.7F;
        }
        const float from = (1.0F - length) * 0.5F;
        const float to = from + length;
        SetDrawColor(renderer, kCoverMark);
        switch (side) {
          case 0:
            SDL_RenderLine(renderer, rect.x + (rect.w * from), rect.y,
                           rect.x + (rect.w * to), rect.y);
            break;
          case 1:
            SDL_RenderLine(renderer, rect.x + rect.w, rect.y + (rect.h * from),
                           rect.x + rect.w, rect.y + (rect.h * to));
            break;
          case 2:
            SDL_RenderLine(renderer, rect.x + (rect.w * from), rect.y + rect.h,
                           rect.x + (rect.w * to), rect.y + rect.h);
            break;
          case 3:
            SDL_RenderLine(renderer, rect.x, rect.y + (rect.h * from), rect.x,
                           rect.y + (rect.h * to));
            break;
          default:
            break;
        }
      };
      for (int side = 0; side < kCoverSides; ++side) {
        draw_cover(side,
                   static_cast<int>(CoverOnSide(props.cover_sides, side)));
      }
      // Метка урона: маленький треугольник в правом верхнем углу.
      if (props.hazard != kNoHazard) {
        const float right = rect.x + (rect.w * 0.86F);
        const float top = rect.y + (rect.h * 0.14F);
        const float size = std::max(3.0F, rect.w * 0.14F);
        SetDrawColor(renderer, kHazardMark);
        SDL_RenderLine(renderer, right, top, right - size, top + (size * 1.2F));
        SDL_RenderLine(renderer, right - size, top + (size * 1.2F), right, top);
        SDL_RenderLine(renderer, right, top, right, top + (size * 0.7F));
      }
    }
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

}  // namespace dnd
