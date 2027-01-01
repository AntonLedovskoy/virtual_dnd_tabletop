#include "core/party_dialog.h"

namespace dnd {

namespace {

auto IsPartyDialogButton(PartyDialogButton button) -> bool {
  return button == PartyDialogButton::kAccept ||
         button == PartyDialogButton::kNewParty;
}

}  // namespace

PartyDialogState::PartyDialogState() { SyncFocus(); }

auto PartyDialogState::Open() -> void {
  for (auto& button : buttons_) {
    button.CancelPress();
  }
  captured_ = PartyDialogButton::kNone;
  focus_ = PartyDialogButton::kAccept;
  SyncFocus();
}

auto PartyDialogState::Cancel() -> void { CancelPress(); }

auto PartyDialogState::CancelPress() -> void {
  for (auto& button : buttons_) {
    button.CancelPress();
  }
  captured_ = PartyDialogButton::kNone;
}

auto PartyDialogState::CycleFocus() -> void {
  // Кнопок две: любое направление меняет фокус на соседнюю, круг замкнут.
  focus_ = focus_ == PartyDialogButton::kAccept ? PartyDialogButton::kNewParty
                                                : PartyDialogButton::kAccept;
  SyncFocus();
}

auto PartyDialogState::SetFocus(PartyDialogButton button) -> void {
  if (!IsPartyDialogButton(button)) {
    return;
  }
  focus_ = button;
  SyncFocus();
}

auto PartyDialogState::Focused() const -> PartyDialogButton { return focus_; }

auto PartyDialogState::Hover(PartyDialogButton button) -> void {
  for (std::size_t i = 0; i < kPartyDialogButtonCount; ++i) {
    buttons_[i].Hover(static_cast<PartyDialogButton>(i) == button);
  }
}

auto PartyDialogState::Press(PartyDialogButton button) -> bool {
  if (!IsPartyDialogButton(button)) {
    return false;
  }
  if (!buttons_[PartyDialogButtonIndex(button)].Press(true)) {
    return false;
  }
  captured_ = button;
  return true;
}

auto PartyDialogState::Release(PartyDialogButton button) -> bool {
  if (captured_ == PartyDialogButton::kNone) {
    return false;
  }
  const PartyDialogButton captured = captured_;
  captured_ = PartyDialogButton::kNone;
  return buttons_[PartyDialogButtonIndex(captured)].Release(button == captured);
}

auto PartyDialogState::Button(PartyDialogButton button) const
    -> const ButtonState& {
  return buttons_[PartyDialogButtonIndex(button)];
}

auto PartyDialogState::SyncFocus() -> void {
  for (std::size_t i = 0; i < kPartyDialogButtonCount; ++i) {
    buttons_[i].Focus(static_cast<PartyDialogButton>(i) == focus_);
  }
}

}  // namespace dnd
