#include <SDL3/SDL.h>

#include "render/shape_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

namespace {

constexpr SDL_Color kScrollbarTrack{
    .r = 0x22,
    .g = 0x22,
    .b = 0x2e,
    .a = 0x90,
};

constexpr SDL_Color kScrollbarThumb{
    .r = 0x6c,
    .g = 0x6c,
    .b = 0x86,
    .a = SDL_ALPHA_OPAQUE,
};

}  // namespace

auto DrawScrollbar(SDL_Renderer* renderer, const ScrollbarMetrics& bar)
    -> void {
  if (renderer == nullptr || !bar.visible) {
    return;
  }
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const float radius = bar.track_w / 2.0F;
  FillRoundedRect(renderer,
                  SDL_FRect{bar.track_x, bar.track_y, bar.track_w, bar.track_h},
                  radius, kScrollbarTrack);
  FillRoundedRect(renderer,
                  SDL_FRect{bar.track_x, bar.thumb_y, bar.track_w, bar.thumb_h},
                  radius, kScrollbarThumb);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

}  // namespace dnd
