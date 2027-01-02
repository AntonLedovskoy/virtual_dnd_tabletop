#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/bestiary.h"
#include "core/campaign.h"
#include "core/encounter.h"
#include "core/equipment.h"
#include "core/exit_dialog.h"
#include "core/log_history.h"
#include "core/log_line.h"
#include "core/scrollbar.h"
#include "core/sheet.h"
#include "core/text_field.h"
#include "core/token.h"

struct SDL_Renderer;

namespace dnd {

class TextRenderer;
class TextFieldCache;
class AsiDraft;
auto DrawCharacterPanel(SDL_Renderer* renderer, TextRenderer* text,
                        const Token& token, const std::string& title,
                        const std::vector<std::string>& labels, std::size_t row)
    -> void;
[[nodiscard]] auto CharacterOptionAt(int width, int height, float line_height,
                                     std::size_t selected, std::size_t count,
                                     SDL_FPoint point)
    -> std::optional<std::size_t>;

struct AsiPanelLayout {
  struct Row {
    SDL_FRect bounds;
    SDL_FRect minus;
    SDL_FRect plus;
  };
  SDL_FRect bounds;
  std::array<Row, kAbilityCount> rows;
  SDL_FRect cancel;
  SDL_FRect apply;
};

[[nodiscard]] auto ComputeAsiPanelLayout(int width, int height)
    -> AsiPanelLayout;
auto DrawAsiPanel(SDL_Renderer* renderer, TextRenderer* text,
                  const Token& token, const AsiDraft& draft, int selected)
    -> void;

// Геометрия левых панелей (карточка токена и список игроков): общая для
// отрисовки, ограничения высоты по панели лога и попадания мышью.
inline constexpr float kPanelPadding = 10.0F;
inline constexpr float kTokenPanelX = 12.0F;
inline constexpr float kTokenPanelY = 12.0F;
inline constexpr float kTokenPanelWidth = 300.0F;
inline constexpr float kPlayersPanelX = 12.0F;
inline constexpr float kPlayersPanelWidth = 220.0F;
// Сколько строк игроков панель показывает без прокрутки.
inline constexpr std::size_t kPlayersPanelMaxRows = 8;

// Сколько строк лога помещается в нижнюю панель.
inline constexpr int kLogVisibleLines = 7;
// Сколько строк прошлых сессий видно в модальном журнале.
inline constexpr int kLogHistoryVisibleRows = 16;
// Сколько строк списков видно одновременно: состояния, сцены, состав боя.
inline constexpr std::size_t kConditionsVisibleRows = 8;
inline constexpr std::size_t kVisibleSceneRows = 6;
inline constexpr std::size_t kVisibleCombatRows = 14;
// Сколько строк бестиария видно одновременно. Клавиши 1–9 бьют по строкам
// окна, а не по всему файлу.
inline constexpr std::size_t kBestiaryVisibleRows = 9;
// Сколько строк книги заклинаний видно одновременно (10.3). Клавиши 1–9 в
// панели выбирают уровень ячейки, а не строку файла: список короче бестиария.
inline constexpr std::size_t kSpellbookVisibleRows = 9;

// Размер области рисования в координатах интерфейса: при включённом
// логическом масштабе это его логические размеры, иначе — размер вывода.
auto RenderSize(SDL_Renderer* renderer, int& width, int& height) -> bool;

// Полоса прокрутки панели: дорожка и бегунок справа внутри рамки. geometry
// приходит из core/scrollbar — из той же функции, что и попадание мышью.
auto DrawScrollbar(SDL_Renderer* renderer, const ScrollbarMetrics& bar) -> void;

// Нижняя панель с общим логом стола и строкой ввода чата. scroll — на
// сколько строк прокручено вверх от самых свежих. hint — готовая контекстная
// подсказка под строкой ввода (какие клавиши показать, решает App).
// field — поле чата с кареткой и выделением; nullptr рисует строку как текст.
// hovered — курсор над полем чата (общий виджет поля).
// scrollbar, если задан, получает геометрию нарисованной полосы для мыши.
// Возвращает верхнюю границу панели или 0, если она не нарисована.
auto DrawLogPanel(SDL_Renderer* renderer, TextRenderer* text,
                  const std::vector<LogLine>& lines, bool typing,
                  TextFieldState* field, TextFieldCache& cache, double now,
                  std::string_view hint, int scroll, bool hovered = false,
                  ScrollbarMetrics* scrollbar = nullptr) -> float;

// Верх нижней панели (лог и чат) без её отрисовки: левые панели ограничивают
// свою высоту этой границей и не уходят под чат. typing и hint — те же, что
// у DrawLogPanel. 0 — панели нет.
auto LogPanelTop(SDL_Renderer* renderer, TextRenderer* text, bool typing,
                 std::string_view hint) -> float;

// Верх рамки поля ввода чата при активном наборе (нижняя панель нарисована
// DrawLogPanel). На него опирается список автодополнения, чтобы стоять прямо
// над полем, а не над всей панелью лога. hint — та же подсказка, что у
// DrawLogPanel: панель меряется по ней и при наборе, поэтому её размер не
// зависит от активности строки ввода. 0 — панели нет.
auto ChatInputTop(SDL_Renderer* renderer, TextRenderer* text,
                  std::string_view hint) -> float;

// Прямоугольник рамки поля ввода чата: общий для отрисовки и проверки
// наведения мышью. hint — та же подсказка, что у DrawLogPanel. Пустой
// прямоугольник — панели нет.
auto ChatInputBounds(SDL_Renderer* renderer, TextRenderer* text,
                     std::string_view hint) -> SDL_FRect;

// Строка автодополнения чата: имя команды и её короткое назначение.
struct ChatSuggestEntry {
  std::string_view name;
  std::string_view purpose;
};

// Строка автодополнения чата под точкой: индекс в полном списке совпадений
// (строка окна). nullopt — мимо строк (подсказка, рамка, панель закрыта).
// Геометрия та же, что у DrawChatSuggestPanel, чтобы клик и наведение
// попадали в ту же строку, что и подсветка.
auto ChatSuggestRowAt(SDL_Renderer* renderer, TextRenderer* text,
                      const std::vector<ChatSuggestEntry>& entries,
                      std::size_t first_row, float field_top, float px,
                      float py) -> std::optional<std::size_t>;

// Прямоугольник панели подсказки команд: общий с отрисовкой, чтобы клик
// мимо панели не спутать с кликом по строке. Пустой прямоугольник — панели
// нет (список пуст, строки ввода нет или размеров окна ещё нет).
auto ChatSuggestPanelBounds(SDL_Renderer* renderer, TextRenderer* text,
                            const std::vector<ChatSuggestEntry>& entries,
                            std::size_t first_row, float field_top)
    -> SDL_FRect;

// Список автодополнения команд прямо над полем ввода чата: field_top — верх
// рамки поля (ChatInputTop), entries — уже отфильтрованные видимые команды,
// selected — выбранная строка (одна на все способы ввода), first_row — первая
// строка окна (не больше kChatSuggestVisibleRows строк). scrollbar, если
// задан, получает геометрию нарисованной полосы прокрутки: длинный список
// листается, короткий — нет.
auto DrawChatSuggestPanel(SDL_Renderer* renderer, TextRenderer* text,
                          const std::vector<ChatSuggestEntry>& entries,
                          std::size_t selected, std::size_t first_row,
                          float field_top,
                          ScrollbarMetrics* scrollbar = nullptr) -> void;

// Модальный журнал стола: строки session.log всех сессий, найденные по
// запросу. matches — индексы в lines, scroll — на сколько строк прокручено
// вверх от самых свежих. field — поле поиска (общий виджет поля ввода),
// hovered — курсор над ним.
auto DrawLogHistoryPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<HistoryLine>& lines,
                         const std::vector<std::size_t>& matches,
                         TextFieldState& field, TextFieldCache& cache,
                         double now, bool hovered, int scroll,
                         ScrollbarMetrics* scrollbar = nullptr) -> void;

