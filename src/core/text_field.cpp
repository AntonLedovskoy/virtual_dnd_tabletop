#include "core/text_field.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dnd {

auto CaretBlink::Reset(double now) -> void { start_ = now; }

auto CaretBlink::Visible(double now) const -> bool {
  const double elapsed = now - start_;
  if (elapsed < 0.0) {
    return true;
  }
  // Каждая половина периода переключает видимость: 0..0.5 видна, 0.5..1 скрыта.
  const auto phase = static_cast<std::int64_t>(elapsed / kCaretBlinkSeconds);
  return phase % 2 == 0;
}

TextFieldState::TextFieldState(std::size_t max_bytes) : edit(max_bytes) {}

auto TextFieldState::Focus(double now) -> void {
  focused = true;
  dragging = false;
  composition.clear();
  edit.SetCaret(edit.Size());
  blink.Reset(now);
}

auto TextFieldState::Blur() -> void {
  focused = false;
  dragging = false;
  composition.clear();
  edit.Collapse();
}

auto TextFieldState::Touch(double now) -> void {
  blink.Reset(now);
  if (!focused) {
    focused = true;
  }
}

auto TextFieldState::SetComposition(std::string_view text) -> void {
  composition.assign(text);
}

auto TextFieldState::ClearComposition() -> void { composition.clear(); }

auto ClampFieldScroll(float scroll_x, float caret_x, float text_width,
                      float width) -> float {
  if (width <= 0.0F || text_width <= width) {
    return 0.0F;
  }
  const float max_scroll = text_width - width;
  float scroll = std::clamp(scroll_x, 0.0F, max_scroll);
  // Каретка справа: прокручиваем так, чтобы от неё остался запас.
  if (caret_x > scroll + width - kFieldScrollMargin) {
    scroll = caret_x - width + kFieldScrollMargin;
  }
  // Каретка слева: прокручиваем к её началу.
  scroll = std::min(scroll, caret_x);
  return std::clamp(scroll, 0.0F, max_scroll);
}

}  // namespace dnd
