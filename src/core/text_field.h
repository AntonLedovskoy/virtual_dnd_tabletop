#pragma once

#include <cstddef>
#include <string>

#include "core/text_edit.h"

namespace dnd {

// Каретка мигает: 500 мс видна, 500 мс скрыта. Любая правка или движение
// возвращает её к видимой фазе, иначе игрок вводит текст в «погасшее» поле.
inline constexpr double kCaretBlinkSeconds = 0.5;

class CaretBlink {
 public:
  auto Reset(double now) -> void;
  [[nodiscard]] auto Visible(double now) const -> bool;

 private:
  double start_ = 0.0;
};

// Состояние однострочного поля в интерфейсе: сама правка, фокус, прокрутка по
// горизонтали и мигание каретки. Правил поля (цифры, диапазоны) здесь нет:
// кандидата проверяет вызывающий слой, как и в TextEdit.
struct TextFieldState {
  TextEdit edit;
  bool focused = false;
  // На сколько пикселей текст сдвинут влево: каретка не уезжает за поле.
  float scroll_x = 0.0F;
  // ЛКМ тянет выделение: движение мыши продлевает его от якоря.
  bool dragging = false;
  CaretBlink blink;

  explicit TextFieldState(std::size_t max_bytes = kUnlimitedTextBytes);

  // Фокус: каретка в конец, выделение снято, мигание заново — как при клике
  // мимо текста. Прокрутку пересчитывает отрисовка.
  auto Focus(double now) -> void;
  // Снятие фокуса: выделение складывается, чтобы после возврата не остался
  // подсвеченный кусок, которого игрок не выбирал.
  auto Blur() -> void;
  // Правка или движение каретки: мигание начинается с видимой фазы.
  auto Touch(double now) -> void;
};

// Прокрутка, при которой каретка видна в поле шириной width (внутренняя
// ширина без отступов). Возвращает scroll_x в границах 0..(text_width-width):
// дальше сдвигать нечего.
[[nodiscard]] auto ClampFieldScroll(float scroll_x, float caret_x,
                                    float text_width, float width) -> float;
inline constexpr float kFieldScrollMargin = 8.0F;

}  // namespace dnd
