#include "core/scrollbar.h"

#include <algorithm>
#include <cmath>

namespace dnd {

auto VisibleRowsInHeight(float height, float row_height, std::size_t total)
    -> std::size_t {
  if (height <= 0.0F || row_height <= 0.0F || total == 0) {
    return 0;
  }
  const auto fit = static_cast<std::size_t>(std::floor(height / row_height));
  return std::clamp<std::size_t>(fit, 1, total);
}

auto ComputeScrollbar(std::size_t total, std::size_t window, std::size_t offset,
                      float track_x, float track_y, float track_w,
                      float track_h, float min_thumb) -> ScrollbarMetrics {
  ScrollbarMetrics bar;
  bar.total = total;
  bar.window = window;
  bar.track_x = track_x;
  bar.track_y = track_y;
  bar.track_w = track_w;
  bar.track_h = std::max(0.0F, track_h);
  if (window == 0 || total <= window || bar.track_h <= 0.0F) {
    return bar;
  }
  bar.visible = true;
  bar.max_offset = total - window;
  bar.offset = std::min(offset, bar.max_offset);
  const float ratio = static_cast<float>(window) / static_cast<float>(total);
  bar.thumb_h = std::clamp(bar.track_h * ratio,
                           std::min(min_thumb, bar.track_h), bar.track_h);
  const float travel = bar.track_h - bar.thumb_h;
  bar.thumb_y = track_y + (travel * static_cast<float>(bar.offset) /
                           static_cast<float>(bar.max_offset));
  return bar;
}

auto ScrollbarHitTest(const ScrollbarMetrics& bar, float x, float y)
    -> ScrollbarHit {
  if (!bar.visible) {
    return ScrollbarHit::kNone;
  }
  if (x < bar.track_x || x > bar.track_x + bar.track_w || y < bar.track_y ||
      y > bar.track_y + bar.track_h) {
    return ScrollbarHit::kNone;
  }
  if (y >= bar.thumb_y && y <= bar.thumb_y + bar.thumb_h) {
    return ScrollbarHit::kThumb;
  }
  return ScrollbarHit::kTrack;
}

auto ScrollbarOffsetForY(const ScrollbarMetrics& bar, float y) -> std::size_t {
  if (!bar.visible) {
    return 0;
  }
  const float travel = bar.track_h - bar.thumb_h;
  if (travel <= 0.0F) {
    return bar.offset;
  }
  const float pos =
      std::clamp(y - (bar.thumb_h / 2.0F) - bar.track_y, 0.0F, travel);
  const auto target = static_cast<std::size_t>(
      std::lround(static_cast<float>(bar.max_offset) * pos / travel));
  return std::min(target, bar.max_offset);
}

}  // namespace dnd
