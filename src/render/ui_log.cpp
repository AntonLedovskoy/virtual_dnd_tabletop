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
#include "core/abilities.h"
#include "core/attack.h"
#include "core/conditions.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/snapshot.h"
#include "core/spell.h"
#include "core/units.h"
#include "render/shape_renderer.h"
#include "render/text_field.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

namespace {

// Раскладка нижней панели: её верх, строка ввода под логом и верх рамки поля
// чата. Вынесена, чтобы DrawLogPanel и ChatInputTop мерили одинаково.
struct LogPanelMetrics {
  float panel_top = 0.0F;
  float input_y = 0.0F;
  float field_top = 0.0F;
  float max_text_width = 0.0F;
  int line_height = 16;
};

auto ComputeLogPanelMetrics(int window_width, int window_height,
                            TextRenderer* text, bool typing,
                            std::string_view hint) -> LogPanelMetrics {
  LogPanelMetrics layout;
  // Ширина текста — вся внутренняя ширина панели минус место под полосу
  // прокрутки лога справа: подсказка переносится по ширине панели, а не
  // уже её.
  layout.max_text_width = static_cast<float>(window_width - (2 * kPadding)) -
                          (kScrollbarWidth + 4.0F);
  layout.line_height =
      text != nullptr ? static_cast<int>(text->LineHeight()) : 16;
  // Место под строку ввода и подсказку считается одинаково: число строк
  // берётся из подсказки и при активной строке ввода (не меньше одной).
  // Иначе открытие чата сжимало панель, когда подсказка переносится на
  // вторую строку, и лог прыгал вниз.
  int hint_line_count = 1;
  if (text != nullptr) {
    hint_line_count = 0;
    if (!hint.empty()) {
      const float hint_height =
          text->Measure(hint, layout.max_text_width).height;
      const float row_height =
          std::max(1.0F, text->LineHeight() + kLineSpacing);
      hint_line_count =
          std::max(1, static_cast<int>(std::ceil(hint_height / row_height)));
    }
  }
  if (typing) {
    hint_line_count = std::max(1, hint_line_count);
  }
  const int content_height =
      (kLogVisibleLines * (layout.line_height + kLineSpacing)) +
      (hint_line_count * (layout.line_height + kLineSpacing));
  const int panel_height = content_height + (2 * kPadding);
  layout.panel_top = static_cast<float>(window_height - panel_height);
  layout.input_y = layout.panel_top + static_cast<float>(kPadding) +
                   static_cast<float>(kLogVisibleLines *
                                      (layout.line_height + kLineSpacing));
  // Рамка поля выступает на 3 px выше строки ввода.
  layout.field_top = layout.input_y - 3.0F;
  return layout;
}

// Прямоугольник поля чата при активном наборе: одна геометрия для
// отрисовки, проверки наведения и попадания мышью.
auto ChatFieldRect(int window_width, int window_height, TextRenderer* text,
                   std::string_view hint) -> SDL_FRect {
  constexpr std::string_view k_prompt = "> ";
  const LogPanelMetrics layout =
      ComputeLogPanelMetrics(window_width, window_height, text, true, hint);
  const float prompt_width =
      text != nullptr ? text->Measure(k_prompt).width : 0.0F;
  const float field_width = layout.max_text_width - prompt_width + 4.0F;
  return SDL_FRect{
      .x = static_cast<float>(kPadding) + prompt_width,
      .y = layout.field_top,
      .w = std::max(40.0F, field_width),
      .h = static_cast<float>(layout.line_height) + 8.0F,
  };
}

// Прямоугольник поля поиска модального журнала: строка под заголовком.
auto HistorySearchRect(int window_width, int window_height, TextRenderer* text)
    -> SDL_FRect {
  const HistoryLayout layout =
      BuildHistoryLayout(text, window_width, window_height);
  const float x = (static_cast<float>(window_width) - layout.width) / 2.0F;
  const float y = (static_cast<float>(window_height) - layout.height) / 2.0F;
  const float left = x + kHistoryPadding;
  const float content_width = layout.width - (2.0F * kHistoryPadding);
  const float prompt_width = text->Measure(strings::kLogHistorySearch).width;
  const float top = y + kHistoryPadding + layout.line_height;
  return SDL_FRect{
      .x = left + prompt_width,
      .y = top - 2.0F,
      .w = std::max(60.0F, content_width - prompt_width),
      .h = layout.line_height,
  };
}

}  // namespace

auto ChatInputTop(SDL_Renderer* renderer, TextRenderer* text,
                  std::string_view hint) -> float {
  int window_width = 0;
  int window_height = 0;
  if (renderer == nullptr ||
      !RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return 0.0F;
  }
  // Панель при наборе меряется по той же подсказке, что и в покое: размер
  // панели от активности строки ввода не зависит.
  return ComputeLogPanelMetrics(window_width, window_height, text, true, hint)
      .field_top;
}