// Прямоугольник поля поиска журнала стола; пустой — панели нет.
auto LogHistorySearchBounds(SDL_Renderer* renderer, TextRenderer* text)
    -> SDL_FRect;

// Сколько строк журнала реально помещается при текущем размере окна и
// масштабе: панель ужимается, а не вылезает за экран. Нужно App, чтобы
// прокрутка считала те же строки, что и отрисовка.
auto LogHistoryVisibleRows(SDL_Renderer* renderer, TextRenderer* text) -> int;

// Порядок инициативы справа сверху для видимых клиенту участников боя.
auto DrawInitiativePanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<Token>& tokens,
                         const Encounter& encounter) -> void;

// Модальный состав боя: все токены стола, `[+]` — участник. selected —
// строка списка, first_row — первая строка окна (полоса прокрутки двигает
// её, выбор остаётся внутри окна).
auto DrawCombatPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Token>& tokens,
                     const Encounter& encounter, std::size_t selected,
                     std::size_t first_row,
                     ScrollbarMetrics* scrollbar = nullptr) -> void;

// Токен из панели инициативы под точкой; 0 — мимо панели.
auto InitiativeTokenAt(SDL_Renderer* renderer, const TextRenderer* text,
                       const std::vector<Token>& tokens,
                       const Encounter& encounter, float px, float py)
    -> TokenId;

