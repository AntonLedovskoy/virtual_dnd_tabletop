#include "render/grid_renderer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>

#include "core/client_view.h"
#include "core/token.h"
#include "render/text_renderer.h"

namespace dnd {

#include "render/grid_common.h"

auto DrawTokens(SDL_Renderer* renderer, const std::vector<Token>& tokens,
                float cell_size, float offset_x, float offset_y,
                TextRenderer* text, std::uint32_t selected_id,
                std::uint32_t active_id, const std::vector<TokenArt>* art)
    -> void {
  for (std::size_t index = 0; index < tokens.size(); ++index) {
    const Token& token = tokens[index];
    const SDL_FRect rect =
        CellRect(token.cell, cell_size, offset_x, offset_y, kTokenInset);
    const SDL_FPoint center =
        CellCenter(token.cell, cell_size, offset_x, offset_y);
    const float radius = rect.w / 2.0F;

    const bool selected = token.id == selected_id;
    const bool active = active_id != 0 && token.id == active_id;
    if (active) {
      DrawCircle(renderer, center, radius + 4.0F, kTurnOutline);
    }
    if (selected) {
      DrawCircle(renderer, center, radius + 2.0F, kSelectedOutline);
    }
    DrawCircle(renderer, center, radius + 1.0F, kTokenOutline);
    DrawCircle(renderer, center, radius, TokenColor(token));
    if (art != nullptr && index < art->size() &&
        (*art)[index].portrait != nullptr) {
      DrawTexturedCircle(renderer, (*art)[index].portrait, center, radius);
    }

    if (token.max_hp > 0) {
      const float ratio = std::clamp(
          static_cast<float>(token.hp) / static_cast<float>(token.max_hp), 0.0F,
          1.0F);
      const SDL_FRect bar_back{
          .x = rect.x + 3.0F,
          .y = (rect.y + rect.h) - 7.0F,
          .w = rect.w - 6.0F,
          .h = 4.0F,
      };
      SetDrawColor(renderer, kHpBarBack);
      SDL_RenderFillRect(renderer, &bar_back);

      SDL_Color hp_color = kHpHealthy;
      if (ratio <= 0.25F) {
        hp_color = kHpCritical;
      } else if (ratio <= 0.5F) {
        hp_color = kHpWounded;
      }
      const SDL_FRect bar{
          .x = bar_back.x,
          .y = bar_back.y,
          .w = bar_back.w * ratio,
          .h = bar_back.h,
      };
      SetDrawColor(renderer, hp_color);
      SDL_RenderFillRect(renderer, &bar);
    }

    if (text != nullptr) {
      text->DrawCentered(token.name, rect, kLabel);
    }
  }
}


auto DrawMovementRange(SDL_Renderer* renderer, const std::vector<Cell>& cells,
                       float cell_size, float offset_x, float offset_y)
    -> void {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (const Cell cell : cells) {
    const SDL_FRect rect = CellRect(cell, cell_size, offset_x, offset_y, 1.0F);
    SetDrawColor(renderer, kMoveFill);
    SDL_RenderFillRect(renderer, &rect);
    SetDrawColor(renderer, kMoveBorder);
    SDL_RenderRect(renderer, &rect);
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


auto DrawRuler(SDL_Renderer* renderer, Cell from, Cell to, float cell_size,
               float offset_x, float offset_y) -> void {
  const SDL_FPoint start = CellCenter(from, cell_size, offset_x, offset_y);
  const SDL_FPoint end = CellCenter(to, cell_size, offset_x, offset_y);
  SetDrawColor(renderer, kRuler);
  SDL_RenderLine(renderer, start.x, start.y, end.x, end.y);
  constexpr float radius = 4.0F;
  const SDL_FRect start_dot{.x = start.x - radius,
                            .y = start.y - radius,
                            .w = radius * 2.0F,
                            .h = radius * 2.0F};
  const SDL_FRect end_dot{.x = end.x - radius,
                          .y = end.y - radius,
                          .w = radius * 2.0F,
                          .h = radius * 2.0F};
  SDL_RenderFillRect(renderer, &start_dot);
  SDL_RenderFillRect(renderer, &end_dot);
}


auto DrawAoe(SDL_Renderer* renderer, const std::vector<Cell>& cells,
             float cell_size, float offset_x, float offset_y) -> void {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (const Cell cell : cells) {
    const SDL_FRect rect = CellRect(cell, cell_size, offset_x, offset_y, 1.0F);
    SetDrawColor(renderer, kAoeFill);
    SDL_RenderFillRect(renderer, &rect);
    SetDrawColor(renderer, kAoeBorder);
    SDL_RenderRect(renderer, &rect);
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


auto DrawPings(SDL_Renderer* renderer, const std::vector<MapPing>& pings,
               std::uint32_t now, float cell_size, float offset_x,
               float offset_y, TextRenderer* text) -> void {
  if (renderer == nullptr) {
    return;
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (const MapPing& ping : pings) {
    if (now < ping.created_at || now - ping.created_at >= kPingSeconds) {
      continue;
    }
    const auto age = static_cast<float>(now - ping.created_at);
    // Метка гаснет к концу жизни, но не исчезает скачком.
    const float fade = std::clamp(
        1.0F - (age / static_cast<float>(kPingSeconds)), 0.35F, 1.0F);
    SDL_Color color = kPing;
    color.a = static_cast<std::uint8_t>(fade * 255.0F);
    const SDL_FRect outer =
        CellRect(ping.cell, cell_size, offset_x, offset_y, 2.0F);
    SetDrawColor(renderer, color);
    SDL_RenderRect(renderer, &outer);
    const SDL_FRect inner =
        CellRect(ping.cell, cell_size, offset_x, offset_y, cell_size * 0.3F);
    SDL_RenderRect(renderer, &inner);
    const SDL_FPoint center =
        CellCenter(ping.cell, cell_size, offset_x, offset_y);
    const float arm = cell_size * 0.2F;
    SDL_RenderLine(renderer, center.x - arm, center.y, center.x + arm,
                   center.y);
    SDL_RenderLine(renderer, center.x, center.y - arm, center.x,
                   center.y + arm);
    if (text != nullptr && !ping.author.empty()) {
      text->Draw(ping.author, outer.x, outer.y - 18.0F, kPing,
                 cell_size * 3.0F);
    }
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


auto DrawLight(SDL_Renderer* renderer, const GridMap& map,
               const LightView& view, float cell_size, float offset_x,
               float offset_y) -> void {
  if (renderer == nullptr) {
    return;
  }
  if (view.fog == nullptr && view.field == nullptr) {
    return;
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (int y = 0; y < map.Height(); ++y) {
    for (int x = 0; x < map.Width(); ++x) {
      const Cell cell{.x = x, .y = y};
      // Туман игрока: свет и дым видны только в открытых клетках.
      if (view.fog != nullptr && !view.fog->IsVisible(cell)) {
        continue;
      }
      const LightLevel light =
          view.fog != nullptr ? view.fog->LightAt(cell) : view.field->At(cell);
      const SDL_FRect rect =
          CellRect(cell, cell_size, offset_x, offset_y, 0.0F);
      if (light == LightLevel::kDim) {
        SetDrawColor(renderer, kDimTint);
        SDL_RenderFillRect(renderer, &rect);
      } else if (light == LightLevel::kDark) {
        SetDrawColor(renderer, kDarkTint);
        SDL_RenderFillRect(renderer, &rect);
      }
      switch (map.ObscurementAt(cell)) {
        case Obscurement::kNone:
          break;
        case Obscurement::kLight:
          SetDrawColor(renderer, kLightHaze);
          SDL_RenderFillRect(renderer, &rect);
          break;
        case Obscurement::kHeavy: {
          // Облако дыма видно само по себе: клетка с ним остаётся открытой,
          // но существо внутри прячется (game_server).
          SetDrawColor(renderer, kHeavySmoke);
          SDL_RenderFillRect(renderer, &rect);
          const SDL_FPoint center =
              CellCenter(cell, cell_size, offset_x, offset_y);
          DrawCircle(renderer,
                     SDL_FPoint{.x = center.x - (cell_size * 0.18F),
                                .y = center.y - (cell_size * 0.10F)},
                     cell_size * 0.22F, kSmokePuff);
          DrawCircle(renderer,
                     SDL_FPoint{.x = center.x + (cell_size * 0.16F),
                                .y = center.y + (cell_size * 0.14F)},
                     cell_size * 0.18F, kSmokePuff);
          break;
        }
      }
    }
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}


auto DrawFog(SDL_Renderer* renderer, const FogOfWar& fog, float cell_size,
             float offset_x, float offset_y) -> void {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (int y = 0; y < fog.Height(); ++y) {
    for (int x = 0; x < fog.Width(); ++x) {
      const Cell cell{.x = x, .y = y};
      if (fog.IsVisible(cell)) {
        continue;
      }
      const SDL_FRect rect =
          CellRect(cell, cell_size, offset_x, offset_y, 0.0F);
      SetDrawColor(renderer, fog.IsExplored(cell) ? kFogExplored : kFogUnknown);
      SDL_RenderFillRect(renderer, &rect);
    }
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

}  // namespace dnd
