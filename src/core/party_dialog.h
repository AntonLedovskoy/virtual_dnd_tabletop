#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/button.h"

namespace dnd {

// Кнопки диалога партии от другой версии кампании в меню хоста. kNone — мимо
// кнопок (пустая клетка диалога), в массиве машин его нет.
enum class PartyDialogButton : std::uint8_t {
  kAccept = 0,    // «Принять» — продолжить чужую партию
  kNewParty = 1,  // «Начать новую» — сбросить партию
  kNone = 2,
};

inline constexpr std::size_t kPartyDialogButtonCount = 2;

// Состояние диалога выбора партии: фокус и машины кнопок. Без SDL, поэтому
// переходы (Tab, Enter, Esc, мышь) проверяются core_tests. При открытии фокус
// на «Принять»: без смены фокуса Enter продолжает партию.
class PartyDialogState {
 public:
  PartyDialogState();

  // Открыть диалог заново: нажатия отменены, фокус на «Принять».
  auto Open() -> void;
  // Закрыть диалог (Esc): нажатия отменены, клика не будет.
  auto Cancel() -> void;

  // Tab/Shift+Tab: фокус ходит по кругу между двумя кнопками. Стрелки фокус
  // не переводят — правило виджетов интерфейса.
  auto CycleFocus() -> void;
  auto SetFocus(PartyDialogButton button) -> void;
  [[nodiscard]] auto Focused() const -> PartyDialogButton;

  // Мышь: наведение по кнопке под курсором (kNone — мимо обеих).
  auto Hover(PartyDialogButton button) -> void;
  // Нажатие ЛКМ по кнопке; true — жест захвачен.
  auto Press(PartyDialogButton button) -> bool;
  // Отпускание ЛКМ: true — клик по захваченной кнопке.
  auto Release(PartyDialogButton button) -> bool;
  // Потеря фокуса окна: захват снят, клика не будет.
  auto CancelPress() -> void;

  [[nodiscard]] auto Button(PartyDialogButton button) const
      -> const ButtonState&;

 private:
  auto SyncFocus() -> void;

  std::array<ButtonState, kPartyDialogButtonCount> buttons_{};
  PartyDialogButton focus_ = PartyDialogButton::kAccept;
  PartyDialogButton captured_ = PartyDialogButton::kNone;
};

// Номер машины кнопки в массиве; kNone — мимо, за пределами массива.
[[nodiscard]] constexpr auto PartyDialogButtonIndex(PartyDialogButton button)
    -> std::size_t {
  return static_cast<std::size_t>(button);
}

}  // namespace dnd
