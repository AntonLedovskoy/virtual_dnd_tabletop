#pragma once

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/autosave.h"
#include "core/camera.h"
#include "core/campaign.h"
#include "core/campaign_io.h"
#include "core/campaign_save.h"
#include "core/chat_command.h"
#include "core/chat_history.h"
#include "core/chat_input.h"
#include "core/chat_suggest.h"
#include "core/class_rules.h"
#include "core/client_view.h"
#include "core/conditions.h"
#include "core/content_library.h"
#include "core/delete_confirm.h"
#include "core/editor_paint.h"
#include "core/editor_token.h"
#include "core/exit_dialog.h"
#include "core/focus_order.h"
#include "core/game_server.h"
#include "core/image_name.h"
#include "core/local_transport.h"
#include "core/log_history.h"
#include "core/log_scroll.h"
#include "core/menu_model.h"
#include "core/overlay.h"
#include "core/overlay_io.h"
#include "core/overlay_save.h"
#include "core/scrollbar.h"
#include "core/session_log.h"
#include "core/sheet.h"
#include "core/sheet_layout.h"
#include "core/status_message.h"
#include "net/net_client.h"
#include "net/net_server.h"
#include "render/editor_renderer.h"
#include "render/menu_renderer.h"
#include "render/ui_renderer.h"

struct TTF_Font;

namespace dnd {

class TextRenderer;
class UpdateService;
struct MenuUpdate;

enum class AppMode : std::uint8_t { kHost, kClient };

struct AppOptions {
  AppMode mode = AppMode::kHost;
  std::string connect_host = "127.0.0.1";
  std::uint16_t port = 7777;
  std::string player_name = "player";
  std::string password;
  bool auto_start = false;
  bool start_editor = false;
  // `--no-update-check`: зарезервирован под проверку обновлений (7.3), пока
  // ни на что не влияет.
  bool no_update_check = false;
  // `--gpu-ui`: рендерер SDL_GPU (Vulkan) и SDF-шейдер скруглений вместо
  // запечённых тайлов. По умолчанию d3d11 — путь проверенный временем.
  bool gpu_ui = false;
};

// Штрих кисти в редакторе: зажатая ЛКМ рисует, ПКМ стирает.
enum class EditorPaintMode : std::uint8_t {
  kNone = 0,
  kBrush = 1,
  kErase = 2,
};

// Владеет окном/рендерером SDL и связывает ввод с командами, локальным
// авторитетным GameServer и ClientView. Режим хоста обслуживает удалённых
// клиентов по TCP; режим клиента работает с удалённым хостом без локального
// сервера.

struct EditorState {
  std::size_t scene_ = 0;
  bool scenes_active_ = false;
  std::size_t scenes_selected_ = 0;
  std::size_t scenes_first_row_ = 0;
  StatusMessage scenes_status_;
  bool scene_edit_ = false;
  TextFieldState scene_edit_field_{kMaxSceneNameLength};
  bool scene_edit_ignore_text_ = false;
  DeleteConfirm delete_scene_;
  EditorBrush brush_ = EditorBrush::kWall;
  StatusMessage status_;
  bool panel_visible_ = true;
  EditorPaintMode paint_mode_ = EditorPaintMode::kNone;
  PaintDrag stroke_;
  DeleteConfirm delete_token_;
  TokenId drag_token_ = 0;
  bool token_edit_ = false;
  TokenId token_edit_id_ = 0;
  TextFieldState token_edit_field_{kMaxTokenNameLength};
  bool token_edit_ignore_text_ = false;
  bool background_edit_ = false;
  TextFieldState background_field_{kMaxImageNameLength};
  bool background_ignore_text_ = false;
  bool inspector_active_ = false;
  Cell inspector_cell_{};
  int inspector_field_ = 0;
  CellProps inspector_props_{};
  int inspector_cover_side_ = 0;
  CoverLevel inspector_cover_level_ = CoverLevel::kNone;
};

struct UpdateState {
  std::unique_ptr<UpdateService> service_;
  bool dismissed_ = false;
  std::optional<VersionMismatch> mismatch_;
};

struct CharacterPanel {
  bool active = false;
  bool creating = false;
  Cell cell{};
  Token draft;
  CharacterChoice choice;
  std::vector<std::string> labels;
  std::vector<CharacterChoice> options;
  std::size_t row = 0;
  std::optional<AsiDraft> asi;
  int asi_row = 0;
  std::string title;
};
struct SheetState {
  bool active_ = false;
  bool read_only_ = false;
  TokenId token_id_ = 0;
  SheetField field_ = SheetField::kAc;
  SheetText text_;
  std::size_t weapon_row_ = 0;
  std::size_t armor_row_ = 0;
  std::size_t weapon_scroll_ = 0;
  std::size_t armor_scroll_ = 0;
  // Прокрутка содержимого страницы листа в пикселях: сетка листа просторная
  // и целиком в панель не влезает.
  float scroll_ = 0.0F;
  // Активное поле листа: каретка, выделение, прокрутка, стек отмены и состав
  // IME. Правила поля — валидатор AcceptSheetCandidate.
  TextFieldState edit_;
  // Поле под курсором: hover рамки и I-beam (только для правящего листа).
  std::optional<SheetField> hovered_field_;
};

// Какую прокрутку ведёт полоса под мышью: у каждой панели своя.
enum class ScrollbarTarget : std::uint8_t {
  kNone = 0,
  kLog = 1,
  kHistory = 2,
  kBestiary = 3,
  kSpellbook = 4,
  kConditions = 5,
  kCombat = 6,
  kScenes = 7,
  kEditorScenes = 8,
  kSheetWeapons = 9,
  kSheetArmors = 10,
  kChatSuggest = 11,
  kSheetPage = 12,
  kTokenPanel = 13,
  kPlayersPanel = 14,
};

class App {
 public:
  explicit App(AppOptions options);
  ~App() noexcept;

