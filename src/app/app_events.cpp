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
#include <limits>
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
#include "core/ui_scale.h"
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

auto App::HandlePanMotion(const SDL_MouseMotionEvent& motion) -> void {
  if (!panning_) {
    return;
  }
  PanCamera(camera_, static_cast<float>(motion.x) - pan_last_x_,
            static_cast<float>(motion.y) - pan_last_y_);
  pan_last_x_ = static_cast<float>(motion.x);
  pan_last_y_ = static_cast<float>(motion.y);
}

auto App::HandleWheel(const SDL_MouseWheelEvent& wheel) -> void {
  if (wheel.y == 0.0F) {
    return;
  }
  if (in_game_ && !in_editor_) {
    // Колесо над левыми панелями листает их, а не приближает карту.
    if (token_scrollbar_.visible && token_panel_rect_.w > 0.0F &&
        PointInside(token_panel_rect_, wheel.mouse_x, wheel.mouse_y)) {
      const float row_height =
          (text_ != nullptr ? text_->LineHeight() : 16.0F) + 4.0F;
      const auto step =
          static_cast<std::size_t>(std::lround(row_height * 3.0F));
      const std::size_t current =
          std::min(token_scroll_, token_scrollbar_.max_offset);
      std::size_t target = 0;
      if (wheel.y > 0.0F) {
        target = current > step ? current - step : 0;
      } else {
        target = std::min(current + step, token_scrollbar_.max_offset);
      }
      ApplyScrollbarOffset(ScrollbarTarget::kTokenPanel, target);
      return;
    }
    if (players_scrollbar_.visible && players_panel_rect_.w > 0.0F &&
        PointInside(players_panel_rect_, wheel.mouse_x, wheel.mouse_y)) {
      const std::size_t next =
          ScrollWindow(players_first_row_, wheel.y > 0.0F ? -1 : 1,
                       players_scrollbar_.total, players_scrollbar_.window);
      ApplyScrollbarOffset(ScrollbarTarget::kPlayersPanel, next);
      return;
    }
  }
  // Колесо над логом листает историю, а не приближает карту.
  if (in_game_ && log_top_ > 0.0F && wheel.mouse_y >= log_top_) {
    ScrollLog(static_cast<int>(wheel.y * 3.0F));
    return;
  }
  ZoomCamera(camera_, wheel.mouse_x, wheel.mouse_y, wheel.y);
}

auto App::OpenExitDialog() -> void {
  exit_confirm_active_ = true;
  exit_dialog_.Open();
}

auto App::CloseExitDialog() -> void {
  exit_confirm_active_ = false;
  exit_dialog_.Cancel();
}

auto App::ExitDialogButtonAt(float x, float y) const -> ExitDialogButton {
  const std::optional<ExitDialogLayout> layout = ComputeExitDialogLayout(
      renderer_, text_.get(), options_.mode == AppMode::kHost);
  if (!layout.has_value()) {
    return ExitDialogButton::kNone;
  }
  return ExitDialogHitTest(*layout, x, y);
}

auto App::ActivateExitDialog(ExitDialogButton button) -> void {
  if (button == ExitDialogButton::kExit) {
    ExitToMenu();
  } else if (button == ExitDialogButton::kStay) {
    CloseExitDialog();
  }
}

auto App::HandleExitDialogKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.key == SDLK_TAB) {
    // Tab и Shift+Tab ходят по кнопкам диалога, как по цепочке меню.
    exit_dialog_.CycleFocus();
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    CloseExitDialog();
    return;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER ||
      key.key == SDLK_SPACE) {
    ActivateExitDialog(exit_dialog_.Focused());
  }
}

auto App::HandleExitDialogMouseDown(const SDL_MouseButtonEvent& button)
    -> void {
  const ExitDialogButton target = ExitDialogButtonAt(button.x, button.y);
  if (target == ExitDialogButton::kNone) {
    return;
  }
  // Клик переводит фокус на кнопку и захватывает жест: клик будет на MOUSE_UP
  // внутри той же кнопки.
  exit_dialog_.SetFocus(target);
  (void)exit_dialog_.Press(target);
}

auto App::HandleExitDialogMouseUp(const SDL_MouseButtonEvent& button) -> void {
  const ExitDialogButton target = ExitDialogButtonAt(button.x, button.y);
  if (exit_dialog_.Release(target)) {
    ActivateExitDialog(target);
  }
}

auto App::HandleExitDialogMouseMotion(const SDL_MouseMotionEvent& motion)
    -> void {
  exit_dialog_.Hover(ExitDialogButtonAt(motion.x, motion.y));
}

auto App::ActiveTextField() -> TextFieldState* {
  if (exit_confirm_active_ || help_active_) {
    return nullptr;
  }
  if (history_active_ && in_game_ && !in_editor_) {
    return &history_query_field_;
  }
  if (sheet_state_.active_) {
    return CanEditSheetField() ? &sheet_state_.edit_ : nullptr;
  }
  if (conditions_active_) {
    if (conditions_dc_edit_) {
      return &conditions_dc_field_;
    }
    if (conditions_custom_edit_) {
      return &conditions_custom_field_;
    }
    return nullptr;
  }
  if (actions_active_ || combat_active_ || spellbook_active_ ||
      bestiary_active_ || scenes_active_) {
    return nullptr;
  }
  if (in_editor_) {
    if (editor_state_.background_edit_) {
      return &editor_state_.background_field_;
    }
    if (editor_state_.inspector_active_) {
      return nullptr;
    }
    if (editor_state_.token_edit_) {
      return &editor_state_.token_edit_field_;
    }
    if (editor_state_.scenes_active_) {
      return editor_state_.scene_edit_ ? &editor_state_.scene_edit_field_
                                       : nullptr;
    }
    return nullptr;
  }
  if (in_game_) {
    return chat_.Active() ? &chat_.Field() : nullptr;
  }
  if (update_state_.mismatch_.has_value() || party_dialog_open_) {
    return nullptr;  // под диалогом поля меню не редактируются
  }
  return ActiveMenuEdit(menu_);
}