// Что писать о запасе движения: игрок вне боя не ограничен, DM — тоже.
enum class MovementInfo : std::uint8_t {
  kHidden = 0,
  kFree = 1,
  kBudget = 2,
};

// Сведения о выбранном токене слева сверху, включая подсказки о владельце.
// Возвращает нижнюю границу панели или 0, если ничего не нарисовано.
// max_panel_height > 0 ограничивает высоту панели (панель не заходит под
// чат); строки сверх окна листаются полосой прокрутки и колесом.
// scrollbar, если задан, получает геометрию полосы для мыши.
struct ActiveEffect;
auto DrawTokenPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token* token, const std::string& player_name,
                    bool is_client, bool can_claim, MovementInfo movement,
                    bool in_combat,
                    const std::vector<ActiveEffect>& active_effects = {},
                    float max_panel_height = 0.0F, std::size_t scroll = 0,
                    ScrollbarMetrics* scrollbar = nullptr) -> float;

// Список игроков слева из ростера хоста, размещается на заданной координате y.
// max_panel_height > 0 ограничивает высоту панели, лишние строки листаются
// полосой прокрутки. Возвращает нижнюю границу панели.
auto DrawPlayersPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const std::vector<std::string>& players, float panel_y,
                      std::size_t scroll = 0, float max_panel_height = 0.0F,
                      ScrollbarMetrics* scrollbar = nullptr) -> float;

// Номер строки игрока под точкой в панели, нарисованной на panel_y с
// первой видимой строкой first_row и окном visible_rows; -1 — мимо.
// Раскладка та же, что у DrawPlayersPanel.
auto PlayerRowAt(const SDL_Renderer* renderer, const TextRenderer* text,
                 std::size_t players, float panel_y, std::size_t first_row,
                 std::size_t visible_rows, float px, float py) -> int;

// Снаряжение для страницы листа: два списка каталога и их окна. Указатели
// nullptr — страница не открыта, списки пусты.
struct SheetEquipView {
  const std::vector<WeaponTemplate>* weapons = nullptr;
  const std::vector<ArmorTemplate>* armors = nullptr;
  std::size_t weapon_row = 0;
  std::size_t armor_row = 0;
  std::size_t weapon_scroll = 0;
  std::size_t armor_scroll = 0;
};

// Полосы прокрутки двух списков страницы «Снаряжение» (оружие и броня):
// заполняются отрисовкой, App попадает по ним мышью.
struct SheetEquipScrollbars {
  ScrollbarMetrics weapons;
  ScrollbarMetrics armors;
};

// Модальный лист персонажа или монстра. read_only — игрок только смотрит,
// поля не подсвечиваются и не редактируются. Страница выводится из active:
// «Основное», «Характеристики» или «Снаряжение». edit — поле активного поля
// листа с кареткой и выделением; nullptr или снятый фокус рисует простое
// поле. hovered — поле под курсором: рамка и подпись светлее. scroll —
// прокрутка содержимого страницы в пикселях (шапка и подсказка внизу
// стоят на месте); page_scrollbar, если задан, получает геометрию полосы
// прокрутки содержимого для мыши.
auto DrawSheetPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token& token, SheetField active,
                    const SheetText& fields, bool read_only,
                    TextFieldState* edit, TextFieldCache& cache, double now,
                    std::optional<SheetField> hovered = std::nullopt,
                    const SheetEquipView& equipment = {},
                    SheetEquipScrollbars* scrollbars = nullptr,
                    float scroll = 0.0F,
                    ScrollbarMetrics* page_scrollbar = nullptr) -> void;