  App(const App&) = delete;
  auto operator=(const App&) -> App& = delete;

  auto Initialize() -> bool;
  auto Shutdown() -> void;

  auto HandleEvent(SDL_Event event) -> void;
  // Масштаб интерфейса для стола с проектором: логическое разрешение меньше
  // окна, поэтому панели и текст рисуются крупнее.
  auto ApplyUiScale() -> void;
  auto CycleUiScale(int steps) -> void;
  auto Iterate() -> void;

 private:
  auto StartHost() -> bool;
  auto StartClient() -> bool;
  auto StartEditor() -> void;
  auto SaveScene() -> void;
  auto LoadScene() -> void;
  auto ResizeScene(int width, int height) -> void;
  auto CenterCamera() -> void;
  // Минимум окна под панель меню 640x660 с полями при текущем масштабе
  // интерфейса; при уменьшении окна ниже минимума оно подрастает, чтобы
  // контент не обрезался.
  auto UpdateWindowMinimumSize() -> void;
  // Камера игрока при входе: свой персонаж, свободный персонаж или зона
  // партии вместо середины большой карты.
  auto CenterCameraOnFocus() -> void;
  auto ApplyEditorBrush(Cell cell) -> void;
  // Штрих кисти: клетки между последовательными положениями курсора.
  auto BeginEditorStroke(EditorPaintMode mode, Cell cell) -> void;
  auto ContinueEditorStroke(Cell cell) -> void;
  auto EndEditorStroke() -> void;
  auto PaintEditorCell(Cell cell, EditorPaintMode mode) -> void;
  auto EraseEditorCell(Cell cell) -> void;
  // Токен под клеткой: по нему ЛКМ не рисует, а ПКМ просит подтверждение.
  [[nodiscard]] auto EditorTokenAt(Cell cell) const -> const Token*;
  [[nodiscard]] auto FindEditorToken(TokenId id) const -> const Token*;
  [[nodiscard]] auto FindEditorToken(TokenId id) -> Token*;
  auto RequestDeleteEditorToken(TokenId id) -> void;
  // Перетаскивание токена ЛКМ: клетка проверяется в core/editor_token.
  auto MoveEditorToken(TokenId id, Cell cell) -> void;
  // Следующий цвет палитры для выбранного токена.
  auto CycleEditorTokenColor() -> void;
  // Переименование выбранного токена прямо в панели редактора.
  auto BeginEditorTokenRename() -> void;
  auto CancelEditorTokenRename() -> void;
  auto CommitEditorTokenRename() -> void;
  auto HandleEditorTokenTextInput(const char* text) -> void;
  auto HandleEditorTokenEditKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Подложка карты в редакторе: M открывает строку, Enter применяет.
  auto BeginEditorBackgroundEdit() -> void;
  auto CancelEditorBackgroundEdit() -> void;
  auto CommitEditorBackgroundEdit() -> void;
  auto HandleEditorBackgroundTextInput(const char* text) -> void;
  auto HandleEditorBackgroundKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Инспектор клетки в редакторе: G открывает свойства под курсором.
  auto OpenEditorInspector() -> void;
  auto CloseEditorInspector() -> void;
  auto ApplyEditorInspector() -> void;
  auto HandleEditorInspectorKeyDown(const SDL_KeyboardEvent& key) -> void;
  [[nodiscard]] auto EditorInspectorFields() const
      -> std::vector<std::pair<std::string, std::string>>;
  auto AddEditorToken(Cell cell, TokenKind kind) -> void;
  // Бестиарий в редакторе: шаблон копируется в токен прямо в сцене.
  auto SpawnEditorBestiary(int index, bool group) -> void;
  auto HandleEditorKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleEditorMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleEditorMouseUp(const SDL_MouseButtonEvent& button) -> void;
  // Список сцен в редакторе: выбор цели для F5 и новая сцена из карты.
  auto OpenEditorScenes() -> void;
  auto CloseEditorScenes() -> void;
  auto HandleEditorScenesKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleEditorScenesMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleEditorScenesTextInput(const char* text) -> void;
  auto SwitchEditorScene(std::size_t index) -> void;
  auto CreateEditorScene() -> void;
  // Переименование и удаление карты в панели редактора.
  auto BeginEditorSceneRename() -> void;
  auto CancelEditorSceneRename() -> void;
  auto CommitEditorSceneRename() -> void;
  auto RequestDeleteEditorScene() -> void;
  auto DeleteEditorScene(std::size_t index) -> void;
  auto HandlePanMotion(const SDL_MouseMotionEvent& motion) -> void;
  auto HandleWheel(const SDL_MouseWheelEvent& wheel) -> void;
  auto SubmitMenu() -> void;
  // Возвращает стол в стартовое меню: хост сохраняет кампанию и закрывает
  // порт, клиент разрывает соединение. Мир при этом не сбрасывается.
  auto ExitToMenu() -> void;
  // Диалог подтверждения выхода: кнопки «Выйти в меню» и «Остаться».
  // Фокус при открытии на «Выйти в меню», Tab его меняет, Enter/Space нажимают
  // кнопку в фокусе, Esc закрывает диалог.
  auto OpenExitDialog() -> void;
  auto CloseExitDialog() -> void;
  [[nodiscard]] auto ExitDialogButtonAt(float x, float y) const
      -> ExitDialogButton;
  auto ActivateExitDialog(ExitDialogButton button) -> void;
  auto HandleExitDialogKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleExitDialogMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleExitDialogMouseUp(const SDL_MouseButtonEvent& button) -> void;
  auto HandleExitDialogMouseMotion(const SDL_MouseMotionEvent& motion) -> void;
  auto HandleMenuKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleMenuTextInput(const char* text) -> void;
  auto HandleMenuMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleMenuMouseMotion(const SDL_MouseMotionEvent& motion) -> void;
  auto HandleMenuMouseUp(const SDL_MouseButtonEvent& button) -> void;
  // Фаза 3: кнопки меню — виджет под точкой, hover/захват, клик на MOUSE_UP.
  [[nodiscard]] auto MenuWidgetAt(float x, float y) const -> MenuWidget;
  // Включённость виджета из состояния экрана: серая кнопка не берёт захват.
  [[nodiscard]] auto MenuWidgetEnabled(MenuWidget widget) const -> bool;
  // Разносит фокус цепочки и включённость по машинам кнопок — единственный
  // источник вида кнопки для отрисовки.
  auto SyncMenuButtons() -> void;
  auto SetMenuHot(MenuWidget widget) -> void;
  auto CaptureMenuWidget(MenuWidget widget) -> bool;
  auto ReleaseMenuCapture() -> void;
  auto ReleaseMenuCapture(float x, float y) -> void;
  auto PerformMenuWidget(MenuWidget widget) -> void;
  // Каретка в поле меню по координате мыши: select_word — двойной клик,
  // extend — Shift+клик и перетаскивание.
  auto PlaceMenuCaret(MenuField field, const SDL_FRect& rect, float x,
                      bool extend, bool select_word) -> void;
  // Раскладка меню при текущем размере окна; false — размеров ещё нет.
  [[nodiscard]] auto MenuLayoutNow(MenuLayout& layout) const -> bool;
  // Фокус меню: индекс виджета в цепочке Tab. Поля экрана получают фокус
  // только отсюда, поэтому одновременно сфокусировано не больше одного.
  auto SetMenuFocus(int index) -> void;
  auto FocusMenuField(MenuField field) -> void;
  auto BlurMenuFields() -> void;
  // Переключение вкладки: цепочка виджетов у неё другая, фокус встаёт на саму
  // вкладку.
  auto SwitchMenuTab(MenuTab tab) -> void;
  // Виджет меню под фокусом; nullptr — фокуса нет.
  [[nodiscard]] auto MenuFocusItemNow() const -> const MenuFocusItem*;
  // Кэш метрик поля меню: адрес, порт, имя, пароль.
  [[nodiscard]] auto MenuFieldCacheFor(MenuField field) -> TextFieldCache*;
  // Правка однострочного поля по клавише: каретка, выделение, буфер обмена,
  // Ctrl+Z (только текст поля).
  // true — клавиша обработана полем и дальше не идёт.
  static auto HandleFieldKey(TextFieldState& field,
                             const SDL_KeyboardEvent& key) -> bool;
  // Активное текстовое поле сейчас: меню, чат, поля листа, редактора, условий
  // или журнала. nullptr — ввод идёт не в поле или панель его не держит.
  [[nodiscard]] auto ActiveTextField() -> TextFieldState*;
  // SDL_EVENT_TEXT_EDITING: состав IME в активное поле.
  auto HandleTextEditing(const SDL_TextEditingEvent& edit) -> void;
  // ↑/↓ в чате: история отправленных строк при пустом поле.
  auto HandleChatHistoryKey(const SDL_KeyboardEvent& key) -> bool;
  // ↑/↓ при открытой подсказке команд: выбор строки подсказки.
  auto HandleChatSuggestKey(const SDL_KeyboardEvent& key) -> bool;
  // Строки подсказки для отрисовки и попадания мышью: имена команд с их
  // коротким назначением в порядке совпадений.
  [[nodiscard]] auto ChatSuggestView() const -> std::vector<ChatSuggestEntry>;
  // Enter или клик по строке: выбранная команда подставляется в поле, строка
  // остаётся активной. true — команда подставлена.
  auto AcceptChatSuggest() -> bool;
  // Клик по подсказке команд: строка под курсором выбирается и подставляется
  // в поле. true — клик пришёлся на строку.
  auto HandleChatSuggestClick(float x, float y) -> bool;
  // ЛКМ при активном вводе чата: строка подсказки выбирается и подставляется
  // в поле; клик мимо открытой панели подсказки закрывает её, как Esc, а при
  // закрытой подсказке клик мимо поля ввода закрывает чат, тоже как Esc.
  auto HandleChatMouseDown(float x, float y) -> void;
  // Строка подсказки под курсором становится выбранной (та же строка, что
  // двигают стрелки и колесо). Курсор мимо строк — выбор не меняется.
  auto SelectChatSuggestUnderCursor() -> void;
  // Пересчитывает подсказку команд под текст поля чата и роль игрока.
  auto RefreshChatSuggest() -> void;
  // I-beam над полем ввода, стрелка в остальном окне.
  auto UpdateTextCursor(bool over_field) -> void;
  // Баннер обновления в меню: что показать и что делает кнопка.
  [[nodiscard]] auto MenuUpdateState() const -> MenuUpdate;
  // Диалог несовпадения версий после отказа хоста: тексты и кнопки.
  [[nodiscard]] auto MenuMismatchState() const -> MenuMismatch;
  auto CloseMismatch() -> void;
  // Диалог партии от другой версии кампании в меню хоста: открывается по
  // клику на строку партии (или A/N) и просит выбрать «Принять» или
  // «Начать новую». Модальный: Esc закрывает, Tab меняет кнопку, Enter/Space
  // нажимают кнопку в фокусе.
  auto OpenPartyDialog(PartyDialogButton focus) -> void;
  auto ClosePartyDialog() -> void;
  [[nodiscard]] auto PartyDialogButtonAt(float x, float y) const
      -> PartyDialogButton;
  auto ActivatePartyDialog(PartyDialogButton button) -> void;
  auto HandlePartyDialogKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Кнопка диалога: обновление (если помогает) или страница релизов.
  auto HandleMismatchAction() -> void;
  // Версия хоста и последний известный релиз для отказа по протоколу.
  [[nodiscard]] auto MismatchInfo() const -> VersionMismatch;
  // Баннер во время партии: подменять exe можно только из меню.
  [[nodiscard]] auto SessionUpdateText() const -> std::string;
  auto HandleUpdateAction() -> void;
  // Автосейв кампании дописывается, затем exe подменяется и игра выходит.
  auto ApplyUpdate() -> void;
  auto UpdatePlayersFromRoster(const std::vector<RosterEntry>& roster) -> void;
  // Клик по ростору выбирает персонажа игрока.
  auto SelectPlayerToken(int row) -> void;
  auto PumpHost() -> void;
  auto PumpClient() -> void;
  // После полной пересинхронизации выбранный токен мог исчезнуть: сбрасываем
  // выделение и панели, привязанные к пропавшим токенам.
  auto PruneStaleViewState() -> void;
  // Прокрутка лога: положительное значение — вверх, к старым строкам.
  auto ScrollLog(int lines) -> void;
  // Держит прокрученный лог на тех же строках, когда приходят новые.
  auto SyncLogScroll() -> void;
  // Модальный журнал стола: читает session.log с диска, ищет без учёта
  // регистра и листает прошлые сессии.
  auto OpenLogHistory() -> void;
  auto CloseLogHistory() -> void;
  auto HandleLogHistoryKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleLogHistoryTextInput(const char* text) -> void;
  // Пишет новые строки лога в session.log рядом с .exe.
  auto OpenSessionLog() -> void;
  auto FlushSessionLog() -> void;
  auto ApplyOutcome(PeerId from, const CommandOutcome& outcome) -> void;
  auto HandleMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleMouseUp(const SDL_MouseButtonEvent& button) -> void;
  auto HandleMouseMotion(const SDL_MouseMotionEvent& motion) -> void;
  // Полосы прокрутки панелей: попадание идёт по геометрии прошлого кадра
  // (те же числа, что у отрисовки), клик по бегунку захватывает перетаскивание
  // до MOUSE_UP, клик по дорожке перескакивает на новое место.
  [[nodiscard]] auto HandleScrollbarMouseDown(float x, float y) -> bool;
  [[nodiscard]] auto HandleScrollbarMouseUp() -> bool;
  [[nodiscard]] auto HandleScrollbarMouseMotion(float y) -> bool;
  auto CancelScrollbarDrag() -> void;
  [[nodiscard]] auto ScrollbarOf(ScrollbarTarget target) const
      -> const ScrollbarMetrics*;
  auto ApplyScrollbarOffset(ScrollbarTarget target, std::size_t offset) -> void;
  [[nodiscard]] auto TryGrabScrollbar(ScrollbarTarget target, float x, float y)
      -> bool;
  auto HandleKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleDmHotkey(SDL_Keycode key) -> void;
  auto SubmitMove(Cell target, bool crawl = false, bool jump = false) -> void;
  auto JumpSelectedToken() -> void;
  // Показывает всему столу клетку «сюда» (Alt+ПКМ или /ping).
  auto SubmitPing(Cell cell) -> void;
  auto SendCommand(const Command& command) -> void;
  auto SubmitChat() -> void;