auto App::HandleTextEditing(const SDL_TextEditingEvent& edit) -> void {
  TextFieldState* field = ActiveTextField();
  if (field == nullptr) {
    return;
  }
  // Пустой текст — конец или отмена композиции.
  field->SetComposition(edit.text != nullptr ? edit.text : "");
  field->Touch(NowSeconds());
}

auto App::ScrollbarOf(ScrollbarTarget target) const -> const ScrollbarMetrics* {
  switch (target) {
    case ScrollbarTarget::kLog:
      return &log_scrollbar_;
    case ScrollbarTarget::kHistory:
      return &history_scrollbar_;
    case ScrollbarTarget::kBestiary:
      return &bestiary_scrollbar_;
    case ScrollbarTarget::kSpellbook:
      return &spellbook_scrollbar_;
    case ScrollbarTarget::kConditions:
      return &conditions_scrollbar_;
    case ScrollbarTarget::kCombat:
      return &combat_scrollbar_;
    case ScrollbarTarget::kScenes:
      return &scenes_scrollbar_;
    case ScrollbarTarget::kEditorScenes:
      return &editor_scenes_scrollbar_;
    case ScrollbarTarget::kSheetWeapons:
      return &sheet_scrollbars_.weapons;
    case ScrollbarTarget::kSheetArmors:
      return &sheet_scrollbars_.armors;
    case ScrollbarTarget::kSheetPage:
      return &sheet_page_scrollbar_;
    case ScrollbarTarget::kChatSuggest:
      return &chat_suggest_scrollbar_;
    case ScrollbarTarget::kTokenPanel:
      return &token_scrollbar_;
    case ScrollbarTarget::kPlayersPanel:
      return &players_scrollbar_;
    case ScrollbarTarget::kNone:
      break;
  }
  return nullptr;
}

auto App::ApplyScrollbarOffset(ScrollbarTarget target, std::size_t offset)
    -> void {
  switch (target) {
    case ScrollbarTarget::kLog: {
      // У лога отступ считается от свежих строк, а бегунок — сверху списка.
      const std::size_t total = view_.Log().size();
      constexpr auto visible = static_cast<std::size_t>(kLogVisibleLines);
      const std::size_t max_offset = total > visible ? total - visible : 0;
      const std::size_t from_newest =
          max_offset > offset ? max_offset - offset : 0;
      log_scroll_.SetOffset(
          static_cast<int>(std::min<std::size_t>(
              from_newest,
              static_cast<std::size_t>(std::numeric_limits<int>::max()))),
          total);
      break;
    }
    case ScrollbarTarget::kHistory: {
      const std::size_t total = history_matches_.size();
      const std::size_t visible = history_scrollbar_.window;
      const std::size_t max_offset = total > visible ? total - visible : 0;
      const std::size_t from_newest =
          max_offset > offset ? max_offset - offset : 0;
      history_scroll_.SetOffset(
          static_cast<int>(std::min<std::size_t>(
              from_newest,
              static_cast<std::size_t>(std::numeric_limits<int>::max()))),
          total);
      break;
    }
    case ScrollbarTarget::kBestiary:
      bestiary_first_row_ = offset;
      break;
    case ScrollbarTarget::kSpellbook:
      spellbook_first_row_ = offset;
      spellbook_selected_ =
          ClampRowToWindow(spellbook_selected_, offset,
                           SpellbookEntries().size(), kSpellbookVisibleRows);
      break;
    case ScrollbarTarget::kConditions:
      conditions_first_row_ = offset;
      conditions_selected_ =
          ClampRowToWindow(conditions_selected_, offset,
                           DefaultConditions().size(), kConditionsVisibleRows);
      break;
    case ScrollbarTarget::kCombat:
      combat_first_row_ = offset;
      combat_selected_ = ClampRowToWindow(
          combat_selected_, offset, view_.Tokens().size(), kVisibleCombatRows);
      break;
    case ScrollbarTarget::kScenes:
      scenes_first_row_ = offset;
      scenes_selected_ = ClampRowToWindow(
          scenes_selected_, offset, campaign_.scenes.size(), kVisibleSceneRows);
      break;
    case ScrollbarTarget::kEditorScenes:
      editor_state_.scenes_first_row_ = offset;
      editor_state_.scenes_selected_ =
          ClampRowToWindow(editor_state_.scenes_selected_, offset,
                           campaign_.scenes.size(), kVisibleSceneRows);
      break;
    case ScrollbarTarget::kSheetWeapons:
      sheet_state_.weapon_scroll_ = offset;
      sheet_state_.weapon_row_ =
          ClampRowToWindow(sheet_state_.weapon_row_, offset, weapons_.size(),
                           kEquipmentVisibleRows);
      break;
    case ScrollbarTarget::kSheetArmors:
      sheet_state_.armor_scroll_ = offset;
      sheet_state_.armor_row_ =
          ClampRowToWindow(sheet_state_.armor_row_, offset, armors_.size(),
                           kEquipmentVisibleRows);
      break;
    case ScrollbarTarget::kSheetPage:
      // Полоса содержимого листа мерит прокрутку в пикселях, а не в строках.
      sheet_state_.scroll_ = static_cast<float>(offset);
      ClampSheetScroll();
      break;
    case ScrollbarTarget::kChatSuggest:
      chat_suggest_.SetFirstRow(offset);
      break;
    case ScrollbarTarget::kTokenPanel:
      // Карточка токена мерит прокрутку в пикселях, а не в строках.
      token_scroll_ = std::min(offset, token_scrollbar_.max_offset);
      break;
    case ScrollbarTarget::kPlayersPanel:
      players_first_row_ = std::min(offset, players_scrollbar_.max_offset);
      break;
    case ScrollbarTarget::kNone:
      break;
  }
}

