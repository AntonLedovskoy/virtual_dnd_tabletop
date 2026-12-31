#pragma once

#include <cstddef>
#include <string>
#include <string_view>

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
  // Незакоммиченный ввод IME (preedit): рисуется у каретки, в текст не входит.
  // Приходит из SDL_EVENT_TEXT_EDITING, коммит — обычный TEXT_INPUT.
  std::string composition;
  CaretBlink blink;

  explicit TextFieldState(std::size_t max_bytes = kUnlimitedTextBytes);

  // Фокус: каретка в конец, выделение снято, мигание заново — как при клике
  // мимо текста. Прокрутку пересчитывает отрисовка.
  auto Focus(double now) -> void;
  // Снятие фокуса: выделение складывается, чтобы после возврата не остался
  // подсвеченный кусок, которого игрок не выбирал; композиция сбрасывается.
  auto Blur() -> void;
  // Правка или движение каретки: мигание начинается с видимой фазы.
  auto Touch(double now) -> void;
  // Ввод IME: пустой текст снимает композицию. Каретка композиции не
  // хранится — она рисуется в конце preedit.
  auto SetComposition(std::string_view text) -> void;
  auto ClearComposition() -> void;
  [[nodiscard]] auto HasComposition() const -> bool {
    return !composition.empty();
  }
};

// Прокрутка, при которой каретка видна в поле шириной width (внутренняя
// ширина без отступов). Возвращает scroll_x в границах 0..(text_width-width):
// дальше сдвигать нечего.
[[nodiscard]] auto ClampFieldScroll(float scroll_x, float caret_x,
                                    float text_width, float width) -> float;
inline constexpr float kFieldScrollMargin = 8.0F;

}  // namespace dnd