  auto OpenSheet() -> void;
  auto CloseSheet() -> void;
  auto SaveSheet() -> void;
  // Общая отрисовка листа: в игре — токен ClientView, в редакторе — сцены.
  auto OpenCharacter(const Token* token, const std::string& class_id = {})
      -> void;
  auto BuildCharacterRows() -> void;
  auto CharacterKey(SDL_Keycode key) -> void;
  auto CharacterClick(float x, float y) -> void;
  auto ConfirmCharacterChoice(const CharacterChoice& choice) -> void;
  auto DrawActiveSheet() -> void;
  auto LoadSheetFields(const Token& token) -> void;
  // Переносит поле листа в TextFieldState с валидатором AcceptSheetCandidate:
  // правка идёт через TextEdit, а SheetText хранит последний принятый текст.
  auto SheetEditFromText() -> void;
  auto SheetTextFromEdit() -> void;
  auto SelectSheetField(SheetField field) -> void;
  // Прокрутка содержимого страницы листа в пикселях с упором в конец
  // страницы: шапка и подсказка внизу панели остаются на месте.
  auto ClampSheetScroll() -> void;
  // Колесо над листом: шаг прокрутки страницы (кроме страницы снаряжения).
  auto ScrollSheetPage(int direction) -> void;
  // Сдвигает страницу так, чтобы активное поле с подписью было видно.
  auto ScrollSheetToField() -> void;
  // Можно ли править текущее поле: не просмотр, не переключатель, не выведено
  // из характеристик и не максимум HP в авто-режиме.
  [[nodiscard]] auto CanEditSheetField() const -> bool;
  // То же для конкретного поля листа: по нему решаются hover, курсор и клик.
  [[nodiscard]] auto SheetFieldEditable(SheetField field) const -> bool;
  [[nodiscard]] auto ReadSheetValues(SheetValues& values) -> bool;
  // Сообщение об ошибке: в редакторе в панель, в игре в лог.
  auto ShowStatus(std::string_view message) -> void;
  auto HandleSheetKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Мышь в листе: клик по полю выбирает его и ставит каретку, двойной клик
  // выделяет слово, Shift продлевает выделение; в просмотре клик листает
  // страницы, а в снаряжении выбирает строку каталога.
  auto HandleSheetMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto HandleSheetMouseMotion(const SDL_MouseMotionEvent& motion) -> void;
  auto PlaceSheetCaret(const SheetRect& rect, float x, bool extend,
                       bool select_word) -> void;
  // Страница «Снаряжение»: списки каталога вместо полей, поэтому клавиши и
  // применение строки живут отдельно. true — клавиша обработана.
  [[nodiscard]] auto HandleSheetEquipmentKey(const SDL_KeyboardEvent& key)
      -> bool;
  auto ApplySheetEquipmentRow() -> void;
  auto ScrollSheetEquipment(int delta) -> void;
  // Токен открытого листа: в игре — из ClientView, в редакторе — из сцены.
  [[nodiscard]] auto SheetToken() const -> const Token*;
  auto HandleSheetTextInput(const char* text) -> void;
  auto RollSave() -> void;
  auto RollInitiative() -> void;
  // «Вдохновение героя» выбранного токена: следующий его бросок d20 идёт
  // дважды с лучшим результатом (клавиша H).
  auto UseInspiration() -> void;
  // Атака выбранным токеном по цели под курсором; сервер применяет урон.
  // knockout — нокаут 2024 в ближнем бою.
  auto AttackTarget(bool advantage, bool disadvantage, bool knockout) -> void;
  // Смена профиля атаки выбранного токена по кругу (клавиша Z).
  auto CycleAttackProfile(int delta) -> void;
  [[nodiscard]] auto CanEditToken(const Token& token) const -> bool;
  // Лист своего и любого чужого персонажа открыт на просмотр; прочие токены
  // (монстры, NPC) показывает только DM или их владелец.
  [[nodiscard]] auto CanOpenSheet(const Token& token) const -> bool;
  // DM ведёт стол: правит листы, состояния и прочие данные токенов.
  [[nodiscard]] auto IsDm() const -> bool;
  auto OpenBestiary() -> void;
  auto HandleBestiaryKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Сдвигает окно списка бестиария на delta строк.
  auto ScrollBestiary(int delta) -> void;
  // Модальная книга заклинаний выбранного токена (10.3): Z открывает, Esc/Z
  // закрывает, стрелки листают известные заклинания, 0–9 задают уровень
  // ячейки (0 — заговор), Enter сотворяет выбранное. DM на хосте.
  auto OpenSpellbook() -> void;
  auto HandleSpellbookKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto ScrollSpellbook(int delta) -> void;
  // Известные заклинания выбранного токена (книга токена из контента).
  [[nodiscard]] auto SpellbookEntries() const -> std::vector<SpellProfile>;
  // Ставит одного монстра или группу из 3–5 под курсором. index — строка
  // файла контента, а не номер в окне.
  auto SpawnBestiary(int index, bool group) -> void;
  auto OpenConditions() -> void;
  auto CloseConditions() -> void;
  auto ToggleCondition(int index, bool until_removed) -> void;
  // Назначает источник выбранному состоянию по токену под курсором, пустая
  // клетка или сам токен снимают источник.
  auto SetConditionSourceFromCursor() -> void;
  auto HandleConditionsKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto HandleConditionsTextInput(const char* text) -> void;
  auto ApplyConditionDc() -> void;
  // Снять один уровень истощения из черновика состояний.
  auto RemoveExhaustionLevelFromDraft() -> void;
  // Добавить своё состояние из строки ввода.
  auto ApplyConditionCustom(bool until_removed) -> void;
  // Панель действий хода: рывок, отход, уклонение и остальные приёмы 2024.
  auto OpenActions() -> void;
  auto CloseActions() -> void;
  auto HandleActionsKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Состав боя: DM решает, кто ходит в инициативе, а кто ждёт за сценой.
  auto OpenCombat() -> void;
  auto CloseCombat() -> void;
  auto HandleCombatKeyDown(const SDL_KeyboardEvent& key) -> void;
  auto ToggleCombatParticipant() -> void;
  auto ToggleAoeMode() -> void;
  auto ClearAoe() -> void;
  auto SendAoe(const AoeTemplate& aoe) -> void;
  auto UpdateAoeFromCursor() -> void;
  auto HandleAoeKeyDown(const SDL_KeyboardEvent& key) -> bool;
  auto ClaimSelectedToken() -> void;
  auto ReleaseSelectedToken() -> void;
  // Новый ход в бою выбирает своего токена: DM — любого, игрок — своего.
  auto FollowActiveTurn() -> void;
  [[nodiscard]] auto PlayerHasCharacter() const -> bool;
  auto CycleSelectedColor() -> void;
  auto AdjustSelectedHp(int delta) -> void;
  auto AdjustSelectedInitiative(int delta) -> void;
  auto SaveGame() -> void;
  auto LoadGame() -> void;
  // Кампанию пишет только редактор: игра меняет лишь оверлей партии.
  auto SaveCampaign() -> void;
  // Ставит кампанию в фоновую запись; кадр диск не ждёт.
  auto RequestCampaignSave() -> void;
  // Партия: запись оверлея, явная и фоновая.
  auto SaveOverlay() -> bool;
  auto RequestOverlaySave() -> void;
  [[nodiscard]] auto OverlayFilePath() const -> std::filesystem::path;
  // Библиотека кампаний: файлы *.dndcamp рядом с .exe и выбор при старте.
  auto RefreshCampaignLibrary() -> void;
  // Режим загрузки: редактор видит только кампанию, игра — с партией.
  enum class LoadMode : std::uint8_t { kEditor, kGame };
  // Читает выбранный файл в campaign_/scene_/server_/view_; false — не вышло.
  auto LoadSelectedCampaign(LoadMode mode) -> bool;
  // Пустой слот: кампания из scene.dndscene или стартовой карты.
  auto PrepareDefaultCampaign() -> void;
  // Собирает campaign_ из base_campaign_ и overlay_.
  auto ApplyPartyToCampaign() -> void;
  // «Новая партия»: оверлей выбранной кампании начинается с чистого листа.
  auto StartNewParty() -> void;
  // Подтверждение партии от другой версии кампании.
  auto AcceptParty() -> void;
  // «Сбросить сцену к кампании»: убрать запись оверлея для активной сцены.
  auto ResetActiveSceneToCampaign() -> void;
  auto HandleMenuCommand(MenuCommand command) -> void;
  auto SelectCampaign(int delta) -> void;
  // Сохраняет мир хоста в активную сцену кампании и в оверлей партии.
  auto StoreActiveScene() -> void;
  // Изменение мира: партия уйдёт на диск после kAutosaveDelay.
  auto MarkPartyDirty() -> void;
  auto CheckAutosave() -> void;
  // Заменяет мир и пересобирает вид хоста, клиентам уходит ViewUpdated.
  auto ResetWorld(GameSnapshot snapshot) -> void;
  // Восстановление мира без сброса боя (для Ctrl+Z).
  auto RestoreUndoWorld(GameSnapshot snapshot) -> void;
  auto ApplyWorld(GameSnapshot snapshot, bool reset_encounter) -> void;
  auto BroadcastWorld() -> void;
  // Отмена последнего действия DM: храним до 10 предыдущих снапшотов.
  auto PushUndo(GameSnapshot snapshot) -> void;
  auto UndoLastAction() -> void;
  auto ClearUndo() -> void;
  // Удаление токена требует повторного Del в течение 3 секунд.
  auto RequestDeleteSelectedToken() -> void;
  // Пишет строку лога всем за столом (смена сцены и подобное).
  auto Announce(std::string text) -> void;
  // В игре сцены только загружаются: структуру кампании правит редактор.
  auto SwitchScene(std::size_t index) -> void;
  auto OpenScenes() -> void;
  auto CloseScenes() -> void;
  auto HandleScenesKeyDown(const SDL_KeyboardEvent& key) -> void;
  // Клик по сцене выбирает её, двойной — открывает.
  auto HandleScenesMouseDown(const SDL_MouseButtonEvent& button) -> void;
  auto SwitchSceneByName(std::string_view name) -> void;
  // Подложка карты: текстура из файла рядом с .exe и её отрисовка под сеткой.
  auto BackgroundTexture(std::string_view image) -> SDL_Texture*;
  auto DrawBackground(const GridMap& map, const MapBackground& background)
      -> void;
  // Портреты токенов: одна текстура на имя файла, nullptr — файла нет.
  auto PortraitTexture(const std::string& image) -> SDL_Texture*;
  auto LoadFont() -> void;

