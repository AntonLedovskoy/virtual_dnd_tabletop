#include "core/exit_dialog.h"

namespace dnd {

namespace {

auto IsExitDialogButton(ExitDialogButton button) -> bool {
  return button == ExitDialogButton::kExit || button == ExitDialogButton::kStay;
}

}  // namespace

ExitDialogState::ExitDialogState() { SyncFocus(); }

auto ExitDialogState::Open() -> void {
  for (auto& button : buttons_) {
    button.CancelPress();
  }
  captured_ = ExitDialogButton::kNone;
  focus_ = ExitDialogButton::kExit;
  SyncFocus();
}

auto ExitDialogState::Cancel() -> void { CancelPress(); }

auto ExitDialogState::CancelPress() -> void {
  for (auto& button : buttons_) {
    button.CancelPress();
  }
  captured_ = ExitDialogButton::kNone;
}

auto ExitDialogState::CycleFocus() -> void {
  // Кнопок две: любое направление меняет фокус на соседнюю, круг замкнут.
  focus_ = focus_ == ExitDialogButton::kExit ? ExitDialogButton::kStay
                                             : ExitDialogButton::kExit;
  SyncFocus();
}

auto ExitDialogState::SetFocus(ExitDialogButton button) -> void {
  if (!IsExitDialogButton(button)) {
    return;
  }
  focus_ = button;
  SyncFocus();
}

auto ExitDialogState::Focused() const -> ExitDialogButton { return focus_; }

auto ExitDialogState::Hover(ExitDialogButton button) -> void {
  for (std::size_t i = 0; i < kExitDialogButtonCount; ++i) {
    buttons_[i].Hover(static_cast<ExitDialogButton>(i) == button);
  }
}

auto ExitDialogState::Press(ExitDialogButton button) -> bool {
  if (!IsExitDialogButton(button)) {
    return false;
  }
  if (!buttons_[ExitDialogButtonIndex(button)].Press(true)) {
    return false;
  }
  captured_ = button;
  return true;
}

auto ExitDialogState::Release(ExitDialogButton button) -> bool {
  if (captured_ == ExitDialogButton::kNone) {
    return false;
  }
  const ExitDialogButton captured = captured_;
  captured_ = ExitDialogButton::kNone;
  return buttons_[ExitDialogButtonIndex(captured)].Release(button == captured);
}

auto ExitDialogState::Button(ExitDialogButton button) const
    -> const ButtonState& {
  return buttons_[ExitDialogButtonIndex(button)];
}

auto ExitDialogState::SyncFocus() -> void {
  for (std::size_t i = 0; i < kExitDialogButtonCount; ++i) {
    buttons_[i].Focus(static_cast<ExitDialogButton>(i) == focus_);
  }
}

}  // namespace dnd