auto App::TryGrabScrollbar(ScrollbarTarget target, float x, float y) -> bool {
  const ScrollbarMetrics* bar = ScrollbarOf(target);
  if (bar == nullptr || !bar->visible) {
    return false;
  }
  const ScrollbarHit hit = ScrollbarHitTest(*bar, x, y);
  if (hit == ScrollbarHit::kNone) {
    return false;
  }
  std::size_t offset = bar->offset;
  if (hit == ScrollbarHit::kTrack) {
    // Клик по дорожке перескакивает: центр бегунка встаёт под курсор.
    offset = ScrollbarOffsetForY(*bar, y);
    ApplyScrollbarOffset(target, offset);
  }
  const float travel = bar->track_h - bar->thumb_h;
  const float thumb_y =
      bar->track_y + (bar->max_offset > 0
                          ? travel * static_cast<float>(offset) /
                                static_cast<float>(bar->max_offset)
                          : 0.0F);
  scrollbar_drag_ = target;
  scrollbar_grab_dy_ = y - thumb_y;
  return true;
}

auto App::HandleScrollbarMouseDown(float x, float y) -> bool {
  if (scrollbar_drag_ != ScrollbarTarget::kNone) {
    return true;
  }
  if (exit_confirm_active_ || help_active_) {
    return false;
  }
  if (history_active_ && in_game_ && !in_editor_) {
    return TryGrabScrollbar(ScrollbarTarget::kHistory, x, y);
  }
  if (sheet_state_.active_) {
    return TryGrabScrollbar(ScrollbarTarget::kSheetPage, x, y) ||
           TryGrabScrollbar(ScrollbarTarget::kSheetWeapons, x, y) ||
           TryGrabScrollbar(ScrollbarTarget::kSheetArmors, x, y);
  }
  if (in_game_ && !in_editor_) {
    if (chat_.Active()) {
      // У открытой подсказки команд своя полоса; скрытая полоса клик не
      // забирает, и ввод чата продолжает работать как обычно.
      if (chat_suggest_.Open() &&
          TryGrabScrollbar(ScrollbarTarget::kChatSuggest, x, y)) {
        return true;
      }
      return TryGrabScrollbar(ScrollbarTarget::kTokenPanel, x, y) ||
             TryGrabScrollbar(ScrollbarTarget::kPlayersPanel, x, y);
    }
    if (conditions_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kConditions, x, y);
    }
    if (actions_active_) {
      return false;
    }
    if (combat_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kCombat, x, y);
    }
    if (spellbook_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kSpellbook, x, y);
    }
    if (bestiary_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kBestiary, x, y);
    }
    if (scenes_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kScenes, x, y);
    }
    return TryGrabScrollbar(ScrollbarTarget::kTokenPanel, x, y) ||
           TryGrabScrollbar(ScrollbarTarget::kPlayersPanel, x, y) ||
           TryGrabScrollbar(ScrollbarTarget::kLog, x, y);
  }
  if (in_editor_) {
    if (editor_state_.background_edit_ || editor_state_.inspector_active_ ||
        editor_state_.token_edit_) {
      return false;
    }
    if (editor_state_.scenes_active_) {
      return editor_state_.scene_edit_
                 ? false
                 : TryGrabScrollbar(ScrollbarTarget::kEditorScenes, x, y);
    }
    if (bestiary_active_) {
      return TryGrabScrollbar(ScrollbarTarget::kBestiary, x, y);
    }
  }
  return false;
}

auto App::HandleScrollbarMouseUp() -> bool {
  if (scrollbar_drag_ == ScrollbarTarget::kNone) {
    return false;
  }
  scrollbar_drag_ = ScrollbarTarget::kNone;
  return true;
}

auto App::HandleScrollbarMouseMotion(float y) -> bool {
  if (scrollbar_drag_ == ScrollbarTarget::kNone) {
    return false;
  }
  const ScrollbarMetrics* bar = ScrollbarOf(scrollbar_drag_);
  if (bar == nullptr || !bar->visible) {
    scrollbar_drag_ = ScrollbarTarget::kNone;
    return false;
  }
  // Бегунок тянется так, чтобы точка захвата осталась под курсором.
  const float cursor = y - scrollbar_grab_dy_ + (bar->thumb_h / 2.0F);
  ApplyScrollbarOffset(scrollbar_drag_, ScrollbarOffsetForY(*bar, cursor));
  return true;
}

auto App::CancelScrollbarDrag() -> void {
  scrollbar_drag_ = ScrollbarTarget::kNone;
}

