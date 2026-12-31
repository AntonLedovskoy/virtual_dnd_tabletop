#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace dnd {

// Лимит в байтах: 0 — без предела. Поля интерфейса передают свой предел.
inline constexpr std::size_t kUnlimitedTextBytes = 0;

// Глубина отмены в одном поле: хватает перепечатать строку, а память одной
// строкой ограничена.
inline constexpr std::size_t kTextEditUndoDepth = 64;

// Движение каретки: вид и направление одним значением, у Home/End
// направления нет. Стрелки принадлежат сфокусированному полю, а не фокусу.
enum class CaretMove : std::uint8_t {
  kCharLeft,
  kCharRight,
  kWordLeft,
  kWordRight,
  kHome,
  kEnd,
};

// Однострочное редактируемое поле без SDL: текст в байтах UTF-8, каретка и
// якорь выделения — смещения на границах символов, поэтому backspace и
// вставка никогда не рвут кириллицу.
//
// Правил поля (только цифры, диапазоны, префиксы урона) здесь нет: кандидата
// целиком проверяет core-функция поля (см. concepts/ui-input-widgets). Саму
// проверку подставляет вызывающий слой через SetValidator.
class TextEdit {
 public:
  // Принимает ли поле текст целиком после правки. Отказ оставляет текст,
  // каретку и стек отмены как были; пустой валидатор принимает всё.
  using Validator = std::function<bool(std::string_view candidate)>;

  explicit TextEdit(std::size_t max_bytes = kUnlimitedTextBytes);

  [[nodiscard]] auto Text() const -> const std::string&;
  [[nodiscard]] auto Size() const -> std::size_t;
  [[nodiscard]] auto Caret() const -> std::size_t;
  [[nodiscard]] auto Anchor() const -> std::size_t;
  [[nodiscard]] auto MaxBytes() const -> std::size_t;
  [[nodiscard]] auto HasSelection() const -> bool;
  // Границы выделения не зависят от направления движения.
  [[nodiscard]] auto SelectionStart() const -> std::size_t;
  [[nodiscard]] auto SelectionEnd() const -> std::size_t;
  [[nodiscard]] auto SelectedText() const -> std::string;

  // Проверка кандидата: nullptr снимает её (поле без правил).
  auto SetValidator(Validator validator) -> void;

  // Полная замена текста: обрезает по границе символа, каретка в конец.
  auto SetText(std::string_view text) -> void;
  // Каретка ставится на границу символа: позиция внутри символа откатывается
  // к его началу, позиция за текстом — к концу.
  auto SetCaret(std::size_t position) -> void;
  // Постановка каретки от мыши: extend продлевает выделение от якоря,
  // иначе якорь переезжает вместе с кареткой.
  auto PlaceCaret(std::size_t position, bool extend) -> void;

  auto MoveCaret(CaretMove move, bool extend) -> void;
  auto SelectAll() -> void;
  // Слово под позицией; на разделителе выделяет один символ.
  auto SelectWordAt(std::size_t position) -> void;
  // Снимает выделение: якорь встаёт на каретку.
  auto Collapse() -> void;

  // Вставка вместо выделения; лимит байтов соблюдается, символ не режется.
  auto Insert(std::string_view text) -> void;
  auto DeleteBackward() -> void;
  auto DeleteForward() -> void;
  // Ctrl+Backspace / Ctrl+Delete: слово целиком, разделители вместе с ним.
  auto DeleteWordBackward() -> void;
  auto DeleteWordForward() -> void;

  // Отмена последней правки (Ctrl+Z внутри поля): возвращает текст, каретку и
  // якорь. Каждая вставка и удаление — отдельный шаг; SetText стек очищает.
  [[nodiscard]] auto CanUndo() const -> bool;
  auto Undo() -> bool;
  auto ClearUndo() -> void;

 private:
  struct Snapshot {
    std::string text;
    std::size_t caret = 0;
    std::size_t anchor = 0;
  };

  // Принимает ли текст после правки; без валидатора — да.
  [[nodiscard]] auto Accepts(const std::string& candidate) const -> bool;
  // Стирает диапазон, если кандидат принят: снимок отмены и каретка только
  // после проверки.
  auto DeleteRange(std::size_t begin, std::size_t end) -> void;
  [[nodiscard]] auto SnapToBoundary(std::size_t position) const -> std::size_t;
  // Сколько байт вставки ещё влезает в лимит.
  [[nodiscard]] auto RoomFor(std::size_t selection_size) const -> std::size_t;
  // Запоминает состояние перед правкой, не давая стеку расти без предела.
  auto RecordUndo() -> void;

  std::string text_;
  std::size_t caret_ = 0;
  std::size_t anchor_ = 0;
  std::size_t max_bytes_ = kUnlimitedTextBytes;
  std::vector<Snapshot> undo_;
  Validator validator_;
};

}  // namespace dnd