  [[nodiscard]] auto CellFromPixel(float x, float y) const -> Cell;
  [[nodiscard]] auto TokenAt(Cell cell) const -> TokenId;
  [[nodiscard]] auto FindSelectedToken() const -> const Token*;
  // Текст нижней подсказки: набор клавиш зависит от режима, выделения и роли.
  [[nodiscard]] auto BottomHintText() const -> std::string;

  AppOptions options_;

  EditorState editor_state_;
  UpdateState update_state_;
  CharacterPanel character_;
  SheetState sheet_state_;

  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  TTF_Font* font_ = nullptr;
  std::unique_ptr<TextRenderer> text_;
  bool ttf_initialized_ = false;

  GameSnapshot scene_;
  Campaign campaign_;
  // Авторский файл кампании: игра его только читает.
  Campaign base_campaign_;
  Overlay overlay_;
  GameServer server_;
  ClientView view_;
  LocalTransport transport_;
  NetServer net_server_;
  NetClient net_client_;
  // Файлы кампаний рядом с .exe (только имена), отсортированы.
  std::vector<std::string> campaign_files_;
  std::size_t campaign_index_ = 0;

  MenuState menu_;
  // Фокус меню: индекс виджета в цепочке MenuFocusChain или kNoFocus.
  int menu_focus_ = kNoFocus;
  // Фаза 3: кнопки меню. menu_buttons_ — машины состояний виджетов, по одной
  // на MenuWidget: наведение, захват, включённость и фокус цепочки Tab.
  // captured_widget_ — виджет, на котором зажата ЛКМ: клик срабатывает на
  // MOUSE_UP внутри него, отпускание снаружи отменяет жест.
  MenuWidget captured_widget_ = MenuWidget::kNone;
  std::array<ButtonState, kMenuWidgetCount> menu_buttons_;
  // Кэши метрик полей меню: TTF пересчитывается только при смене текста.
  MenuFieldCaches menu_field_caches_;
  // ЛКМ в поле тянет выделение до MOUSE_UP.
  bool menu_field_dragging_ = false;
  // Поле меню под курсором: подсветка рамки и подписи (hover).
  MenuField menu_hovered_field_ = MenuField::kNone;
  // Курсор окна: I-beam над полем ввода и стрелка в остальном меню.
  SDL_Cursor* text_cursor_ = nullptr;
  SDL_Cursor* arrow_cursor_ = nullptr;
  bool cursor_is_text_ = false;
  std::vector<std::string> local_addresses_;
  std::vector<std::string> players_;
  // Владелец токенов для каждой строки ростера; пусто у DM.
  std::vector<std::string> player_owners_;
  bool in_game_ = false;
  bool in_editor_ = false;
  // Esc без активного режима спрашивает подтверждение выхода в меню.
  bool exit_confirm_active_ = false;
  // Кнопки диалога выхода: фокус и машины состояний.
  ExitDialogState exit_dialog_;
  // Сцена, которую редактор сейчас правит и куда пишет F5.
  std::size_t editor_scene_ = 0;
  bool editor_scenes_active_ = false;
  std::size_t editor_scenes_selected_ = 0;
  StatusMessage editor_scenes_status_;
  // Имя карты в панели редактора набирается с нуля; первый TEXT_INPUT — это
  // сама клавиша R.
  bool editor_scene_edit_ = false;
  std::string editor_scene_edit_buffer_;
  bool editor_scene_edit_ignore_text_ = false;
  DeleteConfirm delete_editor_scene_;
  bool client_connecting_ = false;
  // Проверка обновлений работает в фоне; сервис создаётся в Initialize даже
  // при --no-update-check, просто с выключенной проверкой.
  std::unique_ptr<UpdateService> update_service_;
  // «Позже» в баннере: до перезапуска игры больше не показываем.
  bool update_dismissed_ = false;
  // Отказ хоста по протоколу: диалог версий в меню, пока его не закроют.
  std::optional<VersionMismatch> version_mismatch_;

