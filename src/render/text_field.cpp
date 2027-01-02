#include "render/text_field.h"

#include <algorithm>
#include <cmath>

#include "core/utf8.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"

namespace dnd {
namespace {

constexpr SDL_Color kFieldBackground{
    .r = 0x0c,
    .g = 0x0c,
    .b = 0x12,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kFieldBorder{
    .r = 0x3a,
    .g = 0x3a,
    .b = 0x48,
    .a = SDL_ALPHA_OPAQUE,
};
// Наведение: заметно светлее покоя, но не спорит с двухпиксельной рамкой
// фокуса — она остаётся единственным ярким синим акцентом.
constexpr SDL_Color kFieldBorderHovered{
    .r = 0x5a,
    .g = 0x5a,
    .b = 0x72,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kFieldBorderFocused{
    .r = 0x6c,
    .g = 0xa8,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kFieldText{
    .r = 0xdc,
    .g = 0xdc,
    .b = 0xe4,
    .a = SDL_ALPHA_OPAQUE,
};
constexpr SDL_Color kFieldPlaceholder{
    .r = 0x80,
    .g = 0x80,
    .b = 0x90,
    .a = SDL_ALPHA_OPAQUE,
};
// Выделение читается и на тёмном фоне, и под белым текстом: полупрозрачная
// плашка заметно светлее фона поля, но не глушит буквы.
constexpr SDL_Color kFieldSelection{.r = 0x3a, .g = 0x62, .b = 0xa8, .a = 0xc8};
constexpr SDL_Color kFieldCaret{
    .r = 0xff,
    .g = 0xff,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};

auto MaskText(std::string_view value) -> std::string {
  std::string mask;
  mask.assign(CountCodePoints(value), '*');
  return mask;
}

// Клип поля сужается до уже включённого клипа вызывающего: панель листа
// кладёт поля под общую область прокрутки, и поле не должно из неё вылезать.
auto SetClip(SDL_Renderer* renderer, const SDL_FRect& area,
             const SDL_Rect& outer) -> void {
  SDL_Rect clip{};
  clip.x = static_cast<int>(std::floor(area.x));
  clip.y = static_cast<int>(std::floor(area.y));
  clip.w = std::max(0, static_cast<int>(std::ceil(area.w)));
  clip.h = std::max(0, static_cast<int>(std::ceil(area.h)));
  if (outer.w > 0 && outer.h > 0) {
    const int left = std::max(clip.x, outer.x);
    const int top = std::max(clip.y, outer.y);
    const int right = std::min(clip.x + clip.w, outer.x + outer.w);
    const int bottom = std::min(clip.y + clip.h, outer.y + outer.h);
    clip = SDL_Rect{
        left,
        top,
        std::max(0, right - left),
        std::max(0, bottom - top),
    };
  }
  SDL_SetRenderClipRect(renderer, &clip);
}

// Возвращает клип, который был у renderer до поля: nullptr — клипа не было.
auto CurrentClip(SDL_Renderer* renderer) -> SDL_Rect {
  SDL_Rect clip{};
  if (!SDL_GetRenderClipRect(renderer, &clip)) {
    return SDL_Rect{};
  }
  if (clip.w <= 0 || clip.h <= 0) {
    return SDL_Rect{};
  }
  return clip;
}

}  // namespace

auto TextFieldTextRect(const SDL_FRect& rect) -> SDL_FRect {
  return SDL_FRect{
      .x = rect.x + kTextFieldPaddingX,
      .y = rect.y,
      .w = std::max(0.0F, rect.w - (2.0F * kTextFieldPaddingX)),
      .h = rect.h,
  };
}

auto MeasureTextField(TextRenderer& text, std::string_view value, bool password)
    -> TextFieldMetrics {
  TextFieldMetrics metrics;
  const std::size_t count = CountCodePoints(value);
  metrics.boundary_x.reserve(count + 1);
  metrics.boundary_byte.reserve(count + 1);
  metrics.boundary_x.push_back(0.0F);
  metrics.boundary_byte.push_back(0);

  std::size_t offset = 0;
  if (password) {
    // Маска: все звёздочки одной ширины, поэтому x считается умножением.
    const float star = text.Measure(std::string_view("*")).width;
    for (std::size_t index = 1; index <= count; ++index) {
      offset = NextCodePointStart(value, offset);
      metrics.boundary_x.push_back(star * static_cast<float>(index));
      metrics.boundary_byte.push_back(offset);
    }
    return metrics;
  }
  std::string prefix;
  prefix.reserve(value.size());
  while (offset < value.size()) {
    const std::size_t next = NextCodePointStart(value, offset);
    prefix.append(value.substr(offset, next - offset));
    offset = next;
    metrics.boundary_x.push_back(text.Measure(prefix).width);
    metrics.boundary_byte.push_back(offset);
  }
  return metrics;
}

auto BoundaryIndexAtX(const TextFieldMetrics& metrics, float x) -> std::size_t {
  if (metrics.boundary_x.empty()) {
    return 0;
  }
  std::size_t best = 0;
  for (std::size_t index = 0; index < metrics.boundary_x.size(); ++index) {
    if (metrics.boundary_x[index] <= x) {
      best = index;
    } else {
      break;
    }
  }
  if (best + 1 < metrics.boundary_x.size()) {
    const float left = metrics.boundary_x[best];
    const float right = metrics.boundary_x[best + 1];
    // Клик ближе к правой границе — каретка после символа, а не до него.
    if (x - left > (right - left) / 2.0F) {
      return best + 1;
    }
  }
  return best;
}

auto BoundaryIndexOfByte(const TextFieldMetrics& metrics, std::size_t byte)
    -> std::size_t {
  for (std::size_t index = 0; index < metrics.boundary_byte.size(); ++index) {
    if (metrics.boundary_byte[index] == byte) {
      return index;
    }
  }
  return metrics.boundary_byte.empty() ? 0 : metrics.boundary_byte.size() - 1;
}

auto TextFieldCache::Get(TextRenderer& text, std::string_view value,
                         bool password) -> const TextFieldMetrics& {
  if (!valid_ || password_ != password || text_ != value) {
    metrics_ = MeasureTextField(text, value, password);
    text_.assign(value);
    password_ = password;
    valid_ = true;
  }
  return metrics_;
}

auto TextFieldCache::Invalidate() -> void {
  valid_ = false;
  text_.clear();
}

auto DefaultTextFieldStyle() -> TextFieldStyle {
  return TextFieldStyle{
      .background = kFieldBackground,
      .border = kFieldBorder,
      .border_hovered = kFieldBorderHovered,
      .border_focused = kFieldBorderFocused,
      .text = kFieldText,
      .placeholder = kFieldPlaceholder,
      .selection = kFieldSelection,
      .caret = kFieldCaret,
  };
}

auto DrawTextField(SDL_Renderer* renderer, TextRenderer* text,
                   TextFieldCache& cache, const SDL_FRect& rect,
                   const TextFieldView& view, const TextFieldStyle& style)
    -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  if (rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  // Рамка фокуса — два пикселя: у однопиксельной рамки на дуге скругления нет
  // ни одного пикселя с полным покрытием, и угол выглядит выщербленным.
  const SDL_Color idle_border =
      view.hovered ? style.border_hovered : style.border;
  const SDL_Color border = view.focused ? style.border_focused : idle_border;
  if (view.focused) {
    FillRoundedRect(renderer, rect, kFieldRadius, style.background);
    StrokeRoundedRect(renderer, rect, kFieldRadius, 2.0F * kShapeBorder,
                      style.border_focused);
  } else {
    DrawPanelBox(renderer, rect, style.background, border, kFieldRadius);
  }
  if (!view.label.empty()) {
    text->Draw(view.label, rect.x, rect.y - view.label_offset,
               (view.focused || view.hovered) ? border : style.placeholder,
               rect.w);
  }

  const SDL_FRect inner = TextFieldTextRect(rect);
  const float line_height = text->LineHeight();
  const float text_y = inner.y + ((inner.h - line_height) / 2.0F);
  const std::string shown =
      view.password ? MaskText(view.text) : std::string(view.text);

  const SDL_Rect outer = CurrentClip(renderer);
  SetClip(renderer, inner, outer);

  const TextFieldMetrics* metrics = nullptr;
  if (view.focused) {
    metrics = &cache.Get(*text, view.text, view.password);
    const std::size_t start = std::min(view.caret, view.anchor);
    const std::size_t end = std::max(view.caret, view.anchor);
    if (start != end) {
      const std::size_t start_index = BoundaryIndexOfByte(*metrics, start);
      const std::size_t end_index = BoundaryIndexOfByte(*metrics, end);
      const float left =
          inner.x - view.scroll_x + metrics->boundary_x[start_index];
      const float right =
          inner.x - view.scroll_x + metrics->boundary_x[end_index];
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(renderer, style.selection.r, style.selection.g,
                             style.selection.b, style.selection.a);
      const SDL_FRect plate{
          .x = left,
          .y = text_y,
          .w = right - left,
          .h = line_height,
      };
      SDL_RenderFillRect(renderer, &plate);
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
  }

  // Композиция IME вставляется в позицию каретки: префикс, состав с
  // подчёркиванием и хвост строки. Каретка стоит в конце состава.
  const bool composing =
      view.focused && !view.password && !view.composition.empty();
  float caret_x = inner.x - view.scroll_x;
  if (composing) {
    const std::size_t caret_byte = std::min(view.caret, view.text.size());
    const std::string prefix(view.text.substr(0, caret_byte));
    const float prefix_w = text->Measure(prefix).width;
    const float comp_w = text->Measure(view.composition).width;
    const float base_x = inner.x - view.scroll_x;
    if (!prefix.empty()) {
      text->Draw(prefix, base_x, text_y, style.text);
    }
    text->Draw(view.composition, base_x + prefix_w, text_y, style.text);
    if (caret_byte < view.text.size()) {
      text->Draw(view.text.substr(caret_byte), base_x + prefix_w + comp_w,
                 text_y, style.text);
    }
    SDL_SetRenderDrawColor(renderer, style.caret.r, style.caret.g,
                           style.caret.b, style.caret.a);
    const SDL_FRect underline{
        .x = base_x + prefix_w,
        .y = text_y + line_height - 2.0F,
        .w = comp_w,
        .h = 1.5F,
    };
    SDL_RenderFillRect(renderer, &underline);
    caret_x = base_x + prefix_w + comp_w;
  } else if (shown.empty()) {
    if (!view.placeholder.empty()) {
      text->Draw(view.placeholder, inner.x, text_y, style.placeholder);
    }
  } else {
    text->Draw(shown, inner.x - view.scroll_x, text_y, style.text);
    if (view.focused && metrics != nullptr) {
      const std::size_t caret_index =
          BoundaryIndexOfByte(*metrics, std::min(view.caret, view.text.size()));
      caret_x = inner.x - view.scroll_x + metrics->boundary_x[caret_index];
    }
  }

  if (view.focused && view.caret_visible && (composing || metrics != nullptr)) {
    SDL_SetRenderDrawColor(renderer, style.caret.r, style.caret.g,
                           style.caret.b, style.caret.a);
    const SDL_FRect caret{
        .x = caret_x,
        .y = text_y,
        .w = kTextFieldCaretWidth,
        .h = line_height,
    };
    SDL_RenderFillRect(renderer, &caret);
  }

  SDL_SetRenderClipRect(renderer,
                        outer.w > 0 && outer.h > 0 ? &outer : nullptr);
}

auto DrawFieldWidget(SDL_Renderer* renderer, TextRenderer* text,
                     TextFieldCache& cache, const SDL_FRect& rect,
                     TextFieldState* field, std::string_view value, double now,
                     const TextFieldWidgetOptions& options) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  std::string_view shown = value;
  std::size_t caret = 0;
  std::size_t anchor = 0;
  float scroll_x = 0.0F;
  bool focused = false;
  bool caret_visible = false;
  std::string_view composition;
  if (field != nullptr) {
    shown = field->edit.Text();
    const SDL_FRect inner = TextFieldTextRect(rect);
    const TextFieldMetrics& metrics = cache.Get(*text, shown, options.password);
    // Прокрутку держим только у сфокусированного поля: иначе ушёл бы текст у
    // поля, в котором никто не набирает.
    if (field->focused) {
      const std::size_t boundary =
          BoundaryIndexOfByte(metrics, field->edit.Caret());
      field->scroll_x =
          ClampFieldScroll(field->scroll_x, metrics.boundary_x[boundary],
                           metrics.boundary_x.back(), inner.w);
    } else {
      field->scroll_x = 0.0F;
    }
    caret = field->edit.Caret();
    anchor = field->edit.Anchor();
    scroll_x = field->scroll_x;
    focused = field->focused;
    caret_visible = field->blink.Visible(now);
    composition = field->composition;
  }
  const TextFieldView view{
      .text = shown,
      .caret = caret,
      .anchor = anchor,
      .scroll_x = scroll_x,
      .focused = focused,
      .hovered = options.hovered,
      .caret_visible = caret_visible,
      .password = options.password,
      .placeholder = options.placeholder,
      .label = options.label,
      .composition = composition,
      .label_offset = options.label_offset,
  };
  DrawTextField(renderer, text, cache, rect, view, DefaultTextFieldStyle());
}

auto CaretByteAt(TextFieldCache& cache, TextRenderer& text,
                 const SDL_FRect& rect, const TextFieldView& view, float px)
    -> std::size_t {
  const SDL_FRect inner = TextFieldTextRect(rect);
  const TextFieldMetrics& metrics = cache.Get(text, view.text, view.password);
  const float x = px - inner.x + view.scroll_x;
  const std::size_t index = BoundaryIndexAtX(metrics, x);
  if (index >= metrics.boundary_byte.size()) {
    return view.text.size();
  }
  return metrics.boundary_byte[index];
}

}  // namespace dnd
