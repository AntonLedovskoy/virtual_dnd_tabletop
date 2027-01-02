#pragma once

#include <cstddef>
#include <cstdint>

namespace dnd {

// Толщина дорожки полосы прокрутки и наименьшая длина бегунка: одна величина
// на все панели.
inline constexpr float kScrollbarWidth = 8.0F;

inline constexpr float kScrollbarMinThumb = 24.0F;

// Геометрия полосы прокрутки: считается по total/window/offset один раз и
// служит и отрисовке, и попаданию мышью, чтобы бегунок не расходился с
// прокруткой. offset — первая видимая строка сверху (0 — начало списка).
struct ScrollbarMetrics {
  bool visible = false;
  std::size_t total = 0;
  std::size_t window = 0;
  std::size_t offset = 0;
  std::size_t max_offset = 0;
  float track_x = 0.0F;
  float track_y = 0.0F;
  float track_w = 0.0F;
  float track_h = 0.0F;
  float thumb_y = 0.0F;
  float thumb_h = 0.0F;
};

// Сколько строк списка влезает в высоту height при высоте строки row_height:
// не меньше одной, если место есть, и не больше total. 0 — места нет.
[[nodiscard]] auto VisibleRowsInHeight(float height, float row_height,
                                       std::size_t total) -> std::size_t;

// Полоса есть только когда список длиннее окна: строк не больше окна —
// полосы нет, и бегунок остаётся нулевым.
[[nodiscard]] auto ComputeScrollbar(std::size_t total, std::size_t window,
                                    std::size_t offset, float track_x,
                                    float track_y, float track_w, float track_h,
                                    float min_thumb = kScrollbarMinThumb)
    -> ScrollbarMetrics;

enum class ScrollbarHit : std::uint8_t { kNone, kTrack, kThumb };

// Попадание мышью: сначала бегунок, потом дорожка; мимо — kNone.
[[nodiscard]] auto ScrollbarHitTest(const ScrollbarMetrics& bar, float x,
                                    float y) -> ScrollbarHit;

// Первая строка окна для курсора на высоте y: центр бегунка встаёт под
// курсор (клик по дорожке перескакивает, перетаскивание ведёт).
[[nodiscard]] auto ScrollbarOffsetForY(const ScrollbarMetrics& bar, float y)
    -> std::size_t;

}  // namespace dnd