  EditorBrush editor_brush_ = EditorBrush::kWall;
  StatusMessage editor_status_;
  bool editor_panel_visible_ = true;
  EditorPaintMode editor_paint_mode_ = EditorPaintMode::kNone;
  PaintDrag editor_stroke_;
  // ПКМ по токену удаляет его только вторым нажатием в течение 3 с.
  DeleteConfirm delete_editor_token_;
  TokenId editor_drag_token_ = 0;
  bool editor_token_edit_ = false;
  TokenId editor_token_edit_id_ = 0;
  std::string editor_token_edit_buffer_;
  // Первый TEXT_INPUT после R — сама клавиша, её не вводим.
  bool editor_token_edit_ignore_text_ = false;
  // Подложка карты: M открывает строку «файл, off, opacity N, scale N».
  bool editor_background_edit_ = false;
  std::string editor_background_buffer_;
  bool editor_background_ignore_text_ = false;
  // Инспектор клетки: G открывает панель свойств под курсором.
  bool editor_inspector_active_ = false;
  Cell editor_inspector_cell_{};
  int editor_inspector_field_ = 0;
  CellProps editor_inspector_props_{};
  int editor_inspector_cover_side_ = 0;
  CoverLevel editor_inspector_cover_level_ = CoverLevel::kNone;

