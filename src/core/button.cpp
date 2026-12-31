#include "core/button.h"

namespace dnd {

auto ButtonState::Hover(bool inside) -> void {
  if (inside) {
    hovered_ = true;
    if (pressed_ && outside_) {
      // Курсор вернулся в кнопку: жест снова «продавлен».
      outside_ = false;
    }
    return;
  }
  hovered_ = false;
  if (pressed_) {
    // Нажатие началось внутри, а курсор ушёл — жест можно отменить.
    outside_ = true;
  }
}

auto ButtonState::Press(bool inside) -> bool {
  if (!enabled_) {
    // Выключенная кнопка не захватывает жест.
    return false;
  }
  if (!inside) {
    pressed_ = false;
    outside_ = false;
    return false;
  }
  pressed_ = true;
  outside_ = false;
  return true;
}

auto ButtonState::Release(bool inside) -> bool {
  if (!pressed_) {
    return false;
  }
  // Клик — только если нажатие началось внутри и отпускание внутри.
  const bool click = inside && !outside_;
  pressed_ = false;
  outside_ = false;
  return click;
}

auto ButtonState::Focus(bool focused) -> void { focused_ = focused; }

auto ButtonState::SetEnabled(bool enabled) -> void {
  if (enabled == enabled_) {
    return;
  }
  enabled_ = enabled;
  if (!enabled_) {
    // Выключение снимает захват: серая кнопка не кликает.
    pressed_ = false;
    outside_ = false;
  }
}

auto ButtonState::CancelPress() -> void {
  pressed_ = false;
  outside_ = false;
}

auto ButtonState::Visual() const -> ButtonVisual {
  if (!enabled_) {
    return ButtonVisual::kDisabled;
  }
  if (pressed_ && outside_) {
    return ButtonVisual::kPressedOutside;
  }
  if (pressed_) {
    return ButtonVisual::kPressed;
  }
  if (hovered_) {
    return ButtonVisual::kHover;
  }
  return ButtonVisual::kIdle;
}

auto ButtonState::Focused() const -> bool { return focused_; }

auto ButtonState::Pressed() const -> bool { return pressed_; }

}  // namespace dnd
