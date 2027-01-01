#include "core/button.h"
#include "core/exit_dialog.h"
#include "core/party_dialog.h"
#include "test_support.h"

namespace {

auto TestButtonMachine() -> void {
  // Простой клик: hover → press → release внутри даёт клик.
  dnd::ButtonState plain;
  Expect(plain.Visual() == dnd::ButtonVisual::kIdle, "a button starts idle");
  Expect(!plain.Pressed() && !plain.Focused(), "a button starts calm");
  plain.Hover(true);
  Expect(plain.Visual() == dnd::ButtonVisual::kHover, "hover lights it");
  Expect(plain.Press(true), "press inside captures the gesture");
  Expect(plain.Visual() == dnd::ButtonVisual::kPressed,
         "pressed looks pressed");
  Expect(plain.Release(true), "release inside clicks");
  Expect(plain.Visual() == dnd::ButtonVisual::kHover,
         "after a click the hover survives");

  // Отпускание снаружи отменяет жест: клика нет, вид — как у покоя.
  dnd::ButtonState cancel;
  cancel.Hover(true);
  cancel.Press(true);
  cancel.Hover(false);
  Expect(cancel.Visual() == dnd::ButtonVisual::kPressedOutside,
         "leaving a pressed button shows the cancelled gesture");
  Expect(!cancel.Release(false), "release outside does not click");
  Expect(cancel.Visual() == dnd::ButtonVisual::kIdle,
         "after a cancelled click the button is idle");

  // Возврат курсора в нажатую кнопку снова «продавливает» её.
  dnd::ButtonState back;
  back.Press(true);
  back.Hover(false);
  Expect(back.Visual() == dnd::ButtonVisual::kPressedOutside,
         "the gesture is cancelled visually");
  back.Hover(true);
  Expect(back.Visual() == dnd::ButtonVisual::kPressed,
         "returning re-presses the button");
  Expect(back.Release(true), "release inside clicks after a round trip");

  // Нажатие мимо кнопки жеста не берёт.
  dnd::ButtonState outside;
  Expect(!outside.Press(false), "press outside does not capture");
  Expect(!outside.Pressed(), "press outside leaves the button calm");
  Expect(!outside.Release(false),
         "release after a press outside does not click");

  // Выключенная кнопка: серая, без захвата, hover не виден.
  dnd::ButtonState disabled;
  disabled.Hover(true);
  disabled.SetEnabled(false);
  Expect(disabled.Visual() == dnd::ButtonVisual::kDisabled,
         "a disabled button is grey");
  Expect(!disabled.Press(true), "a disabled button does not capture the press");
  Expect(!disabled.Release(true), "a disabled button never clicks");
  Expect(disabled.Visual() == dnd::ButtonVisual::kDisabled,
         "a disabled button stays grey on release");
  disabled.SetEnabled(true);
  // Курсор всё ещё над кнопкой: после включения виден hover.
  Expect(disabled.Visual() == dnd::ButtonVisual::kHover,
         "re-enabling under the cursor restores hover");
  Expect(disabled.Press(true), "a re-enabled button captures the press");
  dnd::ButtonState rearmed;
  rearmed.Hover(true);
  rearmed.SetEnabled(false);
  rearmed.Hover(false);
  rearmed.SetEnabled(true);
  Expect(rearmed.Visual() == dnd::ButtonVisual::kIdle,
         "re-enabling away from the cursor returns to idle");

  // Отпускание без нажатия ничего не кликает.
  dnd::ButtonState stray;
  Expect(!stray.Release(true), "release without a press does not click");
  Expect(!stray.Release(false),
         "release outside without a press does not click");

  // Фокус — отдельный признак для кольца: заливку он не меняет, поэтому
  // наведение и кольцо видны одновременно.
  dnd::ButtonState focused;
  focused.Focus(true);
  Expect(focused.Visual() == dnd::ButtonVisual::kIdle,
         "focus does not change the fill");
  Expect(focused.Focused(), "focus is remembered");
  focused.Hover(true);
  Expect(focused.Visual() == dnd::ButtonVisual::kHover,
         "hover fills a focused button");
  Expect(focused.Focused(), "hover keeps the focus ring");
  focused.Press(true);
  Expect(focused.Visual() == dnd::ButtonVisual::kPressed,
         "press wins over hover and focus");
  Expect(focused.Focused(), "press keeps the focus ring");
  focused.Focus(false);
  Expect(!focused.Focused(), "focus clears");
  focused.Release(true);
  Expect(focused.Visual() == dnd::ButtonVisual::kHover,
         "hover survives the click");

  // Отмена захвата (потеря фокуса окна, Esc): клик не случается.
  dnd::ButtonState lost;
  lost.Hover(true);
  lost.Press(true);
  lost.CancelPress();
  Expect(!lost.Pressed(), "cancel drops the capture");
  Expect(!lost.Release(true), "cancelled press never clicks");
  Expect(lost.Visual() == dnd::ButtonVisual::kHover, "cancel keeps the hover");

  // Увод курсора без нажатия просто гасит hover.
  dnd::ButtonState leave;
  leave.Hover(true);
  leave.Hover(false);
  Expect(leave.Visual() == dnd::ButtonVisual::kIdle,
         "leaving without a press returns to idle");

  // Выключение во время нажатия снимает захват.
  dnd::ButtonState off_while_pressed;
  off_while_pressed.Press(true);
  off_while_pressed.SetEnabled(false);
  Expect(!off_while_pressed.Pressed(), "disabling cancels the capture");
  Expect(!off_while_pressed.Release(true), "disabling prevents the click");
}

auto TestExitDialog() -> void {
  // Диалог открывается с фокусом на «Выйти в меню»: Enter без смены фокуса
  // выходит в меню, как и прежде.
  dnd::ExitDialogState dialog;
  Expect(dialog.Focused() == dnd::ExitDialogButton::kExit,
         "the exit dialog focuses the exit button on open");
  Expect(dialog.Button(dnd::ExitDialogButton::kExit).Focused(),
         "the exit button draws the focus ring");
  Expect(!dialog.Button(dnd::ExitDialogButton::kStay).Focused(),
         "the stay button has no focus ring");

  // Tab/Shift+Tab ходят по кругу между двумя кнопками.
  dialog.CycleFocus();
  Expect(dialog.Focused() == dnd::ExitDialogButton::kStay,
         "Tab moves focus to stay");
  Expect(dialog.Button(dnd::ExitDialogButton::kStay).Focused() &&
             !dialog.Button(dnd::ExitDialogButton::kExit).Focused(),
         "the focus ring follows the focus");
  dialog.CycleFocus();
  Expect(dialog.Focused() == dnd::ExitDialogButton::kExit,
         "the focus returns to exit");

  // Повторное открытие сбрасывает фокус на «Выйти в меню».
  dialog.CycleFocus();
  dialog.Open();
  Expect(dialog.Focused() == dnd::ExitDialogButton::kExit,
         "reopening resets the focus to exit");

  // Клик по кнопке: нажатие внутри и отпускание там же дают клик.
  dialog.SetFocus(dnd::ExitDialogButton::kStay);
  Expect(dialog.Press(dnd::ExitDialogButton::kStay),
         "pressing stay captures the gesture");
  Expect(dialog.Button(dnd::ExitDialogButton::kStay).Visual() ==
             dnd::ButtonVisual::kPressed,
         "the pressed button looks pressed");
  Expect(dialog.Release(dnd::ExitDialogButton::kStay),
         "releasing inside stay clicks it");
  Expect(dialog.Button(dnd::ExitDialogButton::kStay).Focused(),
         "clicking a button keeps focus on it");

  // Отпускание мимо захваченной кнопки клика не даёт, как и повторное.
  Expect(dialog.Press(dnd::ExitDialogButton::kExit),
         "pressing exit captures the gesture");
  Expect(!dialog.Release(dnd::ExitDialogButton::kStay),
         "releasing outside the captured button cancels the click");
  Expect(!dialog.Release(dnd::ExitDialogButton::kExit),
         "a cancelled press does not click on the next release");

  // Esc/закрытие снимает захват: клика не будет.
  Expect(dialog.Press(dnd::ExitDialogButton::kExit),
         "pressing exit again captures the gesture");
  dialog.Cancel();
  Expect(!dialog.Release(dnd::ExitDialogButton::kExit),
         "closing the dialog cancels the click");

  // Наведение: подсветка только у кнопки под курсором, kNone гасит обе.
  dialog.Hover(dnd::ExitDialogButton::kStay);
  Expect(dialog.Button(dnd::ExitDialogButton::kStay).Visual() ==
                 dnd::ButtonVisual::kHover &&
             dialog.Button(dnd::ExitDialogButton::kExit).Visual() ==
                 dnd::ButtonVisual::kIdle,
         "hover lights only the button under the cursor");
  dialog.Hover(dnd::ExitDialogButton::kNone);
  Expect(dialog.Button(dnd::ExitDialogButton::kStay).Visual() ==
             dnd::ButtonVisual::kIdle,
         "leaving both buttons clears the hover");

  // Нажатие мимо кнопок и фокус на kNone ничего не делают.
  dialog.SetFocus(dnd::ExitDialogButton::kNone);
  Expect(dialog.Focused() == dnd::ExitDialogButton::kStay,
         "a stray focus target is ignored");
  Expect(!dialog.Press(dnd::ExitDialogButton::kNone),
         "pressing outside the buttons does not capture");
}

auto TestPartyDialog() -> void {
  // Диалог партии открывается с фокусом на «Принять»: Enter без смены фокуса
  // продолжает чужую партию.
  dnd::PartyDialogState dialog;
  Expect(dialog.Focused() == dnd::PartyDialogButton::kAccept,
         "the party dialog focuses accept on open");
  Expect(dialog.Button(dnd::PartyDialogButton::kAccept).Focused(),
         "the accept button draws the focus ring");
  Expect(!dialog.Button(dnd::PartyDialogButton::kNewParty).Focused(),
         "the new party button has no focus ring");

  // Tab/Shift+Tab ходят по кругу между двумя кнопками.
  dialog.CycleFocus();
  Expect(dialog.Focused() == dnd::PartyDialogButton::kNewParty,
         "Tab moves focus to the new party button");
  Expect(dialog.Button(dnd::PartyDialogButton::kNewParty).Focused() &&
             !dialog.Button(dnd::PartyDialogButton::kAccept).Focused(),
         "the focus ring follows the focus");
  dialog.CycleFocus();
  Expect(dialog.Focused() == dnd::PartyDialogButton::kAccept,
         "the focus returns to accept");

  // Повторное открытие сбрасывает фокус на «Принять».
  dialog.CycleFocus();
  dialog.Open();
  Expect(dialog.Focused() == dnd::PartyDialogButton::kAccept,
         "reopening resets the focus to accept");

  // Клик по кнопке: нажатие внутри и отпускание там же дают клик.
  dialog.SetFocus(dnd::PartyDialogButton::kNewParty);
  Expect(dialog.Press(dnd::PartyDialogButton::kNewParty),
         "pressing the new party button captures the gesture");
  Expect(dialog.Button(dnd::PartyDialogButton::kNewParty).Visual() ==
             dnd::ButtonVisual::kPressed,
         "the pressed button looks pressed");
  Expect(dialog.Release(dnd::PartyDialogButton::kNewParty),
         "releasing inside the new party button clicks it");
  Expect(dialog.Button(dnd::PartyDialogButton::kNewParty).Focused(),
         "clicking a button keeps focus on it");

  // Отпускание мимо захваченной кнопки клика не даёт, как и повторное.
  Expect(dialog.Press(dnd::PartyDialogButton::kAccept),
         "pressing accept captures the gesture");
  Expect(!dialog.Release(dnd::PartyDialogButton::kNewParty),
         "releasing outside the captured button cancels the click");
  Expect(!dialog.Release(dnd::PartyDialogButton::kAccept),
         "a cancelled press does not click on the next release");

  // Закрытие снимает захват: клика не будет.
  Expect(dialog.Press(dnd::PartyDialogButton::kAccept),
         "pressing accept again captures the gesture");
  dialog.Cancel();
  Expect(!dialog.Release(dnd::PartyDialogButton::kAccept),
         "closing the dialog cancels the click");

  // Наведение: подсветка только у кнопки под курсором, kNone гасит обе.
  dialog.Hover(dnd::PartyDialogButton::kNewParty);
  Expect(dialog.Button(dnd::PartyDialogButton::kNewParty).Visual() ==
                 dnd::ButtonVisual::kHover &&
             dialog.Button(dnd::PartyDialogButton::kAccept).Visual() ==
                 dnd::ButtonVisual::kIdle,
         "hover lights only the button under the cursor");
  dialog.Hover(dnd::PartyDialogButton::kNone);
  Expect(dialog.Button(dnd::PartyDialogButton::kNewParty).Visual() ==
             dnd::ButtonVisual::kIdle,
         "leaving both buttons clears the hover");

  // Нажатие мимо кнопок и фокус на kNone ничего не делают.
  dialog.SetFocus(dnd::PartyDialogButton::kNone);
  Expect(dialog.Focused() == dnd::PartyDialogButton::kNewParty,
         "a stray focus target is ignored");
  Expect(!dialog.Press(dnd::PartyDialogButton::kNone),
         "pressing outside the buttons does not capture");
}

}  // namespace

auto RunButtonTests() -> void {
  TestButtonMachine();
  TestExitDialog();
  TestPartyDialog();
}