auto App::HandleEvent(SDL_Event event) -> void {
  // События мыши приходят в координатах окна: при масштабе интерфейса
  // переводим их в координаты отрисовки, иначе панели не попадут под курсор.
  (void)SDL_ConvertEventToRenderCoordinates(renderer_, &event);
  if (event.type == SDL_EVENT_WINDOW_RESIZED ||
      event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
    ApplyUiScale();
  }
  // Ввод IME: состав идёт в активное поле до коммита; коммит приходит обычным
  // SDL_EVENT_TEXT_INPUT, и состав тогда больше не нужен.
  if (event.type == SDL_EVENT_TEXT_EDITING) {
    HandleTextEditing(event.edit);
    return;
  }
  if (event.type == SDL_EVENT_TEXT_INPUT) {
    if (TextFieldState* field = ActiveTextField(); field != nullptr) {
      field->ClearComposition();
    }
  }
  if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    if (TextFieldState* field = ActiveTextField(); field != nullptr) {
      field->ClearComposition();
    }
  }
  // Ctrl+= и Ctrl+- меняют масштаб интерфейса в любом режиме и на любой
  // панели; Ctrl+0 возвращает 100%.
  if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
      (event.key.mod & SDL_KMOD_CTRL) != 0) {
    if (event.key.key == SDLK_EQUALS || event.key.key == SDLK_KP_PLUS) {
      CycleUiScale(1);
      return;
    }
    if (event.key.key == SDLK_MINUS || event.key.key == SDLK_KP_MINUS) {
      CycleUiScale(-1);
      return;
    }
    if (event.key.key == SDLK_0) {
      CycleUiScale(-static_cast<int>(kUiScales.size()));
      return;
    }
  }
  // Полоса прокрутки панели забирает мышь раньше самой панели и стола: клик
  // по ней не должен выбирать строку или тащить токен.
  switch (event.type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (event.button.button == SDL_BUTTON_LEFT &&
          HandleScrollbarMouseDown(event.button.x, event.button.y)) {
        return;
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      if (event.button.button == SDL_BUTTON_LEFT && HandleScrollbarMouseUp()) {
        return;
      }
      break;
    case SDL_EVENT_MOUSE_MOTION:
      if (HandleScrollbarMouseMotion(event.motion.y)) {
        return;
      }
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      CancelScrollbarDrag();
      break;
    default:
      break;
  }
  // Подтверждение выхода — верхняя модальная панель стола: пока она открыта,
  // остальной ввод не проходит. Мышь работает по кнопкам диалога, клавиши —
  // по фокусу: Tab меняет кнопку, Enter/Space нажимают, Esc закрывает.
  if (exit_confirm_active_) {
    switch (event.type) {
      case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat) {
          HandleExitDialogKeyDown(event.key);
        }
        break;
      case SDL_EVENT_MOUSE_MOTION:
        HandleExitDialogMouseMotion(event.motion);
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
          HandleExitDialogMouseDown(event.button);
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
          HandleExitDialogMouseUp(event.button);
        }
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        // Потеря фокуса окна снимает захват: клик не случается.
        exit_dialog_.CancelPress();
        break;
      default:
        break;
    }
    return;
  }
  // Справку ловим раньше остальных панелей: F1 должен открываться всегда,
  // даже поверх листа персонажа или строки чата.
  if (in_game_ && !in_editor_ && event.type == SDL_EVENT_KEY_DOWN &&
      event.key.key == SDLK_F1 && !event.key.repeat) {
    help_active_ = !help_active_;
    if (help_active_) {
      history_active_ = false;
      chat_.Close();
      chat_history_.Reset();
    }
    return;
  }
  if (help_active_ && in_game_ && !in_editor_) {
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
      help_active_ = false;
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               event.button.button == SDL_BUTTON_LEFT) {
      // Клик мимо панели закрывает справку, как Esc; клик по панели —
      // ничего не делает.
      const SDL_FRect panel = HelpPanelBounds(renderer_, text_.get(), IsDm());
      if (panel.w <= 0.0F ||
          !PointInside(panel, event.button.x, event.button.y)) {
        help_active_ = false;
      }
    } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
      mouse_x_ = event.motion.x;
      mouse_y_ = event.motion.y;
    }
    return;
  }

  // Журнал стола — тоже модальная панель: F3 открывает и закрывает её в любом
  // режиме стола, а пока она открыта, ввод идёт в поиск.
  if (in_game_ && !in_editor_ && event.type == SDL_EVENT_KEY_DOWN &&
      event.key.key == SDLK_F3 && !event.key.repeat) {
    if (history_active_) {
      CloseLogHistory();
    } else {
      OpenLogHistory();
    }
    return;
  }
  if (history_active_ && in_game_ && !in_editor_) {
    switch (event.type) {
      case SDL_EVENT_TEXT_INPUT:
        HandleLogHistoryTextInput(event.text.text);
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleLogHistoryKeyDown(event.key);
        break;
      case SDL_EVENT_MOUSE_MOTION:
        // Наведение на поле поиска: координаты нужны общей проверке hover.
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        history_scroll_.SetVisibleLines(
            LogHistoryVisibleRows(renderer_, text_.get()));
        history_scroll_.Scroll(static_cast<int>(event.wheel.y * 3.0F),
                               history_matches_.size());
        break;
      default:
        break;
    }
    return;
  }

  if (sheet_state_.active_) {
    switch (event.type) {
      case SDL_EVENT_TEXT_INPUT:
        HandleSheetTextInput(event.text.text);
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleSheetKeyDown(event.key);
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          if (SheetPageOf(sheet_state_.field_) == SheetPage::kEquipment) {
            ScrollSheetEquipment(event.wheel.y > 0.0F ? -1 : 1);
          } else {
            // Колесо листает содержимое страницы, если оно не влезло в окно.
            ScrollSheetPage(event.wheel.y > 0.0F ? -1 : 1);
          }
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
          HandleSheetMouseDown(event.button);
        }
        break;
      case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
          sheet_field_dragging_ = false;
        }
        break;
      case SDL_EVENT_MOUSE_MOTION:
        HandleSheetMouseMotion(event.motion);
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        sheet_field_dragging_ = false;
        break;
      default:
        break;
    }
    return;
  }

  if (conditions_active_) {
    switch (event.type) {
      case SDL_EVENT_TEXT_INPUT:
        HandleConditionsTextInput(event.text.text);
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleConditionsKeyDown(event.key);
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          // Колесо вверх листает к началу списка, как в бестиарии.
          const std::size_t total = DefaultConditions().size();
          conditions_first_row_ =
              ScrollWindow(conditions_first_row_, event.wheel.y > 0.0F ? -1 : 1,
                           total, kConditionsVisibleRows);
          conditions_selected_ =
              ClampRowToWindow(conditions_selected_, conditions_first_row_,
                               total, kConditionsVisibleRows);
        }
        break;
      case SDL_EVENT_MOUSE_MOTION:
        // Панель открыта, но `S` берёт источник по токену под курсором:
        // позиция мыши должна обновляться и под панелью.
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        break;
      default:
        break;
    }
    return;
  }

  if (actions_active_) {
    if (event.type == SDL_EVENT_KEY_DOWN) {
      HandleActionsKeyDown(event.key);
    }
    return;
  }

  if (combat_active_) {
    switch (event.type) {
      case SDL_EVENT_KEY_DOWN:
        HandleCombatKeyDown(event.key);
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          const std::size_t total = view_.Tokens().size();
          combat_first_row_ =
              ScrollWindow(combat_first_row_, event.wheel.y > 0.0F ? -1 : 1,
                           total, kVisibleCombatRows);
          combat_selected_ = ClampRowToWindow(
              combat_selected_, combat_first_row_, total, kVisibleCombatRows);
        }
        break;
      default:
        break;
    }
    return;
  }

  if (spellbook_active_) {
    switch (event.type) {
      case SDL_EVENT_MOUSE_MOTION:
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          // Колесо вверх листает к началу списка, как в логе.
          ScrollSpellbook(event.wheel.y > 0.0F ? -1 : 1);
        }
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleSpellbookKeyDown(event.key);
        break;
      default:
        break;
    }
    return;
  }

  if (bestiary_active_) {
    switch (event.type) {
      case SDL_EVENT_MOUSE_MOTION:
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          // Колесо вверх листает к началу списка, как в логе.
          ScrollBestiary(event.wheel.y > 0.0F ? -1 : 1);
        }
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleBestiaryKeyDown(event.key);
        break;
      default:
        break;
    }
    return;
  }

  if (scenes_active_) {
    switch (event.type) {
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        HandleScenesMouseDown(event.button);
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleScenesKeyDown(event.key);
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y != 0.0F) {
          const std::size_t total = campaign_.scenes.size();
          scenes_first_row_ =
              ScrollWindow(scenes_first_row_, event.wheel.y > 0.0F ? -1 : 1,
                           total, kVisibleSceneRows);
          scenes_selected_ = ClampRowToWindow(
              scenes_selected_, scenes_first_row_, total, kVisibleSceneRows);
        }
        break;
      default:
        break;
    }
    return;
  }

  if (in_editor_) {
    if (editor_state_.background_edit_) {
      switch (event.type) {
        case SDL_EVENT_TEXT_INPUT:
          HandleEditorBackgroundTextInput(event.text.text);
          break;
        case SDL_EVENT_KEY_DOWN:
          HandleEditorBackgroundKeyDown(event.key);
          break;
        default:
          break;
      }
      return;
    }
    if (editor_state_.inspector_active_) {
      if (event.type == SDL_EVENT_KEY_DOWN) {
        HandleEditorInspectorKeyDown(event.key);
      }
      return;
    }
    if (editor_state_.token_edit_) {
      switch (event.type) {
        case SDL_EVENT_TEXT_INPUT:
          HandleEditorTokenTextInput(event.text.text);
          break;
        case SDL_EVENT_KEY_DOWN:
          HandleEditorTokenEditKeyDown(event.key);
          break;
        default:
          break;
      }
      return;
    }
    if (editor_state_.scenes_active_) {
      switch (event.type) {
        case SDL_EVENT_TEXT_INPUT:
          HandleEditorScenesTextInput(event.text.text);
          break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
          HandleEditorScenesMouseDown(event.button);
          break;
        case SDL_EVENT_KEY_DOWN:
          HandleEditorScenesKeyDown(event.key);
          break;
        case SDL_EVENT_MOUSE_WHEEL:
          if (event.wheel.y != 0.0F) {
            const std::size_t total = campaign_.scenes.size();
            editor_state_.scenes_first_row_ = ScrollWindow(
                editor_state_.scenes_first_row_, event.wheel.y > 0.0F ? -1 : 1,
                total, kVisibleSceneRows);
            editor_state_.scenes_selected_ = ClampRowToWindow(
                editor_state_.scenes_selected_, editor_state_.scenes_first_row_,
                total, kVisibleSceneRows);
          }
          break;
        default:
          break;
      }
      return;
    }
    switch (event.type) {
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
        HandleEditorMouseDown(event.button);
        break;
      case SDL_EVENT_MOUSE_BUTTON_UP:
        HandleEditorMouseUp(event.button);
        break;
      case SDL_EVENT_MOUSE_MOTION:
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        HandlePanMotion(event.motion);
        if (panning_) {
          EndEditorStroke();
        } else if (editor_state_.drag_token_ != 0) {
          MoveEditorToken(editor_state_.drag_token_,
                          CellFromPixel(event.motion.x, event.motion.y));
        } else {
          ContinueEditorStroke(CellFromPixel(event.motion.x, event.motion.y));
        }
        break;
      case SDL_EVENT_MOUSE_WHEEL:
        HandleWheel(event.wheel);
        break;
      case SDL_EVENT_KEY_DOWN:
        HandleEditorKeyDown(event.key);
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        // Потеря фокуса отпускает кнопку мыши, не дожидаясь MOUSE_UP.
        editor_state_.drag_token_ = 0;
        EndEditorStroke();
        panning_ = false;
        break;
      default:
        break;
    }
    return;
  }

  switch (event.type) {
    case SDL_EVENT_TEXT_INPUT:
      if (!in_game_) {
        HandleMenuTextInput(event.text.text);
      } else if (chat_.Active()) {
        chat_.Append(event.text.text, NowSeconds());
        // Набор текста выводит из просмотра истории.
        chat_history_.Reset();
        RefreshChatSuggest();
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (!in_game_) {
        HandleMenuMouseDown(event.button);
      } else if (chat_.Active()) {
        // ЛКМ в чате: строка подсказки подставляется в поле, клик мимо
        // открытой подсказки закрывает её, а при закрытой подсказке клик
        // мимо поля ввода закрывает чат — как Esc.
        if (event.button.button == SDL_BUTTON_LEFT) {
          HandleChatMouseDown(event.button.x, event.button.y);
        }
      } else {
        if (event.button.button == SDL_BUTTON_MIDDLE) {
          panning_ = true;
          pan_last_x_ = event.button.x;
          pan_last_y_ = event.button.y;
        } else if (event.button.button == SDL_BUTTON_LEFT) {
          HandleMouseDown(event.button);
        } else if (event.button.button == SDL_BUTTON_RIGHT &&
                   (SDL_GetModState() & SDL_KMOD_ALT) != 0) {
          // Alt+ПКМ — метка «сюда» для всего стола.
          SubmitPing(CellFromPixel(event.button.x, event.button.y));
        }
      }
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      if (!in_game_) {
        HandleMenuMouseUp(event.button);
      } else if (!chat_.Active()) {
        if (event.button.button == SDL_BUTTON_MIDDLE) {
          panning_ = false;
        } else if (event.button.button == SDL_BUTTON_LEFT) {
          HandleMouseUp(event.button);
        }
      }
      break;
    case SDL_EVENT_MOUSE_MOTION:
      if (!in_game_) {
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        HandleMenuMouseMotion(event.motion);
      } else if (!chat_.Active()) {
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        if (panning_) {
          HandlePanMotion(event.motion);
        } else {
          HandleMouseMotion(event.motion);
        }
      } else {
        // Пока чат активен, мир мышь не трогает, но строка подсказки под
        // курсором становится выбранной — тем же выбором, что двигают
        // стрелки.
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        SelectChatSuggestUnderCursor();
      }
      break;
    case SDL_EVENT_MOUSE_WHEEL:
      if (in_game_ && !chat_.Active()) {
        HandleWheel(event.wheel);
      } else if (in_game_ && chat_.Active() && chat_suggest_.Open() &&
                 event.wheel.y != 0.0F) {
        // Колесо листает только подсказку команд, когда она открыта. Окно
        // сдвинулось — под неподвижным курсором теперь другая строка, и
        // выбор встаёт на неё.
        chat_suggest_.Scroll(event.wheel.y > 0.0F ? -1 : 1);
        SelectChatSuggestUnderCursor();
      }
      break;
    case SDL_EVENT_KEY_DOWN:
      if (in_game_) {
        HandleKeyDown(event.key);
      } else {
        HandleMenuKeyDown(event.key);
      }
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      // Потеря фокуса отпускает кнопку мыши, не дожидаясь MOUSE_UP: захват
      // кнопки меню отменяется (клик не случается), как у перетаскивания
      // токена и панорамирования в игре.
      if (!in_game_) {
        ReleaseMenuCapture();
        party_dialog_state_.CancelPress();
      } else {
        editor_state_.drag_token_ = 0;
        EndEditorStroke();
        panning_ = false;
      }
      break;
    default:
      break;
  }
}

