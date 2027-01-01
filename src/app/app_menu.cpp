#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "app/app.h"
#include "app/icon_png.h"
#include "app/strings.h"
#include "app/update_service.h"
#include "core/abilities.h"
#include "core/attack.h"
#include "core/bestiary.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/damage.h"
#include "core/dice.h"
#include "core/editor_token.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/movement.h"
#include "core/navigation.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_io.h"
#include "core/scene_light.h"
#include "core/skills.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "net/tcp_socket.h"
#include "render/grid_renderer.h"
#include "render/menu_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

namespace {
constexpr int kWindowWidth = 1280;

constexpr int kWindowHeight = 720;

constexpr int kMapWidth = 24;

constexpr int kMapHeight = 12;
// В игре обзор не ограничен радиусом: предел есть только в тестах.

constexpr int kSightRadius = 0;

constexpr float kFontSize = 16.0F;
// Шаги масштаба интерфейса: 100%, 125%, 150%, 200%.
constexpr std::array<float, 4> kUiScales{1.0F, 1.25F, 1.5F, 2.0F};
// Логический минимум окна: панель меню 640x660 плюс поля вокруг, в единицах
// отрисовки. При масштабе интерфейса минимум растёт вместе с ним, иначе окно
// можно сузить так, что панель и подсказка обрезаются.

constexpr float kMenuMinWidthLogical = 680.0F;

constexpr float kMenuMinHeightLogical = 720.0F;
constexpr std::chrono::seconds kReconnectDelay{2};

constexpr std::size_t kUndoDepth = 10;

constexpr TokenId kHeroId = 1;

constexpr TokenId kGoblinId = 2;

constexpr TokenId kAllyId = 3;

constexpr std::array<std::uint32_t, 6> kTokenPalette{{
    0xC85046U,
    0x46A864U,
    0x507AC8U,
    0xC8A83CU,
    0x9C6CC8U,
    0x46B8B8U,
}};

constexpr std::size_t kAutoTokenColorCount = 4;
// Предел подписи броска с именем токена: совпадает с kMaxRollLabel
// в game_server.cpp.

constexpr std::size_t kMaxLabelBytes = 64;

// Следующий цвет палитры после текущего; токен без своего цвета начинает
// с автоматического цвета по id.
}  // namespace

#include "app/app_text.h"

auto App::MenuLayoutNow(MenuLayout& layout) const -> bool {
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height)) {
    return false;
  }
  layout = ComputeMenuLayout(window_width, window_height, menu_.tab);
  return true;
}

auto App::MenuFocusItemNow() const -> const MenuFocusItem* {
  const std::span<const MenuFocusItem> chain = MenuFocusChain(menu_.tab);
  if (!FocusIndexValid(menu_focus_, static_cast<int>(chain.size()))) {
    return nullptr;
  }
  return &chain[static_cast<std::size_t>(menu_focus_)];
}

auto App::MenuFieldCacheFor(MenuField field) -> TextFieldCache* {
  switch (field) {
    case MenuField::kAddress:
      return &menu_field_caches_.address;
    case MenuField::kPort:
      return &menu_field_caches_.port;
    case MenuField::kName:
      return &menu_field_caches_.name;
    case MenuField::kPassword:
      return &menu_field_caches_.password;
    case MenuField::kNone:
      break;
  }
  return nullptr;
}

auto App::BlurMenuFields() -> void {
  for (const MenuField field : {MenuField::kAddress, MenuField::kPort,
                                MenuField::kName, MenuField::kPassword}) {
    TextFieldState* edit = MenuFieldEdit(menu_, field);
    if (edit != nullptr) {
      edit->Blur();
    }
  }
  menu_.active_field = MenuField::kNone;
  if (window_ != nullptr) {
    // Окно IME без поля не показывается: композиция ушла вместе с фокусом.
    SDL_SetTextInputArea(window_, nullptr, 0);
  }
}

auto App::FocusMenuField(MenuField field) -> void {
  TextFieldState* edit = MenuFieldEdit(menu_, field);
  if (edit == nullptr) {
    BlurMenuFields();
    return;
  }
  for (const MenuField other : {MenuField::kAddress, MenuField::kPort,
                                MenuField::kName, MenuField::kPassword}) {
    if (other == field) {
      continue;
    }
    if (TextFieldState* state = MenuFieldEdit(menu_, other); state != nullptr) {
      state->Blur();
    }
  }
  menu_.active_field = field;
  edit->Focus(NowSeconds());
  edit->scroll_x = 0.0F;
  // Окно IME ставится под поле: иначе композиция всплывает в углу экрана.
  MenuLayout layout{};
  if (window_ == nullptr || !MenuLayoutNow(layout)) {
    return;
  }
  const SDL_FRect rect = MenuFieldRect(layout, field);
  SDL_Rect area{static_cast<int>(rect.x), static_cast<int>(rect.y),
                static_cast<int>(rect.w), static_cast<int>(rect.h)};
  SDL_SetTextInputArea(window_, &area, static_cast<int>(kTextFieldPaddingX));
}

