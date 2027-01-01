#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/chat_command.h"

namespace dnd {

// Сколько строк подсказки видно одновременно: длинный список листается
// окном, как бестиарий.
inline constexpr std::size_t kChatSuggestVisibleRows = 6;

// Одно имя команды из общего списка: из него же строится разбор в
// ParseChatCommand, чтобы подсказка не разошлась с синтаксисом.
struct ChatCommandInfo {
  std::string_view name;
  // Вид, который даёт разбор строки без аргументов (для синонимов один вид).
  ChatCommandKind kind = ChatCommandKind::kSay;
  // Команду понимает только DM (хост); игроку она не подсказывается. Роль
  // всё равно проверяет сервер, здесь решается только показ.
  bool dm_only = false;
  // Команда ждёт аргумент: Enter после выбора дописывает пробел.
  bool has_args = false;
  // Синоним вида (второе имя): в таблице имена стоят по алфавиту, поэтому
  // основное имя для ChatCommandName задаёт этот флаг, а не порядок строк.
  bool alias = false;
};

// Полный список имён команд чата по алфавиту — в этом же порядке идут
// строки подсказки.
[[nodiscard]] auto ChatCommands() -> std::span<const ChatCommandInfo>;

// Имя команды из списка для вида kind; alternative — номер имени среди имён
// вида, сначала основное, затем синонимы (/rest — 0, /longrest — 1). Пустая
// строка, если такого имени нет.
[[nodiscard]] auto ChatCommandName(ChatCommandKind kind,
                                   std::size_t alternative = 0)
    -> std::string_view;

// Автодополнение команд чата: пока строка начинается с «/», над полем
// показывается список подходящих команд. Состояние (открыт ли список, какая
// строка выбрана и с какой начинается окно) живёт здесь, чтобы крайние
// случаи проверялись тестами без окна.
class ChatSuggest {
 public:
  // Пересчитывает список под текст поля. Повторный тот же текст ничего не
  // меняет: выбор и окно сохраняются, а подсказка, закрытая Enter или Esc,
  // сама не открывается.
  auto Update(std::string_view text, bool is_dm) -> void;

  // Esc: закрывает подсказку до следующей правки текста.
  auto Close() -> void;

  [[nodiscard]] auto Open() const -> bool;

  // Мышь: выбрать строку по индексу в полном списке совпадений (наведение
  // или клик по строке окна) — тот же выбор, что двигают стрелки. Окно не
  // сдвигается, если строка уже в нём. false — подсказка закрыта или индекс
  // вне списка.
  auto Select(std::size_t index) -> bool;

  // ↑/↓: выбор строки по кругу, окно следует за ним. false — подсказка
  // закрыта, и стрелки можно отдать истории чата.
  auto Move(int delta) -> bool;

  // Enter: подставляет выбранную команду в out (для команд с аргументом — с
  // пробелом после имени) и закрывает подсказку. false — подсказка закрыта.
  auto Accept(std::string& out) -> bool;

  // Колесо над подсказкой: окно сдвигается на delta строк, выбор остаётся
  // внутри окна.
  auto Scroll(int delta) -> void;

  // Полоса прокрутки: окно встаёт на строку offset (не дальше конца списка),
  // выбор остаётся внутри окна.
  auto SetFirstRow(std::size_t offset) -> void;

  // Индексы ChatCommands() в порядке показа и позиция выбора в них.
  [[nodiscard]] auto Matches() const -> const std::vector<std::size_t>& {
    return matches_;
  }
  [[nodiscard]] auto Selected() const -> std::size_t { return selected_; }
  [[nodiscard]] auto FirstRow() const -> std::size_t { return first_row_; }

 private:
  std::string text_;
  bool is_dm_ = false;
  std::vector<std::size_t> matches_;
  std::size_t selected_ = 0;
  std::size_t first_row_ = 0;
  bool dismissed_ = false;
};

}  // namespace dnd
