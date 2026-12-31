#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dnd {

// Сколько отправленных строк чата помнит история.
inline constexpr std::size_t kMaxChatHistoryLines = 50;

// История отправленных строк чата: ↑ листает назад, ↓ вперёд. Просмотр
// начинается только с пустого поля и запоминает черновик, который
// возвращается на выходе за последнюю строку. Текст поля и клавиши — в App.
class ChatHistory {
 public:
  // Запоминает отправленную строку. Пустая строка и повтор последней не
  // добавляются, нехватка места вытесняет самую старую. Просмотр сбрасывается.
  auto Push(std::string_view line) -> void;

  // Шаг назад (↑). draft — текущий текст поля: сохраняется при первом шаге.
  // true — есть более старая строка (она в out); false — листать нечего или
  // поле не пустое до начала просмотра.
  auto Previous(std::string_view draft, std::string& out) -> bool;

  // Шаг вперёд (↓). true — out обновлён: следующая строка или сохранённый
  // черновик; false — просмотр не шёл или впереди ничего нет.
  auto Next(std::string& out) -> bool;

  // Сброс просмотра: игрок изменил поле, чат закрыт или строка отправлена.
  auto Reset() -> void;

  [[nodiscard]] auto Browsing() const -> bool { return browsing_; }
  [[nodiscard]] auto Size() const -> std::size_t { return lines_.size(); }

 private:
  std::vector<std::string> lines_;
  // Индекс показанной строки, пока идёт просмотр.
  std::size_t index_ = 0;
  std::string draft_;
  bool browsing_ = false;
};

}  // namespace dnd