auto App::SetMenuFocus(int index) -> void {
  const std::span<const MenuFocusItem> chain = MenuFocusChain(menu_.tab);
  if (!FocusIndexValid(index, static_cast<int>(chain.size()))) {
    menu_focus_ = kNoFocus;
    BlurMenuFields();
  } else {
    menu_focus_ = index;
    const MenuFocusItem& item = chain[static_cast<std::size_t>(index)];
    if (item.field != MenuField::kNone) {
      FocusMenuField(item.field);
    } else {
      // Вкладка и кнопка действия поля не держат: фокус рисуется кольцом.
      BlurMenuFields();
    }
  }
  SyncMenuButtons();
}

auto App::SwitchMenuTab(MenuTab tab) -> void {
  menu_.tab = tab;
  // Наведение относится к площадкам прежней вкладки: до следующего движения
  // мыши подсветки нет.
  menu_hovered_field_ = MenuField::kNone;
  menu_.status.clear();
  new_party_confirm_.Clear();
  // Индекс вкладки в цепочке равен самой вкладке: фокус остаётся на ней.
  SetMenuFocus(static_cast<int>(tab));
}

auto App::UpdateTextCursor(bool over_field) -> void {
  if (over_field == cursor_is_text_) {
    return;
  }
  SDL_Cursor* cursor = nullptr;
  if (over_field) {
    if (text_cursor_ == nullptr) {
      text_cursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);
    }
    cursor = text_cursor_;
  } else {
    if (arrow_cursor_ == nullptr) {
      arrow_cursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    }
    cursor = arrow_cursor_;
  }
  if (cursor == nullptr) {
    return;
  }
  cursor_is_text_ = over_field;
  SDL_SetCursor(cursor);
}

auto App::HandleFieldKey(TextFieldState& field, const SDL_KeyboardEvent& key)
    -> bool {
  const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0;
  const bool ctrl = (key.mod & SDL_KMOD_CTRL) != 0;
  switch (key.key) {
    case SDLK_LEFT:
      field.edit.MoveCaret(ctrl ? CaretMove::kWordLeft : CaretMove::kCharLeft,
                           shift);
      break;
    case SDLK_RIGHT:
      field.edit.MoveCaret(ctrl ? CaretMove::kWordRight : CaretMove::kCharRight,
                           shift);
      break;
    case SDLK_HOME:
      field.edit.MoveCaret(CaretMove::kHome, shift);
      break;
    case SDLK_END:
      field.edit.MoveCaret(CaretMove::kEnd, shift);
      break;
    case SDLK_BACKSPACE:
      if (ctrl) {
        field.edit.DeleteWordBackward();
      } else {
        field.edit.DeleteBackward();
      }
      break;
    case SDLK_DELETE:
      if (ctrl) {
        field.edit.DeleteWordForward();
      } else {
        field.edit.DeleteForward();
      }
      break;
    case SDLK_A:
      if (!ctrl) {
        return false;
      }
      field.edit.SelectAll();
      break;
    case SDLK_C:
      if (!ctrl || !field.edit.HasSelection()) {
        return false;
      }
      (void)SDL_SetClipboardText(field.edit.SelectedText().c_str());
      break;
    case SDLK_X:
      if (!ctrl || !field.edit.HasSelection()) {
        return false;
      }
      (void)SDL_SetClipboardText(field.edit.SelectedText().c_str());
      // Выделение стирается тем же путём, что и Backspace: без него
      // Ctrl+X уносил бы лишний символ.
      field.edit.DeleteBackward();
      break;
    case SDLK_V: {
      if (!ctrl) {
        return false;
      }
      char* clip = SDL_GetClipboardText();
      if (clip == nullptr) {
        return false;
      }
      field.edit.Insert(clip);
      SDL_free(clip);
      break;
    }
    case SDLK_Z:
      // Ctrl+Z в активном поле отменяет только текст поля: мировый undo
      // остаётся для клавиш вне поля.
      if (!ctrl) {
        return false;
      }
      (void)field.edit.Undo();
      break;
    default:
      return false;
  }
  field.Touch(NowSeconds());
  return true;
}

auto App::HandleMenuTextInput(const char* text) -> void {
  if (update_state_.mismatch_.has_value() || party_dialog_open_) {
    return;  // под диалогом поля меню не редактируются
  }
  if (text == nullptr) {
    return;
  }
  TextFieldState* edit = ActiveMenuEdit(menu_);
  if (edit == nullptr) {
    return;
  }
  edit->edit.Insert(text);
  edit->Touch(NowSeconds());
}

