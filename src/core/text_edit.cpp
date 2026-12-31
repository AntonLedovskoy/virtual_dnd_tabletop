#include "core/text_edit.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "core/utf8.h"

namespace dnd {
namespace {

// Начало слова, в котором стоит position: откат назад по байтам слова.
// PrevWordStart для этого не годится — он сначала перешагивает разделители.
auto WordStartAt(std::string_view text, std::size_t position) -> std::size_t {
  std::size_t index = position;
  while (index > 0 && IsWordByte(static_cast<unsigned char>(text[index - 1]))) {
    index = PreviousCodePointStart(text.substr(0, index));
  }
  return index;
}

// Конец слова, в котором стоит position.
auto WordEndAt(std::string_view text, std::size_t position) -> std::size_t {
  std::size_t index = position;
  while (index < text.size() &&
         IsWordByte(static_cast<unsigned char>(text[index]))) {
    index = NextCodePointStart(text, index);
  }
  return index;
}

}  // namespace

TextEdit::TextEdit(std::size_t max_bytes) : max_bytes_(max_bytes) {}

auto TextEdit::Text() const -> const std::string& { return text_; }

auto TextEdit::Size() const -> std::size_t { return text_.size(); }

auto TextEdit::Caret() const -> std::size_t { return caret_; }

auto TextEdit::Anchor() const -> std::size_t { return anchor_; }

auto TextEdit::MaxBytes() const -> std::size_t { return max_bytes_; }

auto TextEdit::HasSelection() const -> bool { return caret_ != anchor_; }

auto TextEdit::SelectionStart() const -> std::size_t {
  return std::min(caret_, anchor_);
}

auto TextEdit::SelectionEnd() const -> std::size_t {
  return std::max(caret_, anchor_);
}

auto TextEdit::SelectedText() const -> std::string {
  const std::size_t start = SelectionStart();
  return text_.substr(start, SelectionEnd() - start);
}

auto TextEdit::SnapToBoundary(std::size_t position) const -> std::size_t {
  std::size_t place = std::min(position, text_.size());
  while (place > 0 && !IsCodePointBoundary(text_, place)) {
    --place;
  }
  return place;
}

auto TextEdit::RoomFor(std::size_t selection_size) const -> std::size_t {
  if (max_bytes_ == kUnlimitedTextBytes) {
    return std::numeric_limits<std::size_t>::max();
  }
  const std::size_t used = text_.size() - selection_size;
  return max_bytes_ > used ? max_bytes_ - used : 0;
}

auto TextEdit::SetValidator(Validator validator) -> void {
  validator_ = std::move(validator);
}

auto TextEdit::Accepts(const std::string& candidate) const -> bool {
  return !validator_ || validator_(candidate);
}

auto TextEdit::SetText(std::string_view text) -> void {
  text_ = std::string(text);
  if (max_bytes_ != kUnlimitedTextBytes) {
    TruncateUtf8(text_, max_bytes_);
  }
  caret_ = text_.size();
  anchor_ = caret_;
  // Программная замена (открытие поля, история чата) начинает правку с нуля.
  undo_.clear();
}

auto TextEdit::RecordUndo() -> void {
  if (undo_.size() >= kTextEditUndoDepth) {
    undo_.erase(undo_.begin());
  }
  undo_.push_back(Snapshot{.text = text_, .caret = caret_, .anchor = anchor_});
}

auto TextEdit::CanUndo() const -> bool { return !undo_.empty(); }

auto TextEdit::ClearUndo() -> void { undo_.clear(); }

auto TextEdit::Undo() -> bool {
  if (undo_.empty()) {
    return false;
  }
  Snapshot snapshot = std::move(undo_.back());
  undo_.pop_back();
  text_ = std::move(snapshot.text);
  caret_ = snapshot.caret;
  anchor_ = snapshot.anchor;
  return true;
}

auto TextEdit::SetCaret(std::size_t position) -> void {
  PlaceCaret(position, false);
}

auto TextEdit::PlaceCaret(std::size_t position, bool extend) -> void {
  caret_ = SnapToBoundary(position);
  if (!extend) {
    anchor_ = caret_;
  }
}

auto TextEdit::MoveCaret(CaretMove move, bool extend) -> void {
  const bool collapsed = !HasSelection() || extend;
  switch (move) {
    case CaretMove::kCharLeft:
      caret_ = collapsed ? PreviousCodePointStart(
                               std::string_view(text_).substr(0, caret_))
                         : SelectionStart();
      break;
    case CaretMove::kCharRight:
      caret_ = collapsed ? NextCodePointStart(text_, caret_) : SelectionEnd();
      break;
    case CaretMove::kWordLeft:
      caret_ = collapsed ? PrevWordStart(text_, caret_) : SelectionStart();
      break;
    case CaretMove::kWordRight:
      caret_ = collapsed ? NextWordEnd(text_, caret_) : SelectionEnd();
      break;
    case CaretMove::kHome:
      caret_ = 0;
      break;
    case CaretMove::kEnd:
      caret_ = text_.size();
      break;
  }
  if (!extend) {
    anchor_ = caret_;
  }
}

auto TextEdit::SelectAll() -> void {
  anchor_ = 0;
  caret_ = text_.size();
}

auto TextEdit::SelectWordAt(std::size_t position) -> void {
  const std::size_t place = SnapToBoundary(position);
  const bool in_word = place < text_.size() &&
                       IsWordByte(static_cast<unsigned char>(text_[place]));
  if (in_word) {
    anchor_ = WordStartAt(text_, place);
    caret_ = WordEndAt(text_, place);
    return;
  }
  // Разделитель или конец строки: выделяем ровно один символ, иначе
  // выделение было бы пустым и двойной клик ничего бы не делал.
  anchor_ = place;
  caret_ = NextCodePointStart(text_, place);
}

auto TextEdit::Collapse() -> void { anchor_ = caret_; }

auto TextEdit::DeleteRange(std::size_t begin, std::size_t end) -> void {
  if (begin >= end) {
    return;
  }
  std::string candidate = text_;
  candidate.erase(begin, end - begin);
  if (!Accepts(candidate)) {
    return;
  }
  RecordUndo();
  text_ = std::move(candidate);
  caret_ = begin;
  anchor_ = begin;
}

auto TextEdit::Insert(std::string_view text) -> void {
  const std::size_t start = SelectionStart();
  const std::size_t end = SelectionEnd();
  const std::size_t room = RoomFor(end - start);
  const std::size_t take = Utf8PrefixLength(text, room);
  if (take == 0 && start == end) {
    return;
  }
  std::string candidate = text_;
  candidate.replace(start, end - start, text.substr(0, take));
  if (!Accepts(candidate)) {
    return;
  }
  RecordUndo();
  text_ = std::move(candidate);
  caret_ = start + take;
  anchor_ = caret_;
}

auto TextEdit::DeleteBackward() -> void {
  if (HasSelection()) {
    DeleteRange(SelectionStart(), SelectionEnd());
    return;
  }
  if (caret_ == 0) {
    return;
  }
  DeleteRange(PreviousCodePointStart(std::string_view(text_).substr(0, caret_)),
              caret_);
}

auto TextEdit::DeleteForward() -> void {
  if (HasSelection()) {
    DeleteRange(SelectionStart(), SelectionEnd());
    return;
  }
  const std::size_t next = NextCodePointStart(text_, caret_);
  if (next == caret_) {
    return;
  }
  DeleteRange(caret_, next);
}

auto TextEdit::DeleteWordBackward() -> void {
  if (HasSelection()) {
    DeleteRange(SelectionStart(), SelectionEnd());
    return;
  }
  const std::size_t start = PrevWordStart(text_, caret_);
  if (start == caret_) {
    return;
  }
  DeleteRange(start, caret_);
}

auto TextEdit::DeleteWordForward() -> void {
  if (HasSelection()) {
    DeleteRange(SelectionStart(), SelectionEnd());
    return;
  }
  const std::size_t end = NextWordEnd(text_, caret_);
  if (end == caret_) {
    return;
  }
  DeleteRange(caret_, end);
}

}  // namespace dnd