auto LogPanelTop(SDL_Renderer* renderer, TextRenderer* text, bool typing,
                 std::string_view hint) -> float {
  int window_width = 0;
  int window_height = 0;
  if (renderer == nullptr ||
      !RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return 0.0F;
  }
  return ComputeLogPanelMetrics(window_width, window_height, text, typing, hint)
      .panel_top;
}

auto ChatInputBounds(SDL_Renderer* renderer, TextRenderer* text,
                     std::string_view hint) -> SDL_FRect {
  int window_width = 0;
  int window_height = 0;
  if (renderer == nullptr ||
      !RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return SDL_FRect{};
  }
  return ChatFieldRect(window_width, window_height, text, hint);
}

auto DrawLogPanel(SDL_Renderer* renderer, TextRenderer* text,
                  const std::vector<LogLine>& lines, bool typing,
                  TextFieldState* field, TextFieldCache& cache, double now,
                  std::string_view hint, int scroll, bool hovered,
                  ScrollbarMetrics* scrollbar) -> float {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0.0F;
  }
  if (window_width <= 0 || window_height <= 0) {
    return 0.0F;
  }

  const LogPanelMetrics layout =
      ComputeLogPanelMetrics(window_width, window_height, text, typing, hint);
  const float max_text_width = layout.max_text_width;
  const int line_height = layout.line_height;
  const auto panel_top = layout.panel_top;

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  // Лог во всю ширину окна: панель выходит за края на радиус скругления,
  // поэтому углы срезаны окном и видны прямые края и верхняя рамка, как и
  // раньше, но рисует их общий DrawPanelBox.
  const SDL_FRect panel{
      .x = -kPanelRadius,
      .y = panel_top,
      .w = static_cast<float>(window_width) + (2.0F * kPanelRadius),
      .h = static_cast<float>(window_height) - panel_top + kPanelRadius,
  };
  DrawPanelBox(renderer, panel, kPanelBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const int total = static_cast<int>(lines.size());
  const int max_scroll = std::max(0, total - kLogVisibleLines);
  const int offset = std::clamp(scroll, 0, max_scroll);
  const int first_line = std::max(0, total - kLogVisibleLines - offset);
  const int last_line = std::min(total, first_line + kLogVisibleLines);
  auto y = panel_top + static_cast<float>(kPadding);
  for (int i = first_line; i < last_line; ++i) {
    const LogLine& line = lines[static_cast<std::size_t>(i)];
    const auto left = static_cast<float>(kPadding);
    auto x = left;
    const std::string time = FormatLogTime(line.timestamp);
    if (!time.empty() && text != nullptr) {
      const std::string prefix = "[" + time + "] ";
      text->Draw(prefix, x, y, kHintText, max_text_width);
      x += text->Measure(prefix).width;
    }
    if (!line.author.empty() && text != nullptr) {
      const std::string author = line.author + ":";
      const float available = max_text_width - (x - left);
      if (available > 0.0F) {
        text->Draw(author, x, y, kAuthorText, available);
      }
      x += text->Measure(author + " ").width;
    }
    const float text_width = max_text_width - (x - left);
    if (text != nullptr && text_width > 0.0F) {
      text->Draw(line.text, x, y, kLogText, text_width);
    }
    y += static_cast<float>(line_height + kLineSpacing);
  }
  // Полоса справа внутри панели: прокрутка идёт от новых строк, а бегунок
  // стоит по первой видимой строке сверху, как у остальных списков.
  const auto rows_height = static_cast<float>(
      kLogVisibleLines * (line_height + kLineSpacing) - kLineSpacing);
  const ScrollbarMetrics bar = ComputeScrollbar(
      static_cast<std::size_t>(total),
      static_cast<std::size_t>(kLogVisibleLines),
      static_cast<std::size_t>(max_scroll - offset),
      static_cast<float>(window_width - kPadding) - kScrollbarWidth,
      panel_top + static_cast<float>(kPadding), kScrollbarWidth, rows_height);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }

  const float input_y = layout.input_y;
  if (text != nullptr) {
    if (typing && field != nullptr) {
      // Строка чата — обычное поле: каретка мигает, выделение видно, длинная
      // строка прокручивается, а не уезжает за край панели. Приглашение «> »
      // стоит вне поля: рамка не должна его съедать.
      constexpr std::string_view k_prompt = "> ";
      const float prompt_width = text->Measure(k_prompt).width;
      text->Draw(k_prompt, static_cast<float>(kPadding), input_y, kInputText,
                 prompt_width + 1.0F);
      // Поле чата рисуется общим виджетом поля ввода: фокус, наведение,
      // каретка, выделение, прокрутка и IME одинаковы во всех окнах.
      const SDL_FRect rect =
          ChatFieldRect(window_width, window_height, text, hint);
      DrawFieldWidget(renderer, text, cache, rect, field, {}, now,
                      TextFieldWidgetOptions{.hovered = hovered});
    } else if (offset > 0) {
      const std::string scrolled = std::string(strings::kLogScrolledPrefix) +
                                   std::to_string(offset) +
                                   std::string(strings::kLogScrolledSuffix);
      text->Draw(scrolled, static_cast<float>(kPadding), input_y, kHintText,
                 max_text_width);
    } else if (!hint.empty()) {
      text->DrawWrapped(hint, static_cast<float>(kPadding), input_y, kHintText,
                        max_text_width);
    }
  }
  return panel_top;
}