auto App::HandleKeyDown(const SDL_KeyboardEvent& key) -> void {
  // Enter в режиме шаблона сразу готовит команду урона по области.
  if ((key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) && !chat_.Active() &&
      aoe_mode_ && options_.mode == AppMode::kHost) {
    chat_.OpenWith("/aoe ", NowSeconds());
    chat_history_.Reset();
    RefreshChatSuggest();
    return;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    if (chat_.Active()) {
      // Открытая подсказка команд перехватывает Enter: выбранная команда
      // подставляется в поле, строка остаётся активной.
      if (AcceptChatSuggest()) {
        return;
      }
      SubmitChat();
      chat_.Close();
    } else {
      chat_.Open(NowSeconds());
    }
    chat_history_.Reset();
    RefreshChatSuggest();
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    if (chat_.Active()) {
      if (chat_suggest_.Open()) {
        chat_suggest_.Close();
        return;
      }
      chat_.Close();
      chat_history_.Reset();
    } else {
      // Сначала Esc снимает активный режим, и только свободный Esc спрашивает
      // подтверждение выхода: случайное нажатие не рвёт сессию.
      const bool had_mode = dragging_ || measure_start_.has_value() ||
                            measure_end_.has_value() || aoe_mode_ ||
                            view_.Aoe().shape != AoeShape::kNone;
      dragging_ = false;
      drag_target_.reset();
      measuring_ = false;
      measure_start_.reset();
      measure_end_.reset();
      ClearAoe();
      if (!had_mode) {
        OpenExitDialog();
      }
    }
    return;
  }
  if (chat_.Active()) {
    // Пока открыта подсказка команд, стрелки листают её, а не историю.
    if (HandleChatSuggestKey(key)) {
      return;
    }
    // ↑/↓ при пустом поле листают историю отправленных строк.
    if (HandleChatHistoryKey(key)) {
      RefreshChatSuggest();
      return;
    }
    // Строка чата — обычное поле: стрелки, Home/End, Delete, буфер обмена и
    // Ctrl+Z работают по каретке текста, мировый undo сюда не доходит.
    if (HandleFieldKey(chat_.Field(), key)) {
      chat_history_.Reset();
      RefreshChatSuggest();
    }
    return;
  }
  if ((key.mod & SDL_KMOD_CTRL) != 0 && key.key == SDLK_Z) {
    UndoLastAction();
    return;
  }
  if (HandleAoeKeyDown(key)) {
    return;
  }

  switch (key.key) {
    case SDLK_PAGEUP:
      ScrollLog(kLogVisibleLines);
      break;
    case SDLK_PAGEDOWN:
      ScrollLog(-kLogVisibleLines);
      break;
    case SDLK_END:
      log_scroll_.ToNewest();
      break;
    case SDLK_F5:
      SaveGame();
      break;
    case SDLK_F9:
      LoadGame();
      break;
    case SDLK_C:
      ClaimSelectedToken();
      break;
    case SDLK_V:
      CycleSelectedColor();
      break;
    case SDLK_L:
      OpenSheet();
      break;
    case SDLK_B:
      OpenBestiary();
      break;
    case SDLK_K:
      OpenConditions();
      break;
    case SDLK_X:
      OpenActions();
      break;
    case SDLK_M:
      if (FindSelectedToken() == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectToken));
      } else {
        show_movement_range_ = !show_movement_range_;
      }
      break;
    case SDLK_J:
      JumpSelectedToken();
      break;
    case SDLK_F:
      if ((key.mod & SDL_KMOD_SHIFT) != 0) {
        ClearAoe();
      } else {
        ToggleAoeMode();
      }
      break;
    case SDLK_R:
      ReleaseSelectedToken();
      break;
    case SDLK_A:
      AttackTarget((key.mod & SDL_KMOD_SHIFT) != 0,
                   (key.mod & SDL_KMOD_CTRL) != 0,
                   (key.mod & SDL_KMOD_ALT) != 0);
      break;
    case SDLK_U:
      OpenSpellbook();
      break;
    case SDLK_Z:
      CycleAttackProfile((key.mod & SDL_KMOD_SHIFT) != 0 ? -1 : 1);
      break;
    case SDLK_S:
      RollSave();
      break;
    case SDLK_H:
      UseInspiration();
      break;
    case SDLK_I:
      RollInitiative();
      break;
    case SDLK_HOME:
      // Игроку Home возвращает к своему персонажу (или к свободному, если
      // персонажа ещё нет); DM по-прежнему видит карту целиком.
      if (options_.mode == AppMode::kClient) {
        CenterCameraOnFocus();
      } else {
        CenterCamera();
      }
      break;
    case SDLK_TAB:
      OpenScenes();
      break;
    case SDLK_T:
      if ((key.mod & SDL_KMOD_SHIFT) != 0) {
        OpenCombat();
      } else if (options_.mode == AppMode::kHost) {
        if (view_.EncounterState().active) {
          SendCommand(EndEncounter{});
        } else {
          SendCommand(StartEncounter{});
        }
      }
      break;
    default:
      HandleDmHotkey(key.key);
      break;
  }
}