auto App::HandleMenuKeyDown(const SDL_KeyboardEvent& key) -> void {
  // Диалог версий модальный: остальные клавиши до полей меню не доходят.
  if (update_state_.mismatch_.has_value()) {
    if (key.key == SDLK_ESCAPE) {
      CloseMismatch();
    } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
      HandleMismatchAction();
    }
    return;
  }
  // Диалог партии тоже модальный: клавиши меню под ним не работают.
  if (party_dialog_open_) {
    HandlePartyDialogKeyDown(key);
    return;
  }
  // Поле в фокусе забирает клавиши правки раньше горячих клавиш меню: стрелки
  // двигают каретку, Ctrl+A/C/X/V работают с выделением, а фокус переводит
  // только Tab.
  if (TextFieldState* edit = ActiveMenuEdit(menu_); edit != nullptr) {
    if (HandleFieldKey(*edit, key)) {
      return;
    }
  }
  if (key.key == SDLK_TAB) {
    const std::span<const MenuFocusItem> chain = MenuFocusChain(menu_.tab);
    const FocusDirection direction = (key.mod & SDL_KMOD_SHIFT) != 0
                                         ? FocusDirection::kBackward
                                         : FocusDirection::kForward;
    SetMenuFocus(
        NextFocusIndex(menu_focus_, static_cast<int>(chain.size()), direction));
    return;
  }
  // Стрелки и цифровой блок одинаково листают библиотеку кампаний. В поле эти
  // клавиши ничего не делают: фокус переводит только Tab.
  const bool up = key.key == SDLK_UP || key.key == SDLK_KP_8 ||
                  key.scancode == SDL_SCANCODE_UP;
  const bool down = key.key == SDLK_DOWN || key.key == SDLK_KP_2 ||
                    key.scancode == SDL_SCANCODE_DOWN;
  if (menu_.tab == MenuTab::kHost && (up || down) &&
      ActiveMenuEdit(menu_) == nullptr) {
    SelectCampaign(down ? 1 : -1);
    return;
  }
  if (ActiveMenuEdit(menu_) == nullptr &&
      (key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) == 0) {
    const MenuCommand command =
        MenuCommandForChar(menu_.tab, static_cast<char>(key.key));
    if (command != MenuCommand::kNone) {
      HandleMenuCommand(command);
      return;
    }
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER ||
      key.key == SDLK_SPACE) {
    const MenuFocusItem* item = MenuFocusItemNow();
    // Вкладка в фокусе — кнопка: Enter и Space переключают на неё.
    if (item != nullptr && item->field == MenuField::kNone && !item->action) {
      SwitchMenuTab(item->tab);
      return;
    }
    if (item != nullptr && item->action) {
      SubmitMenu();
      return;
    }
    // Без фокуса Space — обычная клавиша текста, а Enter запускает игру.
    if (key.key != SDLK_SPACE) {
      SubmitMenu();
    }
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    // Esc снимает фокус, но текст поля остаётся: игрок ничего не теряет.
    // Захват кнопки тоже отменяется: жест без MOUSE_UP не кликает.
    ReleaseMenuCapture();
    SetMenuFocus(kNoFocus);
    return;
  }
}

auto App::MenuWidgetAt(float x, float y) const -> MenuWidget {
  MenuLayout layout{};
  if (!MenuLayoutNow(layout)) {
    return MenuWidget::kNone;
  }
  return MenuHitTest(layout, x, y, menu_.tab);
}

auto App::SetMenuHot(MenuWidget widget) -> void {
  // Наведение живёт в машинах: вид под курсором получает hover, остальные его
  // теряют. И отрисовка, и отпускание берут вид оттуда же.
  for (std::size_t i = 0; i < kMenuWidgetCount; ++i) {
    menu_buttons_[i].Hover(static_cast<MenuWidget>(i) == widget);
  }
}

auto App::MenuWidgetEnabled(MenuWidget widget) const -> bool {
  switch (widget) {
    case MenuWidget::kActionButton:
      // Пока идёт подключение, кнопка серая.
      return !menu_.busy;
    case MenuWidget::kUpdateAction:
      return MenuUpdateState().action_enabled;
    case MenuWidget::kMismatchAction:
      return !MenuMismatchState().action.empty();
    case MenuWidget::kCampaignLine:
      // Клик листает кампании: при единственном файле листать некуда, и
      // строка не подсвечивается при наведении.
      return campaign_files_.size() > 1;
    case MenuWidget::kPartyLine:
      // Клик принимает чужую партию: он что-то делает только тогда, когда
      // версия кампании не совпала с оверлеем.
      return party_mismatch_;
    default:
      return true;
  }
}

auto App::SyncMenuButtons() -> void {
  const MenuWidget focused = MenuWidgetOfFocus(menu_focus_, menu_.tab);
  for (std::size_t i = 0; i < kMenuWidgetCount; ++i) {
    const auto widget = static_cast<MenuWidget>(i);
    menu_buttons_[i].SetEnabled(MenuWidgetEnabled(widget));
    menu_buttons_[i].Focus(widget == focused);
  }
}