  // Перетаскивание выделения в поле листа (как у полей меню).
  bool sheet_field_dragging_ = false;
  bool sheet_active_ = false;
  bool sheet_read_only_ = false;
  TokenId sheet_token_id_ = 0;
  SheetField sheet_field_ = SheetField::kAc;
  SheetText sheet_text_;
  // Страница «Снаряжение»: строка каждого списка и окно прокрутки.
  std::size_t sheet_weapon_row_ = 0;
  std::size_t sheet_armor_row_ = 0;
  std::size_t sheet_weapon_scroll_ = 0;
  std::size_t sheet_armor_scroll_ = 0;

  bool bestiary_active_ = false;
  // Библиотека читается один раз на старте и дальше неизменна: сохранения и
  // протокол по-прежнему хранят статы токена, а не id шаблона.
  std::vector<MonsterTemplate> bestiary_;
  std::string bestiary_warning_;
  // Снаряжение из того же файла контента: сервер копирует профиль в токен по
  // id, лист показывает список.
  std::vector<WeaponTemplate> weapons_;
  std::vector<ArmorTemplate> armors_;
  // Книга заклинаний из контента (10.3): сервер ищет по id и копирует профиль
  // в токен; панель Z показывает известные токену заклинания.
  std::vector<SpellTemplate> spells_;
  // Первая строка окна списка: файл контента может быть длиннее панели.
  std::size_t bestiary_first_row_ = 0;
  bool conditions_active_ = false;
  bool conditions_read_only_ = false;
  TokenId conditions_token_id_ = 0;
  std::vector<Condition> conditions_draft_;
  std::size_t conditions_selected_ = 0;
  std::size_t conditions_first_row_ = 0;
  bool conditions_dc_edit_ = false;
  // КД сохраняется числом 0..kMaxSaveDc: две цифры и запас.
  TextFieldState conditions_dc_field_{4};
  // Ввод своего состояния: T открывает строку, Enter добавляет.
  bool conditions_custom_edit_ = false;
  TextFieldState conditions_custom_field_{kMaxConditionNameBytes};
  // Первый TEXT_INPUT после T — это сама горячая клавиша, её не вводим.
  bool conditions_custom_ignore_text_ = false;

