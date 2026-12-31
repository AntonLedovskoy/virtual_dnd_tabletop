#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/button.h"

namespace dnd {

// Кнопки диалога подтверждения выхода в стартовое меню. kNone — мимо кнопок
// (пустая клетка диалога), в массиве машин его нет.
enum class ExitDialogButton : std::uint8_t {
  kExit = 0,  // «Выйти в меню»
  kStay = 1,  // «Остаться»
  kNone = 2,
};

inline constexpr std::size_t kExitDialogButtonCount = 2;

// Состояние диалога выхода: фокус и машины кнопок. Без SDL, поэтому переходы
// (Tab, Enter, Esc, мышь) проверяются core_tests. При открытии фокус на
// «Выйти в меню» — Enter без смены фокуса выходит в меню, как и прежде.
class ExitDialogState {
 public:
  ExitDialogState();

  // Открыть диалог заново: нажатия отменены, фокус на «Выйти в меню».
  auto Open() -> void;
  // Закрыть диалог (Esc, «Остаться»): нажатия отменены, клика не будет.
  auto Cancel() -> void;

  // Tab/Shift+Tab: фокус ходит по кругу между двумя кнопками. Стрелки фокус
  // не переводят — правило виджетов интерфейса.
  auto CycleFocus() -> void;
  auto SetFocus(ExitDialogButton button) -> void;
  [[nodiscard]] auto Focused() const -> ExitDialogButton;

  // Мышь: наведение по кнопке под курсором (kNone — мимо обеих).
  auto Hover(ExitDialogButton button) -> void;
  // Нажатие ЛКМ по кнопке; true — жест захвачен.
  auto Press(ExitDialogButton button) -> bool;
  // Отпускание ЛКМ: true — клик по захваченной кнопке.
  auto Release(ExitDialogButton button) -> bool;
  // Потеря фокуса окна или Esc: захват снят, клика не будет.
  auto CancelPress() -> void;

  [[nodiscard]] auto Button(ExitDialogButton button) const
      -> const ButtonState&;

 private:
  auto SyncFocus() -> void;

  std::array<ButtonState, kExitDialogButtonCount> buttons_{};
  ExitDialogButton focus_ = ExitDialogButton::kExit;
  ExitDialogButton captured_ = ExitDialogButton::kNone;
};

// Номер машины кнопки в массиве; kNone — мимо, за пределами массива.
[[nodiscard]] constexpr auto ExitDialogButtonIndex(ExitDialogButton button)
    -> std::size_t {
  return static_cast<std::size_t>(button);
}

}  // namespace dnd
