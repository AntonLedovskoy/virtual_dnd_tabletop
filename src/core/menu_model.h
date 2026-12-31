#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/overlay.h"
#include "core/text_field.h"

namespace dnd {

enum class MenuTab : std::uint8_t { kHost, kJoin, kEditor };

// Что меню хоста знает о партии выбранной кампании.
enum class PartyState : std::uint8_t {
  kNone,       // оверлея нет, начнётся новая партия
  kNew,        // оверлей есть, но в нём ещё нет изменений
  kContinued,  // партия продолжается
  kMismatch,   // оверлей от другой версии кампании, нужно подтверждение
};

struct PartySummary {
  PartyState state = PartyState::kNone;
  // Сколько сцен партии изменено и сколько из них уже сыграно.
  std::size_t changed_scenes = 0;
  std::size_t played_scenes = 0;
};

// Партия читается вместе с кампанией: существование файла и отпечаток
// приходят снаружи, потому что их знает только App.
[[nodiscard]] auto SummarizeParty(const Overlay& overlay, bool exists,
                                  bool mismatch) -> PartySummary;

// Действия меню хоста по клавише: N — новая партия, R — сбросить сцену к
// кампании, A — принять партию от другой версии кампании.
enum class MenuCommand : std::uint8_t {
  kNone,
  kNewParty,
  kResetScene,
  kAcceptParty,
};

[[nodiscard]] auto MenuCommandForChar(MenuTab tab, char key) -> MenuCommand;

enum class MenuField : std::int8_t {
  kNone = -1,
  kAddress = 0,
  kPort = 1,
  kName = 2,
  kPassword = 3,
};

// Пределы полей меню в байтах: одинаковы для отрисовки, ввода и тестов.
inline constexpr std::size_t kMenuAddressBytes = 128;

inline constexpr std::size_t kMenuPortBytes = 5;

inline constexpr std::size_t kMenuNameBytes = 64;

inline constexpr std::size_t kMenuPasswordBytes = 128;

// Состояние стартового меню. Живёт в ядре, потому что переход по виджетам,
// лимиты ввода и разбор адреса проверяются тестами без окна.
struct MenuState {
  MenuTab tab = MenuTab::kHost;
  MenuField active_field = MenuField::kNone;
  // Поля редактируются как однострочные виджеты: текст, каретка, выделение и
  // прокрутка живут в TextFieldState, иначе клик не поставит каретку в
  // середину строки. Текст читается только через MenuFieldText.
  TextFieldState address{kMenuAddressBytes};
  TextFieldState port{kMenuPortBytes};
  TextFieldState name{kMenuNameBytes};
  TextFieldState password{kMenuPasswordBytes};
  std::string status;
  bool busy = false;
  // Активная сцена кампании для вкладки хоста.
  std::string scene_name;
  std::size_t scene_count = 0;
  // Выбранный файл кампании: имя и позиция в библиотеке.
  std::string campaign_file;
  std::size_t campaign_index = 0;
  std::size_t campaign_count = 0;
  // Версия сборки и версия протокола для вкладки хоста.
  std::string version;
  int protocol = 0;
  // Строка партии: продолжение, новая партия или чужая версия кампании.
  PartyState party_state = PartyState::kNone;
  std::size_t party_scenes = 0;
};

// Поля вкладки в порядке обхода мыши и горячих клавиш.
[[nodiscard]] auto MenuFieldOrder(MenuTab tab) -> std::span<const MenuField>;

// Предел поля в байтах.
[[nodiscard]] auto MenuFieldLimit(MenuField field) -> std::size_t;

// Поле ввода поля меню или nullptr, если на этой вкладке такого поля нет.
[[nodiscard]] auto MenuFieldEdit(MenuState& menu, MenuField field)
    -> TextFieldState*;
[[nodiscard]] auto MenuFieldEdit(const MenuState& menu, MenuField field)
    -> const TextFieldState*;
// Текст поля для чтения и отправки в сеть; пусто для MenuField::kNone.
[[nodiscard]] auto MenuFieldText(const MenuState& menu, MenuField field)
    -> std::string_view;
// Поле, в котором сейчас стоит фокус: nullptr, если фокус не в поле.
[[nodiscard]] auto ActiveMenuEdit(MenuState& menu) -> TextFieldState*;

// Виджет меню в цепочке Tab: вкладка, поле вкладки или кнопка действия.
// Индексы первых трёх элементов совпадают с MenuTab: клик по вкладке ставит
// фокус прямо на неё.
struct MenuFocusItem {
  MenuTab tab = MenuTab::kHost;
  MenuField field = MenuField::kNone;
  bool action = false;
};

// Цепочка обхода Tab для вкладки: вкладки, поля вкладки, кнопка действия.
// Стрелки фокус не переводят — только Tab и Shift+Tab.
[[nodiscard]] auto MenuFocusChain(MenuTab tab)
    -> std::span<const MenuFocusItem>;

// Индекс поля в цепочке вкладки; kNoFocus, если поля на вкладке нет.
[[nodiscard]] auto MenuFocusIndexOf(MenuTab tab, MenuField field) -> int;

// Порт 1..65535 из строки поля. Ноль, пробелы и хвосты считаются ошибкой.
[[nodiscard]] auto ParsePort(std::string_view text, std::uint16_t& port)
    -> bool;

// Разобранный адрес подключения: «хост» или «хост:порт».
struct HostAddress {
  std::string host;
  std::uint16_t port = 0;
  bool has_port = false;
};

// Порт из адреса берётся, только если он корректный; иначе строка остаётся
// хостом целиком.
[[nodiscard]] auto SplitHostPort(std::string_view text) -> HostAddress;

}  // namespace dnd