  bool actions_active_ = false;
  TokenId actions_token_id_ = 0;
  // Модальный состав боя: строка списка всех видимых токенов.
  bool combat_active_ = false;
  std::size_t combat_selected_ = 0;
  std::size_t combat_first_row_ = 0;

  bool scenes_active_ = false;
  std::size_t scenes_selected_ = 0;
  std::size_t scenes_first_row_ = 0;

  // Геометрия полос последнего кадра: по ней же ловит мышь.
  ScrollbarMetrics log_scrollbar_;
  ScrollbarMetrics history_scrollbar_;
  ScrollbarMetrics bestiary_scrollbar_;
  ScrollbarMetrics spellbook_scrollbar_;
  ScrollbarMetrics conditions_scrollbar_;
  ScrollbarMetrics combat_scrollbar_;
  ScrollbarMetrics scenes_scrollbar_;
  ScrollbarMetrics editor_scenes_scrollbar_;
  ScrollbarMetrics chat_suggest_scrollbar_;
  // Левая колонка: карточка токена и список игроков листаются своей полосой.
  ScrollbarMetrics token_scrollbar_;
  ScrollbarMetrics players_scrollbar_;
  SheetEquipScrollbars sheet_scrollbars_;
  ScrollbarMetrics sheet_page_scrollbar_;
  ScrollbarTarget scrollbar_drag_ = ScrollbarTarget::kNone;
  // На сколько пикселей курсор отстоит от верха бегунка при перетаскивании.
  float scrollbar_grab_dy_ = 0.0F;