auto App::CaptureMenuWidget(MenuWidget widget) -> bool {
  if (widget == MenuWidget::kNone) {
    return false;
  }
  // Захват только у включённой кнопки: включённость разносит SyncMenuButtons,
  // поэтому второй проверки состояния экрана здесь нет.
  if (!menu_buttons_[static_cast<std::size_t>(widget)].Press(true)) {
    return false;
  }
  captured_widget_ = widget;
  return true;
}

auto App::ReleaseMenuCapture() -> void {
  for (std::size_t i = 0; i < kMenuWidgetCount; ++i) {
    menu_buttons_[i].CancelPress();
  }
  captured_widget_ = MenuWidget::kNone;
}

auto App::ReleaseMenuCapture(float x, float y) -> void {
  const MenuWidget widget = MenuWidgetAt(x, y);
  const bool inside = widget == captured_widget_;
  const MenuWidget captured = captured_widget_;
  captured_widget_ = MenuWidget::kNone;
  if (captured == MenuWidget::kNone) {
    SetMenuHot(widget);
    return;
  }
  // Модальный диалог версий перехватывает отпускание: пока он на экране,
  // кнопки под ним не кликают (попадание всё равно снимается).
  const MenuMismatch mismatch = MenuMismatchState();
  if (mismatch.visible && captured != MenuWidget::kMismatchAction &&
      captured != MenuWidget::kMismatchClose) {
    menu_buttons_[static_cast<std::size_t>(captured)].CancelPress();
    SetMenuHot(widget);
    return;
  }
  if (menu_buttons_[static_cast<std::size_t>(captured)].Release(inside)) {
    PerformMenuWidget(captured);
  }
  SetMenuHot(widget);
}

auto App::PerformMenuWidget(MenuWidget widget) -> void {
  switch (widget) {
    case MenuWidget::kHostTab:
      SwitchMenuTab(MenuTab::kHost);
      break;
    case MenuWidget::kJoinTab:
      SwitchMenuTab(MenuTab::kJoin);
      break;
    case MenuWidget::kEditorTab:
      SwitchMenuTab(MenuTab::kEditor);
      break;
    case MenuWidget::kActionButton:
      SubmitMenu();
      break;
    case MenuWidget::kCampaignLine:
      SelectCampaign(1);
      break;
    case MenuWidget::kPartyLine:
      // Клик не принимает партию молча: сначала диалог с выбором.
      OpenPartyDialog(PartyDialogButton::kAccept);
      break;
    case MenuWidget::kUpdateAction:
      HandleUpdateAction();
      break;
    case MenuWidget::kUpdateDismiss:
      update_state_.dismissed_ = true;
      break;
    case MenuWidget::kMismatchAction:
      HandleMismatchAction();
      break;
    case MenuWidget::kMismatchClose:
      CloseMismatch();
      break;
    case MenuWidget::kNone:
    case MenuWidget::kCount:
      break;
  }
}

auto App::HandleMenuMouseDown(const SDL_MouseButtonEvent& button) -> void {
  if (button.button != SDL_BUTTON_LEFT || menu_.busy) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height)) {
    return;
  }
  const MenuLayout layout =
      ComputeMenuLayout(window_width, window_height, menu_.tab);
  // Включённость и фокус кнопок живут в машинах: без синхронизации серая
  // кнопка (идёт подключение, нет действия) взяла бы захват.
  SyncMenuButtons();
  if (party_dialog_open_) {
    // Диалог партии модальный: клики мимо его кнопок в меню не проходят.
    const PartyDialogButton target =
        MenuPartyDialogHitTest(layout, button.x, button.y);
    if (target != PartyDialogButton::kNone) {
      party_dialog_state_.SetFocus(target);
      (void)party_dialog_state_.Press(target);
    }
    return;
  }
  const MenuWidget widget = MenuHitTest(layout, button.x, button.y, menu_.tab);
  const MenuMismatch mismatch = MenuMismatchState();
  if (mismatch.visible) {
    // Диалог модальный: клики мимо его кнопок в меню не проходят.
    if (widget == MenuWidget::kMismatchAction ||
        widget == MenuWidget::kMismatchClose) {
      SetMenuHot(widget);
      CaptureMenuWidget(widget);
    }
    return;
  }
  const MenuUpdate update = MenuUpdateState();
  if (update.visible) {
    if (widget == MenuWidget::kUpdateAction ||
        widget == MenuWidget::kUpdateDismiss) {
      SetMenuHot(widget);
      CaptureMenuWidget(widget);
      return;
    }
    // Баннер — полоса в шапке панели, а не модальное окно: под ним проходят
    // только клики мимо остальных виджетов меню.
    if (PointInside(layout.update_banner, button.x, button.y)) {
      return;
    }
  }
  switch (widget) {
    case MenuWidget::kHostTab:
    case MenuWidget::kJoinTab:
    case MenuWidget::kEditorTab:
      SetMenuHot(widget);
      if (CaptureMenuWidget(widget)) {
        // Индекс вкладки в цепочке равен её значению (порядок MenuTab).
        SetMenuFocus(static_cast<int>(widget) - 1);
      }
      return;
    case MenuWidget::kActionButton:
      SetMenuHot(widget);
      if (CaptureMenuWidget(widget)) {
        // Кнопка действия — последний виджет цепочки: клик ставит на неё
        // фокус, активация — на MOUSE_UP внутри кнопки.
        SetMenuFocus(static_cast<int>(MenuFocusChain(menu_.tab).size()) - 1);
      }
      return;
    case MenuWidget::kCampaignLine:
    case MenuWidget::kPartyLine:
      SetMenuHot(widget);
      CaptureMenuWidget(widget);
      return;
    default:
      break;
  }
  SetMenuHot(widget);
  if (menu_.tab != MenuTab::kEditor) {
    for (const MenuField field : MenuFieldOrder(menu_.tab)) {
      const SDL_FRect rect = MenuFieldRect(layout, field);
      if (!PointInside(rect, button.x, button.y)) {
        continue;
      }
      // Клик по полю ставит каретку туда, куда попал: Shift+клик продлевает
      // выделение от якоря, двойной клик выделяет слово.
      SetMenuFocus(MenuFocusIndexOf(menu_.tab, field));
      const bool word = button.clicks >= 2;
      PlaceMenuCaret(field, rect, button.x,
                     (SDL_GetModState() & SDL_KMOD_SHIFT) != 0, word);
      menu_field_dragging_ = !word;
      return;
    }
  }
  // Клик мимо виджетов снимает фокус; текст в полях остаётся.
  SetMenuFocus(kNoFocus);
}