// Модальный список бестиария. warning — проблема файла контента: строкой в
// шапке панели, пустая строка — всё прочитано. first_row — первая строка
// окна; в окне не больше kBestiaryVisibleRows записей.
auto DrawBestiaryPanel(SDL_Renderer* renderer, TextRenderer* text,
                       const std::vector<MonsterTemplate>& bestiary,
                       const std::string& warning, std::size_t first_row,
                       ScrollbarMetrics* scrollbar = nullptr) -> void;

// Модальная книга заклинаний выбранного токена (10.3): известные заклинания
// из каталога контента, уровень ячейки для сотворения и выбор. slot_level —
// 0 для заговора, 1..9 для ячейки; selected — строка в полном списке.
auto DrawSpellbookPanel(SDL_Renderer* renderer, TextRenderer* text,
                        const std::vector<SpellProfile>& spells, int slot_level,
                        std::size_t selected, std::size_t first_row,
                        ScrollbarMetrics* scrollbar = nullptr) -> void;

// Модальный список состояний выбранного токена. read_only — игрок только
// смотрит, состояния и КС задаёт DM. first_row — первая строка окна списка.
auto DrawConditionsPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const Token& token, const std::vector<Token>& tokens,
                         const std::vector<Condition>& conditions,
                         bool read_only, std::size_t selected,
                         std::size_t first_row, bool edit_dc,
                         TextFieldState* dc_field, bool edit_custom,
                         TextFieldState* custom_field, TextFieldCache& cache,
                         double now, ScrollbarMetrics* scrollbar = nullptr)
    -> void;

// Модальный список действий хода (2024): рывок, отход, уклонение и другие.
// own_turn — ход этого токена и действие ещё не потрачено.
auto DrawActionsPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const Token& token, bool own_turn) -> void;

// Модальный список сцен кампании для DM: имя, заметка, активная и выбранная.
// edit_label непустой, когда DM правит имя или заметку; status — сообщение
// об ошибке вместо подсказки. first_row — первая строка окна.
auto DrawScenesPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Scene>& scenes, std::size_t active,
                     std::size_t selected, std::size_t first_row,
                     const std::string& edit_label, TextFieldState* edit_field,
                     TextFieldCache& cache, double now,
                     const std::string& status, std::string_view hint,
                     ScrollbarMetrics* scrollbar = nullptr) -> void;

// Сцена под точкой в модальной панели сцен; kNoScene — мимо списка.
auto SceneRowAt(SDL_Renderer* renderer, const TextRenderer* text,
                const std::vector<Scene>& scenes, std::size_t first_row,
                float px, float py) -> std::size_t;

// Баннер поверх стола: связь с хостом потеряна, идёт переподключение.
auto DrawConnectionBanner(SDL_Renderer* renderer, TextRenderer* text,
                          std::string_view message) -> void;

// Модальная справка по клавишам: общая часть и набор роли.
auto DrawHelpPanel(SDL_Renderer* renderer, TextRenderer* text, bool is_dm)
    -> void;

// Прямоугольник панели справки: общий с отрисовкой, чтобы клик мимо
// закрывал справку. Пустой прямоугольник — размеров окна ещё нет.
auto HelpPanelBounds(SDL_Renderer* renderer, const TextRenderer* text,
                     bool is_dm) -> SDL_FRect;

// Геометрия диалога подтверждения выхода: одна для отрисовки и попадания
// мышью. Пустой optional — размеров окна ещё нет (или нет текста).
struct ExitDialogLayout {
  SDL_FRect panel;
  SDL_FRect exit_button;
  SDL_FRect stay_button;
};

[[nodiscard]] auto ComputeExitDialogLayout(SDL_Renderer* renderer,
                                           TextRenderer* text, bool is_host)
    -> std::optional<ExitDialogLayout>;

// Кнопка диалога выхода под точкой; kNone — мимо обеих кнопок.
[[nodiscard]] auto ExitDialogHitTest(const ExitDialogLayout& layout, float px,
                                     float py) -> ExitDialogButton;

// Подтверждение выхода в стартовое меню. is_host меняет текст: хост
// предупреждает, что отключит игроков. Кнопки «Выйти в меню» и «Остаться»
// рисуются по машинам диалога: вид и кольцо фокуса из одного источника.
auto DrawExitToMenuPanel(SDL_Renderer* renderer, TextRenderer* text,
                         bool is_host, const ExitDialogState& dialog) -> void;

}  // namespace dnd
