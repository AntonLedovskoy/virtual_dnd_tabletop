#include "core/chat_input.h"

#include <utility>

namespace dnd {

auto ChatInput::Open(double now) -> void {
  active_ = true;
  field_.edit.SetText(std::string_view{});
  field_.Focus(now);
}

auto ChatInput::OpenWith(std::string_view prefix, double now) -> void {
  active_ = true;
  field_.edit.SetText(prefix);
  // Готовый текст — шаблон команды: каретка в конец, как после клика мимо.
  field_.Focus(now);
}

auto ChatInput::Close() -> void {
  active_ = false;
  field_.edit.SetText(std::string_view{});
  field_.Blur();
}

auto ChatInput::Append(std::string_view text, double now) -> void {
  field_.edit.Insert(text);
  field_.Touch(now);
}

auto ChatInput::Backspace() -> void { field_.edit.DeleteBackward(); }

auto ChatInput::Take() -> std::string {
  std::string text(field_.edit.Text());
  field_.edit.SetText(std::string_view{});
  return text;
}

}  // namespace dnd