auto App::PlaceMenuCaret(MenuField field, const SDL_FRect& rect, float x,
                         bool extend, bool select_word) -> void {
  TextFieldState* edit = MenuFieldEdit(menu_, field);
  TextFieldCache* cache = MenuFieldCacheFor(field);
  if (edit == nullptr || cache == nullptr || text_ == nullptr) {
    return;
  }
  const TextFieldView view{
      .text = edit->edit.Text(),
      .caret = edit->edit.Caret(),
      .anchor = edit->edit.Anchor(),
      .scroll_x = edit->scroll_x,
      .focused = true,
      .password = field == MenuField::kPassword,
  };
  const std::size_t caret = CaretByteAt(*cache, *text_, rect, view, x);
  if (select_word) {
    edit->edit.SelectWordAt(caret);
  } else {
    edit->edit.PlaceCaret(caret, extend);
  }
  edit->Touch(NowSeconds());
}

auto App::HandleMenuMouseMotion(const SDL_MouseMotionEvent& motion) -> void {
  if (party_dialog_open_) {
    // Под диалогом партии меню не подсвечивается: курсор только по кнопкам.
    menu_hovered_field_ = MenuField::kNone;
    UpdateTextCursor(false);
    SetMenuHot(MenuWidget::kNone);
    party_dialog_state_.Hover(PartyDialogButtonAt(motion.x, motion.y));
    return;
  }
  MenuLayout layout{};
  const bool has_layout = MenuLayoutNow(layout);
  MenuField hovered_field = MenuField::kNone;
  if (has_layout && menu_.tab != MenuTab::kEditor && !menu_.busy) {
    for (const MenuField field : MenuFieldOrder(menu_.tab)) {
      if (PointInside(MenuFieldRect(layout, field), motion.x, motion.y)) {
        hovered_field = field;
        break;
      }
    }
  }
  menu_hovered_field_ = hovered_field;
  UpdateTextCursor(hovered_field != MenuField::kNone);
  if (has_layout) {
    SetMenuHot(MenuWidgetAt(motion.x, motion.y));
  }
  if (!menu_field_dragging_ || !has_layout ||
      ActiveMenuEdit(menu_) == nullptr) {
    return;
  }
  // Перетаскивание тянет выделение от якоря, поставленного нажатием.
  PlaceMenuCaret(menu_.active_field, MenuFieldRect(layout, menu_.active_field),
                 motion.x, true, false);
}

auto App::HandleMenuMouseUp(const SDL_MouseButtonEvent& button) -> void {
  if (party_dialog_open_) {
    if (button.button == SDL_BUTTON_LEFT) {
      const PartyDialogButton target = PartyDialogButtonAt(button.x, button.y);
      if (party_dialog_state_.Release(target)) {
        ActivatePartyDialog(target);
      }
    }
    return;
  }
  if (button.button == SDL_BUTTON_LEFT) {
    if (captured_widget_ != MenuWidget::kNone) {
      ReleaseMenuCapture(button.x, button.y);
    } else {
      SetMenuHot(MenuWidgetAt(button.x, button.y));
    }
    menu_field_dragging_ = false;
  }
}

