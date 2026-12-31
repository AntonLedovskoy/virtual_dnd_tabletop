#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/text_field.h"

namespace dnd {

// Предел строки чата в байтах.
inline constexpr std::size_t kMaxChatInputBytes = 200;

// Строка чата стола: открытие, набор UTF-8 с кареткой и выделением, отправка.
// Отделена от SDL, чтобы краевые случаи ввода проверялись тестами; текстом
// владеет TextEdit, поэтому правка возможна в любом месте строки.
class ChatInput {
 public:
  // now — время для мигания каретки; каретка встаёт в конец строки.
  auto Open(double now = 0.0) -> void;
  // Открывает с готовым текстом (Enter в режиме шаблона области).
  auto OpenWith(std::string_view prefix, double now = 0.0) -> void;
  auto Close() -> void;
  auto Append(std::string_view text, double now = 0.0) -> void;
  auto Backspace() -> void;
  // Возвращает набранное и очищает строку; активность не меняет.
  [[nodiscard]] auto Take() -> std::string;

  [[nodiscard]] auto Active() const -> bool { return active_; }
  [[nodiscard]] auto Text() const -> std::string_view {
    return field_.edit.Text();
  }
  // Поле целиком: каретка, выделение, прокрутка и мигание живут здесь.
  [[nodiscard]] auto Field() -> TextFieldState& { return field_; }
  [[nodiscard]] auto Field() const -> const TextFieldState& { return field_; }

 private:
  bool active_ = false;
  TextFieldState field_{kMaxChatInputBytes};
};

}  // namespace dnd