auto App::HandleDmHotkey(SDL_Keycode key) -> void {
  if (options_.mode != AppMode::kHost) {
    return;
  }
  const auto spawn_at_cursor = [this](TokenKind kind) -> void {
    // Создаём строго под текущим курсором: панель лога перекрывает низ
    // карты, поэтому устаревшая клетка наведения поставила бы токен не туда,
    // куда указывал DM.
    const Cell target = CellFromPixel(mouse_x_, mouse_y_);
    if (!view_.Map().Contains(target)) {
      view_.AddLocalLine("Нельзя создать токен за пределами карты");
      return;
    }
    if (view_.Map().IsBlocked(target)) {
      view_.AddLocalLine("Нельзя создать токен в стене");
      return;
    }
    const bool player = kind == TokenKind::kPlayer;
    SendCommand(AddToken{
        .name = player ? "Персонаж" : "Монстр",
        .cell = target,
        .owner = player ? std::string() : std::string(kDmOwner),
        .kind = kind,
        .hit_dice_count = player ? 0 : 2,
        .auto_hp = true,
    });
  };

  switch (key) {
    case SDLK_P:
      spawn_at_cursor(TokenKind::kPlayer);
      break;
    case SDLK_DELETE:
      RequestDeleteSelectedToken();
      break;
    case SDLK_EQUALS:
    case SDLK_KP_PLUS:
      AdjustSelectedHp(1);
      break;
    case SDLK_MINUS:
    case SDLK_KP_MINUS:
      AdjustSelectedHp(-1);
      break;
    case SDLK_RIGHTBRACKET:
      AdjustSelectedInitiative(1);
      break;
    case SDLK_LEFTBRACKET:
      AdjustSelectedInitiative(-1);
      break;
    case SDLK_G:
      SendCommand(NextTurn{});
      break;
    default:
      break;
  }
}