auto App::MenuUpdateState() const -> MenuUpdate {
  MenuUpdate update;
  if (update_state_.service_ == nullptr || update_state_.dismissed_) {
    return update;
  }
  const UpdateStatus status = update_state_.service_->Status();
  const std::string version = FormatVersion(status.manifest.version);
  switch (status.stage) {
    case UpdateStage::kUpdateAvailable:
      update.visible = true;
      update.message = std::string(strings::kUpdateAvailable) + version;
      update.action = status.manual_only ? std::string(strings::kUpdateManual)
                                         : std::string(strings::kUpdateAction);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kDownloading:
      update.visible = true;
      if (status.files_total > 1) {
        const int current = std::min(status.files_done + 1, status.files_total);
        update.message = std::string(strings::kUpdateDownloadingFile) + " " +
                         std::to_string(current) + "/" +
                         std::to_string(status.files_total);
      } else {
        update.message = std::string(strings::kUpdateDownloading);
      }
      if (status.progress > 0) {
        update.message += ": " + std::to_string(status.progress) + "%";
      }
      update.action = std::string(strings::kUpdateBusy);
      update.action_enabled = false;
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kReady:
      update.visible = true;
      update.message = std::string(strings::kUpdateReady) + version;
      update.action = std::string(strings::kUpdateRestart);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kFailed:
      update.visible = true;
      update.message = status.error.empty()
                           ? std::string(strings::kUpdateFailed)
                           : status.error;
      update.action = std::string(strings::kUpdateRetry);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    default:
      break;
  }
  return update;
}

auto App::MismatchInfo() const -> VersionMismatch {
  VersionMismatch info;
  info.host_protocol = kProtocolVersion;
  (void)ParseVersion(DND_VERSION, info.host_version);
  if (update_state_.service_ != nullptr) {
    const UpdateStatus status = update_state_.service_->Status();
    // Манифеста ещё нет, пока проверка не дошла до сети: пусто — клиенту
    // честно скажем, что последняя версия неизвестна.
    if (!status.manifest.url.empty()) {
      info.latest_version = status.manifest.version;
      info.latest_protocol =
          static_cast<std::uint32_t>(std::max(status.manifest.protocol, 0));
    }
  }
  return info;
}

auto App::MenuMismatchState() const -> MenuMismatch {
  MenuMismatch dialog;
  if (!update_state_.mismatch_.has_value()) {
    return dialog;
  }
  const VersionMismatch& mismatch = *update_state_.mismatch_;
  Version mine;
  const bool mine_known = ParseVersion(DND_VERSION, mine);
  std::optional<Version> latest = mismatch.latest_version;
  std::uint32_t latest_protocol = mismatch.latest_protocol;
  const UpdateStatus status = update_state_.service_ != nullptr
                                  ? update_state_.service_->Status()
                                  : UpdateStatus{};
  // Если хост не успел проверить манифест, подойдёт и результат своей
  // проверки: версия из релиза у обеих сторон одна и та же.
  if (!latest.has_value() && !status.manifest.url.empty()) {
    latest = status.manifest.version;
    latest_protocol =
        static_cast<std::uint32_t>(std::max(status.manifest.protocol, 0));
  }
  const UpdateAdvice advice =
      mine_known ? AdviseUpdate(mine, mismatch.host_version, latest)
                 : UpdateAdvice::kUnknown;

  dialog.visible = true;
  dialog.title = std::string(strings::kMismatchTitle);
  dialog.mine = std::string(strings::kMismatchMine);
  if (mine_known) {
    dialog.mine += VersionWithProtocol(mine, kProtocolVersion);
  } else {
    dialog.mine += "? (" + std::string(strings::kProtocolLabel) +
                   std::to_string(kProtocolVersion) + ")";
  }
  dialog.host =
      std::string(strings::kMismatchHost) +
      VersionWithProtocol(mismatch.host_version, mismatch.host_protocol);
  dialog.latest = std::string(strings::kMismatchLatest);
  if (latest.has_value()) {
    dialog.latest += VersionWithProtocol(*latest, latest_protocol);
  } else {
    dialog.latest += std::string(strings::kMismatchLatestUnknown);
  }
  dialog.close = std::string(strings::kMismatchClose);

  switch (advice) {
    case UpdateAdvice::kUpdateMine:
      dialog.advice = std::string(strings::kMismatchAdviceUpdateMine);
      if (update_state_.service_ == nullptr ||
          !update_state_.service_->Enabled()) {
        // Отключать обновления умеет developer build: только страница релизов.
        dialog.action = std::string(strings::kMismatchReleases);
        dialog.opens_releases = true;
      } else if (status.manual_only) {
        dialog.action = std::string(strings::kUpdateManual);
      } else if (status.stage == UpdateStage::kReady) {
        dialog.action = std::string(strings::kUpdateRestart);
      } else {
        dialog.action = std::string(strings::kUpdateAction);
      }
      break;
    case UpdateAdvice::kUpdateHost:
      dialog.advice = std::string(strings::kMismatchAdviceUpdateHost);
      break;
    case UpdateAdvice::kNewerAvailable:
      dialog.advice = std::string(strings::kMismatchAdviceNewer);
      if (update_state_.service_ == nullptr ||
          !update_state_.service_->Enabled()) {
        dialog.action = std::string(strings::kMismatchReleases);
        dialog.opens_releases = true;
      } else if (status.manual_only) {
        dialog.action = std::string(strings::kUpdateManual);
      } else if (status.stage == UpdateStage::kReady) {
        dialog.action = std::string(strings::kUpdateRestart);
      } else {
        dialog.action = std::string(strings::kUpdateAction);
      }
      break;
    case UpdateAdvice::kUpToDate:
      dialog.advice = std::string(strings::kMismatchAdviceUpToDate);
      dialog.action = std::string(strings::kMismatchReleases);
      dialog.opens_releases = true;
      break;
    case UpdateAdvice::kUnknown:
      dialog.advice = std::string(strings::kMismatchAdviceUnknown);
      dialog.action = std::string(strings::kMismatchReleases);
      dialog.opens_releases = true;
      break;
  }
  return dialog;
}

