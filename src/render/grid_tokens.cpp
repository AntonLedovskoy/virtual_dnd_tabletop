#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>

#include "core/client_view.h"
#include "core/token.h"
#include "core/token_bar.h"
#include "render/grid_renderer.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"

namespace dnd {

#include "render/grid_common.h"

namespace {

auto HpBarColorOf(HpBarColor kind) -> SDL_Color {
  switch (kind) {
    case HpBarColor::kHealthy:
      return kHpHealthy;
    case HpBarColor::kWounded:
      return kHpWounded;
    case HpBarColor::kCritical:
      return kHpCritical;
  }
  return kHpHealthy;
}

// Полоска HP под токеном: капсула фона, доля текущих HP, сегмент временных
// HP справа и зарубка на середине (граница «окровавлен»). Геометрия прежняя:
// отступ 3 px от края токена, высота 4 px. Доли и пороги считает
// core/token_bar, отрисовка их не пересчитывает.
auto DrawTokenHpBar(SDL_Renderer* renderer, const SDL_FRect& token_rect,
                    const Token& token) -> void {
  const HpBarState bar = ComputeHpBar(token);
  if (!bar.visible) {
    return;
  }
  const SDL_FRect back{
      .x = token_rect.x + 3.0F,
      .y = (token_rect.y + token_rect.h) - 7.0F,
      .w = token_rect.w - 6.0F,
      .h = 4.0F,
  };
  const float pill = back.h / 2.0F;
  FillRoundedRect(renderer, back, pill, kHpBarBack);
  if (bar.ratio > 0.0F) {
    const SDL_FRect fill{
        .x = back.x,
        .y = back.y,
        .w = back.w * bar.ratio,
        .h = back.h,
    };
    FillRoundedRect(renderer, fill, pill, HpBarColorOf(bar.color));
  }
  if (bar.temp_ratio > 0.0F) {
    const SDL_FRect temp{
        .x = back.x + (back.w * bar.ratio),
        .y = back.y,
        .w = back.w * bar.temp_ratio,
        .h = back.h,
    };
    FillRoundedRect(renderer, temp, pill, kHpTemp);
  }
  const SDL_FRect mark{
      .x = back.x + (back.w * kHpWoundedThreshold) - 0.5F,
      .y = back.y,
      .w = 1.0F,
      .h = back.h,
  };
  FillRoundedRect(renderer, mark, 0.0F, bar.bloodied ? kHpMarkActive : kHpMark);
}

}  // namespace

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
      FillCircle(renderer, center, radius + 4.0F, kTurnOutline);
    }
    if (selected) {
      FillCircle(renderer, center, radius + 2.0F, kSelectedOutline);
    }
    FillCircle(renderer, center, radius + 1.0F, kTokenOutline);
    FillCircle(renderer, center, radius, TokenColor(token));
    if (art != nullptr && index < art->size() &&
        (*art)[index].portrait != nullptr) {
      FillCircleTexture(renderer, (*art)[index].portrait, center, radius);
    }

    DrawTokenHpBar(renderer, rect, token);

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