  // Модальная книга заклинаний выбранного токена (10.3): Z открывает, лист
  // известных заклинаний — из книги токена; 1–9 уровень ячейки, 0 заговор,
  // Enter сотворяет выбранное. Только DM и владелец с листом и вне боя.
  bool spellbook_active_ = false;
  std::size_t spellbook_selected_ = 0;
  std::size_t spellbook_first_row_ = 0;
  int spellbook_slot_level_ = 0;

  bool show_movement_range_ = false;
  bool aoe_mode_ = false;
  bool measuring_ = false;
  std::optional<Cell> measure_start_;
  std::optional<Cell> measure_end_;
  Camera camera_;
  bool panning_ = false;
  float pan_last_x_ = 0.0F;
  float pan_last_y_ = 0.0F;

  bool client_connected_ = false;
  bool client_is_dm_ = false;
  // Игрок уже выбирал персонажа в этой кампании: повторный выбор сервер
  // отклонит, поэтому подсказка «забрать» больше не показывается.
  bool claimed_once_ = false;
  std::chrono::steady_clock::time_point next_reconnect_;
  std::chrono::steady_clock::time_point connect_deadline_;

  ChatInput chat_;
  // История отправленных строк чата: ↑/↓ при пустом поле.
  ChatHistory chat_history_;
  // Автодополнение команд чата: список под полем, пока строка начинается с «/».
  ChatSuggest chat_suggest_;
  // Кэш метрик строки чата: TTF не пересчитывается на каждый кадр каретки.
  TextFieldCache chat_field_cache_;
  // Кэш метрик активного поля листа (каретка, выделение, прокрутка).
  TextFieldCache sheet_field_cache_;
  // Кэши полей остальных панелей: общий виджет поля ввода просит метрики.
  TextFieldCache history_field_cache_;
  TextFieldCache conditions_field_cache_;
  TextFieldCache editor_field_cache_;
  TextFieldCache editor_scenes_field_cache_;
  TextFieldCache scenes_field_cache_;

  AutosaveTimer autosave_;
  // Автосейв пишет кампанию в отдельном потоке, чтобы кадр не ждал диск.
  CampaignSaver campaign_saver_;
  // Игра пишет оверлей партии, а не кампанию.
  OverlaySaver overlay_saver_;
  bool campaign_file_loaded_ = false;
  bool party_exists_ = false;
  bool party_error_ = false;
  bool party_mismatch_ = false;
  // Диалог выбора партии поверх меню хоста: кнопки и открыт ли он.
  PartyDialogState party_dialog_state_;
  bool party_dialog_open_ = false;
  // Последняя запись партии не дошла до диска: менять кампанию нельзя, пока
  // повторная запись не удастся.
  bool overlay_write_failed_ = false;
  // «Новая партия» требует повторного N.
  DeleteConfirm new_party_confirm_;
  // Правка мира: номер текущей версии и версии, ушедшей в последнюю запись.
  std::uint64_t world_revision_ = 0;
  std::uint64_t saved_revision_ = 0;

  bool help_active_ = false;
  LogScroll log_scroll_{kLogVisibleLines};
  // Журнал стола: строки session.log, отфильтрованные по запросу.
  bool history_active_ = false;
  std::vector<HistoryLine> history_lines_;
  std::vector<std::size_t> history_matches_;
  TextFieldState history_query_field_{kMaxHistoryQueryBytes};
  LogScroll history_scroll_{kLogHistoryVisibleRows};
  // Индекс в kUiScales: 1.0, 1.25, 1.5, 2.0.
  int ui_scale_index_ = 0;
  // Файл сессии и число строк, которые в него уже попали.
  SessionLog session_log_;
  std::size_t log_written_ = 0;
  // Верхняя граница панели лога в прошлом кадре; 0 — панели не было.
  float log_top_ = 0.0F;
  // Прямоугольники левых панелей в прошлом кадре: по ним колесо и строка
  // игроков под мышью. Пустой прямоугольник — панели не было.
  SDL_FRect token_panel_rect_{};
  SDL_FRect players_panel_rect_{};
  std::size_t token_scroll_ = 0;
  std::size_t players_first_row_ = 0;

  // Кэш картинки подложки: одна текстура на текущее имя файла.
  SDL_Texture* background_texture_ = nullptr;
  std::string background_texture_name_;
  // Кэш портретов токенов по имени файла.
  std::map<std::string, SDL_Texture*> portrait_textures_;
  // Размер группы монстров; сид не важен, важна неповторяемость.
  std::mt19937 rng_{std::random_device{}()};

  std::deque<GameSnapshot> undo_stack_;
  DeleteConfirm delete_token_;

  TokenId selected_id_ = 0;
  // Активный токен прошлого кадра: выбор переезжает только при смене хода.
  TokenId followed_turn_id_ = 0;
  bool dragging_ = false;
  std::optional<Cell> drag_target_;
  float mouse_x_ = 0.0F;
  float mouse_y_ = 0.0F;
};

}  // namespace dnd