auto App::CloseMismatch() -> void { update_state_.mismatch_.reset(); }

auto App::HandleMismatchAction() -> void {
  const MenuMismatch dialog = MenuMismatchState();
  if (!dialog.visible || dialog.action.empty()) {
    return;
  }
  if (dialog.opens_releases) {
    if (!SDL_OpenURL(std::string(kReleasesUrl).c_str())) {
      SDL_Log("SDL_OpenURL failed: %s", SDL_GetError());
    }
    return;
  }
  if (update_state_.service_ == nullptr) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage == UpdateStage::kReady) {
    ApplyUpdate();
    return;
  }
  if (status.stage == UpdateStage::kUpdateAvailable) {
    // Дальше прогресс показывает обычный баннер меню, диалог уже не нужен.
    update_state_.mismatch_.reset();
    HandleUpdateAction();
    return;
  }
  // Проверка ещё идёт или сорвалась: повторяем, диалог остаётся открытым и
  // сам покажет новый совет.
  update_state_.service_->StartCheck();
}

auto App::SessionUpdateText() const -> std::string {
  if (update_state_.service_ == nullptr || !IsDm()) {
    return {};
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage != UpdateStage::kUpdateAvailable &&
      status.stage != UpdateStage::kDownloading &&
      status.stage != UpdateStage::kReady) {
    return {};
  }
  return std::string(strings::kUpdateAvailable) +
         FormatVersion(status.manifest.version) +
         std::string(strings::kUpdateSession);
}

auto App::HandleUpdateAction() -> void {
  if (update_state_.service_ == nullptr || in_game_) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  switch (status.stage) {
    case UpdateStage::kUpdateAvailable:
      if (status.manual_only) {
        // Папка только для чтения: автоматическая подмена невозможна. Если в
        // релизе есть ассеты, одного exe мало — ведём на страницу релизов,
        // где лежит zip.
        const std::string url = status.manifest.files.empty()
                                    ? status.manifest.url
                                    : std::string(kReleasesUrl);
        if (!SDL_OpenURL(url.c_str())) {
          SDL_Log("SDL_OpenURL failed: %s", SDL_GetError());
        }
      } else {
        update_state_.service_->StartDownload();
      }
      break;
    case UpdateStage::kReady:
      ApplyUpdate();
      break;
    case UpdateStage::kFailed:
      update_state_.service_->StartCheck();
      break;
    default:
      break;
  }
}

auto App::ApplyUpdate() -> void {
  if (update_state_.service_ == nullptr || in_game_) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage != UpdateStage::kReady) {
    return;
  }
  // Окно автосейва не должно потеряться при подмене exe.
  campaign_saver_.Flush();
  overlay_saver_.Flush();
  update_state_.service_->MarkApplying();
  std::string error;
  const bool installed = InstallDownloadedUpdate(
      update_state_.service_->BasePath(), status.manifest.files, error);
  if (!installed) {
    SDL_Log("update install failed: %s", error.c_str());
    update_state_.service_->Fail(error);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "virtual_dnd_tabletop",
                             error.c_str(), window_);
    return;
  }
  if (!error.empty()) {
    SDL_Log("update relaunch failed: %s", error.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "virtual_dnd_tabletop",
                             error.c_str(), window_);
  }
  SDL_Log("update installed, closing the old process");
  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  SDL_PushEvent(&quit);
}

auto App::UpdatePlayersFromRoster(const std::vector<RosterEntry>& roster)
    -> void {
  players_.clear();
  player_owners_.clear();
  for (const RosterEntry& entry : roster) {
    players_.push_back(entry.is_dm ? "DM (хост)" : entry.name);
    // У хоста токены принадлежат имени DM, у игроков — своему имени.
    player_owners_.push_back(entry.is_dm ? std::string{} : entry.name);
  }
}

// Клик по списку игроков выбирает первого персонажа этого игрока: это
// быстрый способ открыть его лист, не ища токен на карте.

