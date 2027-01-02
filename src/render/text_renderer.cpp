#include "render/text_renderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/marquee.h"

namespace dnd {
namespace {

auto SameColor(SDL_Color left, SDL_Color right) -> bool {
  return left.r == right.r && left.g == right.g && left.b == right.b &&
         left.a == right.a;
}

// Клип на ширину строки пересекается с уже включённым клипом вызывающего,
// чтобы строка не вылезала за панель листа или поля.
auto ClipToWidth(SDL_Renderer* renderer, float x, float max_width) -> SDL_Rect {
  const int left = static_cast<int>(std::floor(x));
  const int right = static_cast<int>(std::ceil(x + max_width));
  SDL_Rect area{};
  area.x = left;
  area.y = 0;
  area.w = std::max(0, right - left);
  area.h = 100000;
  if (SDL_RenderClipEnabled(renderer)) {
    SDL_Rect outer{};
    if (SDL_GetRenderClipRect(renderer, &outer) && outer.w > 0 && outer.h > 0) {
      const int clip_left = std::max(area.x, outer.x);
      const int clip_top = std::max(area.y, outer.y);
      const int clip_right = std::min(area.x + area.w, outer.x + outer.w);
      const int clip_bottom = std::min(area.y + area.h, outer.y + outer.h);
      area = SDL_Rect{
          clip_left,
          clip_top,
          std::max(0, clip_right - clip_left),
          std::max(0, clip_bottom - clip_top),
      };
    }
  }
  return area;
}

}  // namespace

TextRenderer::TextRenderer(SDL_Renderer* renderer, TTF_Font* font)
    : renderer_(renderer), font_(font) {
  if (renderer_ != nullptr && font_ != nullptr) {
    engine_ = TTF_CreateRendererTextEngine(renderer_);
  }
  if (engine_ != nullptr) {
    measure_text_ = TTF_CreateText(engine_, font_, "", 0);
  }
}

TextRenderer::~TextRenderer() {
  if (measure_text_ != nullptr) {
    TTF_DestroyText(measure_text_);
    measure_text_ = nullptr;
  }
  for (Slot& slot : slots_) {
    if (slot.text != nullptr) {
      TTF_DestroyText(slot.text);
      slot.text = nullptr;
    }
  }
  slots_.clear();
  if (engine_ != nullptr) {
    TTF_DestroyRendererTextEngine(engine_);
    engine_ = nullptr;
  }
}

auto TextRenderer::Valid() const -> bool {
  return engine_ != nullptr && font_ != nullptr && measure_text_ != nullptr;
}

auto TextRenderer::LineHeight() const -> float {
  return font_ != nullptr ? static_cast<float>(TTF_GetFontHeight(font_)) : 0.0F;
}

auto TextRenderer::BeginFrame() -> void {
  next_slot_ = 0;
  marquee_previous_.swap(marquee_current_);
  marquee_current_.clear();
  draw_call_ = 0;
}

auto TextRenderer::SetMouse(float x, float y, double now) -> void {
  mouse_x_ = x;
  mouse_y_ = y;
  now_ = now;
  mouse_set_ = true;
}

auto TextRenderer::Acquire() -> Slot& {
  if (next_slot_ < slots_.size()) {
    return slots_[next_slot_++];
  }
  Slot slot;
  slot.text = TTF_CreateText(engine_, font_, "", 0);
  slots_.push_back(std::move(slot));
  ++next_slot_;
  return slots_.back();
}

auto TextRenderer::Update(Slot& slot, std::string_view text, int wrap_width,
                          SDL_Color color) -> void {
  if (slot.text == nullptr) {
    return;
  }
  if (slot.content.size() != text.size() ||
      slot.content.compare(0, slot.content.size(), text.data(), text.size()) !=
          0) {
    TTF_SetTextString(slot.text, text.data(), text.size());
    slot.content.assign(text.data(), text.size());
  }
  if (slot.wrap_width != wrap_width) {
    TTF_SetTextWrapWidth(slot.text, wrap_width);
    slot.wrap_width = wrap_width;
  }
  if (!slot.color_set || !SameColor(slot.color, color)) {
    TTF_SetTextColor(slot.text, color.r, color.g, color.b, color.a);
    slot.color = color;
    slot.color_set = true;
  }
}

auto TextRenderer::MeasureText(TTF_Text* text) -> TextMetrics {
  int width = 0;
  int height = 0;
  if (text == nullptr || !TTF_GetTextSize(text, &width, &height)) {
    return {};
  }
  return TextMetrics{.width = static_cast<float>(width),
                     .height = static_cast<float>(height)};
}

auto TextRenderer::Draw(std::string_view text, float x, float y,
                        SDL_Color color, float max_width) -> void {
  if (!Valid() || text.empty()) {
    return;
  }
  Slot& slot = Acquire();
  Update(slot, text, 0, color);
  const TextMetrics metrics = MeasureText(slot.text);
  const bool overflow = max_width > 0.0F && metrics.width > max_width;
  float shift = 0.0F;
  bool hovered = false;
  double start = now_;
  if (overflow && mouse_set_) {
    const float height = std::max(metrics.height, LineHeight());
    if (mouse_x_ >= x && mouse_x_ <= x + max_width && mouse_y_ >= y &&
        mouse_y_ < y + height) {
      hovered = true;
      if (draw_call_ < marquee_previous_.size()) {
        const MarqueeEntry& previous = marquee_previous_[draw_call_];
        if (previous.overflow && previous.hovered &&
            std::string_view(previous.text) == text &&
            std::fabs(previous.x - x) < 0.01F &&
            std::fabs(previous.y - y) < 0.01F &&
            std::fabs(previous.max_width - max_width) < 0.01F) {
          start = previous.start;
        }
      }
      shift = MarqueeShift(metrics.width - max_width, now_ - start);
    }
  }
  MarqueeEntry entry;
  entry.text.assign(text.data(), text.size());
  entry.x = x;
  entry.y = y;
  entry.max_width = max_width;
  entry.overflow = overflow;
  entry.hovered = hovered;
  entry.start = start;
  marquee_current_.push_back(std::move(entry));
  ++draw_call_;
  if (slot.text == nullptr) {
    return;
  }
  // Дробная координата со сглаживанием NEAREST ставит центры пикселей на
  // границы текселей: верхняя строка глифа дублируется, нижняя теряется.
  const float draw_x = std::round(x - shift);
  const float draw_y = std::round(y);
  if (!overflow) {
    TTF_DrawRendererText(slot.text, draw_x, draw_y);
    return;
  }
  const bool clip_was_enabled = SDL_RenderClipEnabled(renderer_);
  SDL_Rect previous_clip{};
  if (clip_was_enabled) {
    (void)SDL_GetRenderClipRect(renderer_, &previous_clip);
  }
  const SDL_Rect clip = ClipToWidth(renderer_, x, max_width);
  SDL_SetRenderClipRect(renderer_, &clip);
  TTF_DrawRendererText(slot.text, draw_x, draw_y);
  if (clip_was_enabled) {
    SDL_SetRenderClipRect(renderer_, &previous_clip);
  } else {
    SDL_SetRenderClipRect(renderer_, nullptr);
  }
}

auto TextRenderer::DrawWrapped(std::string_view text, float x, float y,
                               SDL_Color color, float max_width) -> float {
  if (!Valid() || text.empty()) {
    return y;
  }
  const int wrap_width =
      max_width > 0.0F ? std::max(1, static_cast<int>(max_width)) : 0;
  Slot& slot = Acquire();
  Update(slot, text, wrap_width, color);
  const TextMetrics metrics = MeasureText(slot.text);
  if (slot.text != nullptr) {
    TTF_DrawRendererText(slot.text, std::round(x), std::round(y));
  }
  return y + metrics.height;
}

auto TextRenderer::DrawCentered(std::string_view text, const SDL_FRect& bounds,
                                SDL_Color color) -> void {
  if (!Valid() || text.empty()) {
    return;
  }
  Slot& slot = Acquire();
  Update(slot, text, 0, color);
  const TextMetrics metrics = MeasureText(slot.text);
  const float x = bounds.x + ((bounds.w - metrics.width) / 2.0F);
  const float y = bounds.y + ((bounds.h - metrics.height) / 2.0F);
  if (slot.text != nullptr) {
    TTF_DrawRendererText(slot.text, std::round(x), std::round(y));
  }
}

auto TextRenderer::Measure(std::string_view text, float wrap_width)
    -> TextMetrics {
  if (!Valid() || text.empty()) {
    return {};
  }
  TTF_SetTextString(measure_text_, text.data(), text.size());
  const int width =
      wrap_width > 0.0F ? std::max(1, static_cast<int>(wrap_width)) : 0;
  TTF_SetTextWrapWidth(measure_text_, width);
  return MeasureText(measure_text_);
}

}  // namespace dnd
