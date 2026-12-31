#include <algorithm>
#include <cstddef>
#include <string>

#include "core/text_edit.h"
#include "core/utf8.h"
#include "test_support.h"

namespace {

// Границы символов и переходы по словам: на них стоят каретка и Ctrl+←/→.
auto TestUtf8Boundaries() -> void {
  Expect(dnd::IsCodePointBoundary("", 0), "an empty string has one boundary");
  const std::string cyrillic = "аб";
  Expect(dnd::IsCodePointBoundary(cyrillic, 0),
         "the string start is a boundary");
  Expect(dnd::IsCodePointBoundary(cyrillic, 2),
         "the second Cyrillic letter starts on a boundary");
  Expect(dnd::IsCodePointBoundary(cyrillic, 4),
         "the end of the string is a boundary");
  Expect(!dnd::IsCodePointBoundary(cyrillic, 1),
         "a byte inside a Cyrillic letter is not a boundary");
  Expect(!dnd::IsCodePointBoundary(cyrillic, 3),
         "the tail byte of a letter is not a boundary");

  Expect(dnd::NextCodePointStart(cyrillic, 0) == 2,
         "the next symbol after a Cyrillic letter is two bytes away");
  Expect(dnd::NextCodePointStart(cyrillic, 2) == 4,
         "the last Cyrillic letter ends the string");
  Expect(dnd::NextCodePointStart(cyrillic, 4) == 4,
         "the caret stays at the end of the text");
  Expect(dnd::NextCodePointStart("ab", 0) == 1, "an ASCII symbol is one byte");
  Expect(dnd::PreviousCodePointStart(cyrillic) == 2,
         "the previous symbol start is the second letter");

  Expect(dnd::CountCodePoints("") == 0, "an empty string has no symbols");
  Expect(dnd::CountCodePoints("ab") == 2, "ASCII counts by bytes");
  Expect(dnd::CountCodePoints("Привет") == 6, "Cyrillic counts by symbols");
  Expect(dnd::CountCodePoints("aб") == 2, "mixed text counts by symbols");

  Expect(dnd::Utf8PrefixLength("Привет", 3) == 2,
         "a partly fitting Cyrillic letter is left out whole");
  Expect(dnd::Utf8PrefixLength("Привет", 4) == 4,
         "a prefix ending on the symbol boundary is kept");
  Expect(dnd::Utf8PrefixLength("abc", 2) == 2, "an ASCII prefix fits exactly");
  Expect(dnd::Utf8PrefixLength("abc", 99) == 3,
         "a limit above the size keeps everything");
  Expect(dnd::Utf8PrefixLength("аб", 0) == 0, "no room means no prefix");
}

auto TestUtf8Words() -> void {
  const std::string text = "1d8+2 fire";
  // Слово — цифры, латиница, подчёркивание и любые байты не-ASCII.
  Expect(dnd::IsWordByte('7') && dnd::IsWordByte('x') && dnd::IsWordByte('_'),
         "digits, letters and underscore belong to a word");
  Expect(!dnd::IsWordByte(' ') && !dnd::IsWordByte('+'),
         "space and plus separate words");
  Expect(dnd::IsWordByte(0xD0U), "Cyrillic bytes belong to a word");

  Expect(dnd::NextWordEnd(text, 0) == 3, "the first word ends before the plus");
  Expect(dnd::NextWordEnd(text, 3) == 5,
         "the second word ends before the space");
  Expect(dnd::NextWordEnd(text, 5) == 10, "the last word ends the text");
  Expect(dnd::NextWordEnd(text, 10) == 10,
         "moving forward at the end stays put");

  Expect(dnd::PrevWordStart(text, 10) == 6,
         "the last word starts after the space");
  Expect(dnd::PrevWordStart(text, 6) == 4,
         "the next step lands on the second word");
  Expect(dnd::PrevWordStart(text, 4) == 0, "the first word starts the text");
  Expect(dnd::PrevWordStart(text, 0) == 0,
         "moving back at the start stays put");

  const std::string cyrillic = "раз два";
  Expect(dnd::NextWordEnd(cyrillic, 0) == 6, "a Cyrillic word ends whole");
  Expect(dnd::PrevWordStart(cyrillic, cyrillic.size()) == 7,
         "the last Cyrillic word starts whole");
}

// Набор текста, каретка и удаление по одному символу.
auto TestTyping() -> void {
  dnd::TextEdit edit;
  Expect(edit.Text().empty() && edit.Caret() == 0 && !edit.HasSelection(),
         "a new field is empty");
  Expect(edit.MaxBytes() == dnd::kUnlimitedTextBytes,
         "a field without a limit accepts any length");

  edit.Insert("привет");
  Expect(edit.Text() == "привет", "Cyrillic text is typed");
  Expect(edit.Caret() == 12, "the caret follows the typed text");
  edit.MoveCaret(dnd::CaretMove::kCharLeft, false);
  Expect(edit.Caret() == 10, "one step left skips a whole Cyrillic letter");
  edit.Insert("!");
  Expect(edit.Text() == "приве!т", "typing inserts in the middle");
  Expect(edit.Caret() == 11, "the caret moves past the inserted symbol");

  edit.SetText("13");
  edit.SetCaret(1);
  edit.Insert("2");
  Expect(edit.Text() == "123" && edit.Caret() == 2,
         "a digit is inserted between digits");

  edit.SetText("аб");
  edit.DeleteBackward();
  Expect(edit.Text() == "а", "backspace removes a whole Cyrillic letter");
  edit.DeleteBackward();
  Expect(edit.Text().empty() && edit.Caret() == 0,
         "backspace empties the field");
  edit.DeleteBackward();
  Expect(edit.Text().empty(), "backspace at the start does nothing");

  edit.SetText("аб");
  edit.SetCaret(0);
  edit.DeleteForward();
  Expect(edit.Text() == "б", "delete forward removes the first letter");
  edit.SetCaret(edit.Size());
  edit.DeleteForward();
  Expect(edit.Text() == "б", "delete forward at the end does nothing");
}

auto TestCaretMovement() -> void {
  dnd::TextEdit edit;
  edit.SetText("абв");
  edit.SetCaret(1);
  Expect(edit.Caret() == 0, "a caret inside a letter snaps to its start");
  edit.SetCaret(3);
  Expect(edit.Caret() == 2, "a caret after a letter start snaps back");
  edit.SetCaret(99);
  Expect(edit.Caret() == edit.Size(), "the caret never leaves the text");
  edit.SetCaret(0);

  edit.MoveCaret(dnd::CaretMove::kCharRight, false);
  Expect(edit.Caret() == 2, "the caret steps over a whole letter");
  edit.MoveCaret(dnd::CaretMove::kEnd, false);
  Expect(edit.Caret() == 6, "End jumps to the text end");
  edit.MoveCaret(dnd::CaretMove::kHome, false);
  Expect(edit.Caret() == 0, "Home jumps to the text start");

  edit.SetText("раз два три");
  edit.MoveCaret(dnd::CaretMove::kEnd, false);
  edit.MoveCaret(dnd::CaretMove::kWordLeft, false);
  Expect(edit.Caret() == 14, "Ctrl+Left goes to the last word start");
  edit.MoveCaret(dnd::CaretMove::kWordLeft, false);
  Expect(edit.Caret() == 7, "the next Ctrl+Left goes to the middle word");
  edit.MoveCaret(dnd::CaretMove::kWordRight, false);
  Expect(edit.Caret() == 13, "Ctrl+Right goes past the middle word");
}

// Выделение: Shift стрелками, мышь, слово, снятие.
auto TestSelection() -> void {
  dnd::TextEdit edit;
  edit.SetText("abcd");
  Expect(edit.SelectedText().empty(), "a field starts without a selection");

  edit.MoveCaret(dnd::CaretMove::kCharLeft, true);
  Expect(edit.HasSelection() && edit.SelectedText() == "d",
         "Shift+Left selects the last symbol");
  Expect(edit.SelectionStart() == 3 && edit.SelectionEnd() == 4,
         "the selection keeps its bounds while the caret moves left");
  edit.MoveCaret(dnd::CaretMove::kCharLeft, true);
  Expect(edit.SelectedText() == "cd", "the selection grows with Shift+Left");
  edit.MoveCaret(dnd::CaretMove::kCharRight, false);
  Expect(!edit.HasSelection() && edit.Caret() == 4,
         "a plain move collapses to the selection edge");

  edit.SelectAll();
  Expect(edit.SelectedText() == "abcd" && edit.SelectionStart() == 0 &&
             edit.SelectionEnd() == 4,
         "select all takes the whole text");
  edit.Collapse();
  Expect(!edit.HasSelection() && edit.Caret() == 4,
         "collapse keeps the caret and drops the selection");

  // Двойной клик: слово под курсором.
  edit.SetText("привет мир");
  edit.SelectWordAt(0);
  Expect(edit.SelectedText() == "привет",
         "a double click on a word selects it");
  edit.SelectWordAt(16);
  Expect(edit.SelectedText() == "мир",
         "a double click inside a word selects the whole word");
  edit.SelectWordAt(12);
  Expect(edit.SelectedText() == " ",
         "a double click on a separator selects the symbol");

  edit.SetText("1d8+2");
  edit.SelectWordAt(0);
  Expect(edit.SelectedText() == "1d8", "a word selection stops at the plus");

  // Выделение заменяется вставкой.
  edit.SelectAll();
  edit.Insert("б");
  Expect(edit.Text() == "б" && !edit.HasSelection(),
         "typing replaces the selection");
}

auto TestWordDeletion() -> void {
  dnd::TextEdit edit;
  edit.SetText("1d8+2 fire");
  edit.DeleteWordBackward();
  Expect(edit.Text() == "1d8+2 ", "Ctrl+Backspace drops the last word");
  edit.DeleteWordBackward();
  Expect(edit.Text() == "1d8+", "the separator goes with the word");
  edit.DeleteWordBackward();
  Expect(edit.Text().empty(), "the last word takes the whole text");

  edit.SetText("1d8+2 fire");
  edit.SetCaret(3);
  edit.DeleteWordForward();
  Expect(edit.Text() == "1d8 fire", "Ctrl+Delete drops the next word");
  edit.DeleteWordForward();
  Expect(edit.Text() == "1d8", "the separator goes with the next word");

  // Слово не режется посередине кириллицы.
  edit.SetText("раз два");
  edit.DeleteWordBackward();
  Expect(edit.Text() == "раз ", "Ctrl+Backspace keeps the Cyrillic word whole");
  Expect(dnd::IsCodePointBoundary(edit.Text(), edit.Text().size()),
         "the result stays valid UTF-8");

  // При выделении слово-удаление стирает только выделение.
  edit.SetText("раз два");
  edit.SetCaret(0);
  edit.PlaceCaret(6, true);
  edit.DeleteWordBackward();
  Expect(edit.Text() == " два", "a selection wins over the word deletion");
}

auto TestByteLimit() -> void {
  dnd::TextEdit limited(6);
  Expect(limited.MaxBytes() == 6, "the field keeps its byte limit");
  limited.Insert("привет");
  Expect(limited.Text() == "при" && limited.Size() == 6,
         "the byte limit keeps whole letters");
  limited.Insert("ет");
  Expect(limited.Text() == "при",
         "typing over the limit is refused, not written partly");

  limited.SetText("аб");
  Expect(limited.Size() == 4, "set text respects the limit");
  limited.Insert("в");
  Expect(limited.Text() == "абв" && limited.Size() == 6,
         "a letter that ends on the limit still fits");
  limited.Insert("г");
  Expect(limited.Text() == "абв", "no room leaves the text untouched");

  // Код-поинт длиннее свободного места не вставляется вовсе.
  dnd::TextEdit tight(5);
  tight.Insert("аб");
  tight.Insert("в");
  Expect(tight.Text() == "аб", "a letter that does not fit is dropped whole");

  // Замена выделения вписывается в лимит.
  dnd::TextEdit replace(6);
  replace.Insert("аб");
  replace.SelectAll();
  replace.Insert("вгд");
  Expect(replace.Text() == "вгд", "a replacement may use the selection room");
  replace.SelectAll();
  replace.Insert("жз");
  Expect(replace.Text() == "жз" && replace.Size() == 4,
         "a shorter replacement is accepted");

  dnd::TextEdit cut(4);
  cut.SetText("привет");
  Expect(cut.Text() == "пр", "set text cuts on a symbol boundary");
  Expect(dnd::IsCodePointBoundary(cut.Text(), cut.Text().size()),
         "the cut text stays valid UTF-8");
}

// Отмена: каждая вставка и удаление — шаг, шаги идут назад, SetText чистит.
auto TestUndo() -> void {
  dnd::TextEdit edit;
  Expect(!edit.CanUndo() && !edit.Undo(), "a new field has nothing to undo");
  edit.Insert("аб");
  edit.Insert("вг");
  Expect(edit.Text() == "абвг", "two insertions build the text");
  Expect(edit.Undo() && edit.Text() == "аб", "undo removes the last insertion");
  Expect(edit.CanUndo() && edit.Undo() && edit.Text().empty(),
         "undo removes the first insertion");
  Expect(!edit.CanUndo() && !edit.Undo(),
         "the undo stack empties after the first insertion");

  edit.SetText("привет мир");
  Expect(!edit.CanUndo(), "set text starts a fresh undo history");
  edit.MoveCaret(dnd::CaretMove::kEnd, false);
  edit.DeleteWordBackward();
  Expect(edit.Text() == "привет " && edit.CanUndo(),
         "deleting a word is an undoable step");
  Expect(edit.Undo() && edit.Text() == "привет мир",
         "undo returns the deleted word");
  Expect(edit.Caret() == edit.Size(), "undo restores the caret");

  // Глубина стека ограничена: самые старые шаги вытесняются.
  dnd::TextEdit deep;
  for (std::size_t i = 0; i < dnd::kTextEditUndoDepth + 5; ++i) {
    deep.Insert("я");
  }
  std::size_t steps = 0;
  while (deep.Undo()) {
    ++steps;
  }
  Expect(steps == dnd::kTextEditUndoDepth, "the undo stack stops at its depth");
  Expect(deep.Text().size() == 10, "the oldest insertions stay in place");

  // Правка без изменений (вставка в переполненное поле) не даёт шага.
  dnd::TextEdit full(2);
  full.SetText("аб");
  full.Insert("в");
  Expect(!full.CanUndo(), "a refused insertion records no undo step");
  full.ClearUndo();
  Expect(!full.CanUndo(), "clear undo empties the stack");
}

// Валидатор спрашивают до правки: отказ не меняет текст, каретку и undo.
auto TestValidator() -> void {
  dnd::TextEdit edit;
  edit.SetValidator([](std::string_view candidate) -> bool {
    return std::ranges::all_of(
        candidate, [](char ch) -> bool { return ch >= '0' && ch <= '9'; });
  });
  edit.SetText("12");
  edit.SetCaret(1);
  edit.Insert("-");
  Expect(edit.Text() == "12" && edit.Caret() == 1 && !edit.CanUndo(),
         "a rejected insert leaves text, caret and undo untouched");
  edit.Insert("3");
  Expect(edit.Text() == "132" && edit.Caret() == 2 && edit.CanUndo(),
         "an accepted insert edits the middle of the candidate");

  // Валидатор судит кандидата целиком: удаление, ломающее запись, отклонено.
  edit.SetText("1-2");
  Expect(!edit.CanUndo(), "set text clears undo before the rule check");
  edit.SetCaret(2);
  edit.DeleteForward();
  Expect(edit.Text() == "1-2" && !edit.CanUndo(),
         "a deletion that breaks the candidate is rejected without undo");
  edit.DeleteBackward();
  Expect(edit.Text() == "12", "a deletion that fixes the record goes through");

  // Замена выделения идёт тем же путём: принимается только по кандидату.
  edit.SetText("абв");
  edit.SelectAll();
  edit.Insert("-");
  Expect(edit.Text() == "абв" && edit.HasSelection(),
         "a rejected replacement keeps the selection");
  edit.Insert("");
  Expect(edit.Text().empty() && edit.CanUndo(),
         "an empty insertion clears the selection through the rule");

  // Снятый валидатор пропускает всё.
  edit.SetValidator(nullptr);
  edit.Insert("-");
  Expect(edit.Text() == "-", "a null validator accepts any candidate");
}

}  // namespace

auto RunTextEditTests() -> void {
  TestUtf8Boundaries();
  TestUtf8Words();
  TestTyping();
  TestCaretMovement();
  TestSelection();
  TestWordDeletion();
  TestByteLimit();
  TestUndo();
  TestValidator();
}