auto App::HandleMouseDown(const SDL_MouseButtonEvent& button) -> void {
  // Панели списков рисуются поверх карты и первыми забирают клик.
  const TokenId listed =
      view_.EncounterState().active
          ? InitiativeTokenAt(renderer_, text_.get(), view_.Tokens(),
                              view_.EncounterState(), button.x, button.y)
          : 0;
  if (listed != 0) {
    selected_id_ = listed;
    dragging_ = false;
    drag_target_.reset();
    measure_start_.reset();
    measure_end_.reset();
    return;
  }
  const int player_row = PlayerRowAt(
      renderer_, text_.get(), players_.size(), players_panel_rect_.y,
      players_scrollbar_.offset, players_scrollbar_.window, button.x, button.y);
  if (player_row >= 0) {
    SelectPlayerToken(player_row);
    measure_start_.reset();
    measure_end_.reset();
    return;
  }
  const Cell cell = CellFromPixel(button.x, button.y);
  if (aoe_mode_) {
    mouse_x_ = button.x;
    mouse_y_ = button.y;
    UpdateAoeFromCursor();
    return;
  }
  if ((SDL_GetModState() & SDL_KMOD_ALT) != 0) {
    measuring_ = true;
    measure_start_ = cell;
    measure_end_ = cell;
    return;
  }
  measure_start_.reset();
  measure_end_.reset();
  selected_id_ = TokenAt(cell);
  const Token* token = FindSelectedToken();
  // Повторяем GameServer::CanControl: свободных NPC двигает любой игрок,
  // чужих персонажей и монстров с владельцем тащить нельзя.
  const bool free_npc = token != nullptr && token->owner.empty() &&
                        token->kind != TokenKind::kPlayer;
  const bool locked = token != nullptr && !free_npc &&
                      !SamePlayerName(token->owner, options_.player_name) &&
                      options_.mode == AppMode::kClient;
  dragging_ = selected_id_ != 0 && !locked;
  drag_target_.reset();
  if (dragging_) {
    drag_target_ = cell;
  }
}

