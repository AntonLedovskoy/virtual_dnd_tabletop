#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <ranges>
#include <span>
#include <string>
#include <system_error>

#include "app/strings.h"
#include "core/chat_suggest.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

auto DrawChatSuggestPanel(SDL_Renderer* renderer, TextRenderer* text,
                          const std::vector<ChatSuggestEntry>& entries,
                          std::size_t selected, std::size_t first_row,
                          float field_top, ScrollbarMetrics* scrollbar)
    -> void {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  if (renderer == nullptr || text == nullptr || entries.empty() ||
      field_top <= 0.0F) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0) {
    return;
  }
  const std::size_t total = entries.size();
  const std::size_t visible = std::min(kChatSuggestVisibleRows, total);
  const std::size_t first =
      std::min(first_row, total - visible);  // окно не выходит за список
  const float line = text->LineHeight() + 2.0F;
  // Длинный список получает полосу справа внутри рамки и ширину под неё.
  const bool scrollable = total > kChatSuggestVisibleRows;
  const float bar_extra = scrollable ? (kScrollbarWidth + 4.0F) : 0.0F;
  // Ширина по самой длинной строке всего списка и по строке подсказки, а не
  // по видимому окну: при прокрутке ширина панели не прыгает, а многоточие
  // появляется только у строк, которым действительно не хватает места.
  const float max_width =
      static_cast<float>(window_width) - (2.0F * kPadding) - 20.0F - bar_extra;
  float content_width = text->Measure(strings::kSuggestHint).width;
  for (const ChatSuggestEntry& entry : entries) {
    const float row_width = text->Measure(entry.name).width + 12.0F +
                            text->Measure(entry.purpose).width;
    content_width = std::max(content_width, row_width);
  }
  content_width = std::min(content_width, max_width);
  const float width = content_width + 20.0F + bar_extra;
  const float height =
      (2.0F * kPanelPadding) + (static_cast<float>(visible) * line) + line;
  const auto x = static_cast<float>(kPadding);
  // Список стоит вплотную над полем ввода: его нижняя кромка на верхней
  // рамке поля, поверх строк лога (панель лога рисуется раньше).
  const float y = std::max(0.0F, field_top - height - 2.0F);
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + kPanelPadding;
  auto cursor_y = y + kPanelPadding;
  const ScrollbarMetrics scroll_bar = ComputeScrollbar(
      total, kChatSuggestVisibleRows, first,
      x + width - kPanelPadding - kScrollbarWidth, cursor_y, kScrollbarWidth,
      (static_cast<float>(visible) * line) - 2.0F);
  if (scrollbar != nullptr) {
    *scrollbar = scroll_bar;
  }
  for (std::size_t i = first; i < first + visible; ++i) {
    const bool is_selected = i == selected;
    if (is_selected) {
      constexpr SDL_Color selected_row{
          .r = 0x2a,
          .g = 0x36,
          .b = 0x4c,
          .a = 0xc0,
      };
      const SDL_FRect bar{
          x + 4.0F,
          cursor_y - 1.0F,
          width - 8.0F,
          text->LineHeight() + 2.0F,
      };
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      FillRoundedRect(renderer, bar, kChipRadius, selected_row);
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
    const float name_width = text->Measure(entries[i].name).width;
    text->Draw(entries[i].name, left, cursor_y,
               is_selected ? kInputText : kAuthorText, content_width);
    text->Draw(entries[i].purpose, left + name_width + 12.0F, cursor_y,
               is_selected ? kLogText : kHintText,
               std::max(0.0F, content_width - name_width - 12.0F));
    cursor_y += line;
  }
  // Полоса рисуется после строк, чтобы подсветка выбранной строки не
  // перекрывала бегунок.
  DrawScrollbar(renderer, scroll_bar);
  text->Draw(strings::kSuggestHint, left, cursor_y, kHintText, content_width);
}

}  // namespace dnd