auto LogHistorySearchBounds(SDL_Renderer* renderer, TextRenderer* text)
    -> SDL_FRect {
  if (renderer == nullptr || text == nullptr) {
    return SDL_FRect{};
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return SDL_FRect{};
  }
  return HistorySearchRect(window_width, window_height, text);
}

auto DrawLogHistoryPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<HistoryLine>& lines,
                         const std::vector<std::size_t>& matches,
                         TextFieldState& field, TextFieldCache& cache,
                         double now, bool hovered, int scroll,
                         ScrollbarMetrics* scrollbar) -> void {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const HistoryLayout layout =
      BuildHistoryLayout(text, window_width, window_height);
  const float line_height = layout.line_height;
  const float width = layout.width;
  const float height = layout.height;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + kHistoryPadding;
  const float content_width = width - (2.0F * kHistoryPadding);
  auto cursor_y = y + kHistoryPadding;
  text->Draw(strings::kLogHistoryTitle, left, cursor_y, kInputText,
             content_width);
  cursor_y += line_height;
  // Поле поиска — общий виджет поля ввода: приглашение стоит вне рамки,
  // чтобы рамка не съедала его.
  text->Draw(strings::kLogHistorySearch, left, cursor_y, kInputText,
             content_width);
  DrawFieldWidget(renderer, text, cache,
                  HistorySearchRect(window_width, window_height, text), &field,
                  {}, now, TextFieldWidgetOptions{.hovered = hovered});
  cursor_y += line_height;

  std::string count;
  if (lines.empty()) {
    count = std::string(strings::kLogHistoryEmpty);
  } else if (field.edit.Text().empty()) {
    count =
        std::string(strings::kLogHistoryCount) + std::to_string(lines.size());
  } else {
    count = std::string(strings::kLogHistoryFound) +
            std::to_string(matches.size()) +
            std::string(strings::kLogHistoryOf) + std::to_string(lines.size());
  }
  text->Draw(count, left, cursor_y, kHintText, content_width);
  cursor_y += line_height;

  const int total = static_cast<int>(matches.size());
  const int max_scroll = std::max(0, total - layout.rows);
  const int offset = std::clamp(scroll, 0, max_scroll);
  const int first = std::max(0, total - layout.rows - offset);
  const int last = std::min(total, first + layout.rows);
  const ScrollbarMetrics bar = ComputeScrollbar(
      matches.size(), static_cast<std::size_t>(layout.rows),
      static_cast<std::size_t>(max_scroll - offset),
      x + width - kHistoryPadding + 4.0F, cursor_y, kScrollbarWidth,
      std::max(1.0F, static_cast<float>(layout.rows) * line_height - 3.0F));
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
  for (int i = first; i < last; ++i) {
    const HistoryLine& line = lines[matches[static_cast<std::size_t>(i)]];
    if (line.header) {
      const std::string header =
          std::string(strings::kLogHistorySessionPrefix) + line.time +
          std::string(strings::kLogHistorySessionSuffix);
      text->Draw(header, left, cursor_y, kAuthorText, content_width);
    } else {
      auto row_x = left;
      if (!line.time.empty()) {
        const std::string stamp = "[" + line.time + "] ";
        text->Draw(stamp, left, cursor_y, kHintText, content_width);
        row_x += text->Measure(stamp).width;
      }
      if (!line.author.empty()) {
        const std::string author = line.author + ":";
        const float available = content_width - (row_x - left);
        if (available > 0.0F) {
          text->Draw(author, row_x, cursor_y, kAuthorText, available);
        }
        row_x += text->Measure(author + " ").width;
      }
      const float available = content_width - (row_x - left);
      if (available > 0.0F) {
        text->Draw(line.text, row_x, cursor_y, kLogText, available);
      }
    }
    cursor_y += line_height;
  }

  const float hint_y = y + height - kHistoryPadding - layout.hint_height;
  text->DrawWrapped(strings::kLogHistoryHint, left, hint_y, kHintText,
                    content_width);
}

auto LogHistoryVisibleRows(SDL_Renderer* renderer, TextRenderer* text) -> int {
  if (renderer == nullptr || text == nullptr) {
    return kLogHistoryVisibleRows;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return kLogHistoryVisibleRows;
  }
  return BuildHistoryLayout(text, window_width, window_height).rows;
}

}  // namespace dnd