auto App::SelectPlayerToken(int row) -> void {
  if (row < 0 || static_cast<std::size_t>(row) >= player_owners_.size()) {
    return;
  }
  const std::string& owner = player_owners_[static_cast<std::size_t>(row)];
  if (owner.empty()) {
    return;
  }
  for (const Token& token : view_.Tokens()) {
    if (SamePlayerName(token.owner, owner)) {
      selected_id_ = token.id;
      dragging_ = false;
      drag_target_.reset();
      return;
    }
  }
}

auto App::OpenPartyDialog(PartyDialogButton focus) -> void {
  if (!party_mismatch_ || in_game_) {
    return;
  }
  party_dialog_open_ = true;
  party_dialog_state_.Open();
  party_dialog_state_.SetFocus(focus);
  ReleaseMenuCapture();
  BlurMenuFields();
}

auto App::ClosePartyDialog() -> void {
  party_dialog_open_ = false;
  party_dialog_state_.Cancel();
}

auto App::PartyDialogButtonAt(float x, float y) const -> PartyDialogButton {
  MenuLayout layout{};
  if (!MenuLayoutNow(layout)) {
    return PartyDialogButton::kNone;
  }
  return MenuPartyDialogHitTest(layout, x, y);
}

auto App::ActivatePartyDialog(PartyDialogButton button) -> void {
  if (button == PartyDialogButton::kAccept) {
    ClosePartyDialog();
    AcceptParty();
  } else if (button == PartyDialogButton::kNewParty) {
    ClosePartyDialog();
    StartNewParty();
  }
}

auto App::HandlePartyDialogKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.key == SDLK_TAB) {
    // Tab и Shift+Tab ходят по кнопкам диалога, как по цепочке меню.
    party_dialog_state_.CycleFocus();
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    ClosePartyDialog();
    return;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER ||
      key.key == SDLK_SPACE) {
    ActivatePartyDialog(party_dialog_state_.Focused());
  }
}

auto App::HandleMenuCommand(MenuCommand command) -> void {
  switch (command) {
    case MenuCommand::kNewParty: {
      // Чужая партия: сначала диалог с выбором, а не подтверждение N.
      if (party_mismatch_) {
        OpenPartyDialog(PartyDialogButton::kNewParty);
        break;
      }
      const auto now = std::chrono::steady_clock::now();
      if (new_party_confirm_.Request(1, now)) {
        StartNewParty();
      } else {
        menu_.status = std::string(strings::kNewPartyConfirm);
      }
      break;
    }
    case MenuCommand::kResetScene:
      ResetActiveSceneToCampaign();
      break;
    case MenuCommand::kAcceptParty:
      if (party_mismatch_) {
        OpenPartyDialog(PartyDialogButton::kAccept);
      } else {
        AcceptParty();
      }
      break;
    case MenuCommand::kNone:
      break;
  }
}

auto App::SelectCampaign(int delta) -> void {
  if (campaign_files_.empty() || delta == 0) {
    return;
  }
  // Недописанную партию нельзя бросить при смене кампании: сначала доводим
  // запись до диска. Ошибка остаётся в меню и блокирует переход.
  const bool overlay_pending = overlay_saver_.Busy() || overlay_write_failed_;
  if (campaign_file_loaded_ && overlay_pending) {
    RequestOverlaySave();
    if (!overlay_saver_.Flush()) {
      overlay_write_failed_ = true;
      menu_.status = std::string(strings::kPartySaveFailed);
      SDL_Log("campaign switch blocked: overlay save failed");
      return;
    }
    overlay_write_failed_ = false;
  }
  campaign_index_ = WrapIndex(campaign_index_, delta, campaign_files_.size());
  new_party_confirm_.Clear();
  (void)LoadSelectedCampaign(LoadMode::kGame);
}

auto App::MarkPartyDirty() -> void {
  ++world_revision_;
  autosave_.MarkChanged(std::chrono::steady_clock::now());
}

auto App::CheckAutosave() -> void {
  const auto now = std::chrono::steady_clock::now();
  if (const std::optional<bool> result = overlay_saver_.TakeResult()) {
    if (!*result) {
      overlay_write_failed_ = true;
      SDL_Log("overlay save failed");
      // Запись не удалась: не долбим диск каждый кадр, повторим позже.
      autosave_.SaveFailed(now);
    } else if (world_revision_ != saved_revision_) {
      // Мир изменился, пока шла запись: нужен ещё один проход после паузы.
      autosave_.ChangedDuringSave(now);
    } else {
      overlay_write_failed_ = false;
      autosave_.Saved();
      SDL_Log("party autosaved");
    }
  }
  if (!autosave_.Dirty() || options_.mode != AppMode::kHost || !in_game_ ||
      !campaign_file_loaded_ || overlay_saver_.Busy()) {
    return;
  }
  if (!autosave_.Due(now)) {
    return;
  }
  StoreActiveScene();
  RequestOverlaySave();
}

}  // namespace dnd