auto App::HandleMouseUp(const SDL_MouseButtonEvent& button) -> void {
  if (measuring_) {
    measuring_ = false;
    return;
  }
  if (!dragging_) {
    return;
  }
  const Cell cell = CellFromPixel(button.x, button.y);
  const Token* token = FindSelectedToken();
  // Обычный клик выбирает токен; ход отправляем, только если он сдвинулся.
  if (token != nullptr && view_.Map().Contains(cell) && token->cell != cell) {
    // В неразведанную клетку игрок не ходит: сервер всё равно откажет, а так
    // он получает понятную подсказку без лишней команды.
    if (options_.mode == AppMode::kClient && !client_is_dm_ &&
        !view_.Fog().IsExplored(cell)) {
      view_.AddLocalLine(std::string(strings::kCellNotExplored));
    } else {
      // Ctrl+перетаскивание — ползание, если токен «сбит с ног».
      SubmitMove(cell, (SDL_GetModState() & SDL_KMOD_CTRL) != 0);
    }
  }
  dragging_ = false;
  drag_target_.reset();
}

auto App::HandleMouseMotion(const SDL_MouseMotionEvent& motion) -> void {
  mouse_x_ = motion.x;
  mouse_y_ = motion.y;
  const Cell cell = CellFromPixel(motion.x, motion.y);
  if (aoe_mode_) {
    UpdateAoeFromCursor();
    return;
  }
  if (measuring_) {
    measure_end_ = cell;
    return;
  }
  if (!dragging_) {
    return;
  }
  if (view_.Map().Contains(cell)) {
    drag_target_ = cell;
  }
}

auto App::CellFromPixel(float x, float y) const -> Cell {
  return CameraCellAt(camera_, x, y);
}

auto App::TokenAt(Cell cell) const -> TokenId {
  if (!view_.Fog().IsVisible(cell)) {
    return 0;
  }
  const auto& tokens = view_.Tokens();
  for (const Token& token : tokens | std::views::reverse) {
    if (token.cell == cell) {
      return token.id;
    }
  }
  return 0;
}

auto App::SubmitMove(Cell target, bool crawl, bool jump) -> void {
  SendCommand(MoveToken{
      .id = selected_id_, .target = target, .crawl = crawl, .jump = jump});
  // Клиент рисует свой ход сразу: ответ сервера по интернету идёт заметное
  // время, и без прогноза токен успевает отскочить на старую клетку.
  if (options_.mode == AppMode::kClient) {
    view_.PredictMove(selected_id_, target, CurrentTimeSeconds());
  }
}

auto App::JumpSelectedToken() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  const Cell target = CellFromPixel(mouse_x_, mouse_y_);
  if (!view_.Map().Contains(target)) {
    view_.AddLocalLine("Клетка прыжка за пределами карты");
    return;
  }
  if (target == token->cell) {
    view_.AddLocalLine("Наведите курсор на клетку прыжка");
    return;
  }
  SubmitMove(target, false, true);
}

auto App::SubmitPing(Cell cell) -> void {
  if (!view_.Map().Contains(cell)) {
    view_.AddLocalLine("Метка за пределами карты");
    return;
  }
  SendCommand(PingAt{.cell = cell});
}

auto App::PruneStaleViewState() -> void {
  const auto has_token = [this](TokenId id) -> bool {
    return id != 0 && std::ranges::any_of(view_.Tokens(),
                                          [id](const Token& token) -> bool {
                                            return token.id == id;
                                          });
  };
  if (!has_token(selected_id_)) {
    selected_id_ = 0;
    dragging_ = false;
    drag_target_.reset();
    measuring_ = false;
    measure_start_.reset();
    measure_end_.reset();
  }
  if (sheet_state_.active_ && !has_token(sheet_state_.token_id_)) {
    CloseSheet();
  }
  if (conditions_active_ && !has_token(conditions_token_id_)) {
    CloseConditions();
  }
  if (actions_active_ && !has_token(actions_token_id_)) {
    CloseActions();
  }
}

// Смена хода выбирает действующий токен, чтобы карточка и горячие клавиши
// относились к тому, кто ходит. DM видит любого, игроку выбор меняем только
// на его персонажа: чужой ход не должен отбирать у него свой лист и реакции.

auto App::FollowActiveTurn() -> void {
  if (!in_game_) {
    followed_turn_id_ = 0;
    return;
  }
  const Encounter& encounter = view_.EncounterState();
  const TokenId active =
      encounter.active && encounter.turn_index < encounter.order.size()
          ? encounter.order[encounter.turn_index]
          : 0;
  if (active == followed_turn_id_) {
    return;
  }
  followed_turn_id_ = active;
  if (active == 0) {
    return;
  }
  for (const Token& token : view_.Tokens()) {
    if (token.id != active) {
      continue;
    }
    if (!IsDm() && !SamePlayerName(token.owner, options_.player_name)) {
      return;
    }
    if (!view_.Fog().IsVisible(token.cell)) {
      return;
    }
    selected_id_ = token.id;
    dragging_ = false;
    drag_target_.reset();
    measure_start_.reset();
    measure_end_.reset();
    return;
  }
}

}  // namespace dnd
