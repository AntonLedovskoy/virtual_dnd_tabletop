#include "core/utf8.h"

#include <algorithm>

namespace dnd {
namespace {

auto IsContinuationByte(unsigned char byte) -> bool {
  return (byte & 0xC0U) == 0x80U;
}

}  // namespace

auto PreviousCodePointStart(std::string_view text) -> std::size_t {
  if (text.empty()) {
    return 0;
  }
  std::size_t index = text.size() - 1;
  while (index > 0 &&
         IsContinuationByte(static_cast<unsigned char>(text[index]))) {
    --index;
  }
  return index;
}

auto NextCodePointStart(std::string_view text, std::size_t position)
    -> std::size_t {
  if (position >= text.size()) {
    return text.size();
  }
  std::size_t index = position + 1;
  while (index < text.size() &&
         IsContinuationByte(static_cast<unsigned char>(text[index]))) {
    ++index;
  }
  return index;
}

auto IsCodePointBoundary(std::string_view text, std::size_t position) -> bool {
  if (position == 0 || position >= text.size()) {
    return true;
  }
  return !IsContinuationByte(static_cast<unsigned char>(text[position]));
}

auto CountCodePoints(std::string_view text) -> std::size_t {
  std::size_t count = 0;
  for (const char symbol : text) {
    if (!IsContinuationByte(static_cast<unsigned char>(symbol))) {
      ++count;
    }
  }
  return count;
}

auto Utf8PrefixLength(std::string_view text, std::size_t max_bytes)
    -> std::size_t {
  std::size_t end = 0;
  while (end < text.size()) {
    const std::size_t next = NextCodePointStart(text, end);
    if (next > max_bytes) {
      break;
    }
    end = next;
  }
  return std::min(end, text.size());
}

auto IsWordByte(unsigned char byte) -> bool {
  return (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
         (byte >= 'a' && byte <= 'z') || byte == '_' || byte >= 0x80U;
}

auto PrevWordStart(std::string_view text, std::size_t from) -> std::size_t {
  std::size_t index = std::min(from, text.size());
  while (index > 0 &&
         !IsWordByte(static_cast<unsigned char>(text[index - 1]))) {
    index = PreviousCodePointStart(text.substr(0, index));
  }
  while (index > 0 && IsWordByte(static_cast<unsigned char>(text[index - 1]))) {
    index = PreviousCodePointStart(text.substr(0, index));
  }
  return index;
}

auto NextWordEnd(std::string_view text, std::size_t from) -> std::size_t {
  std::size_t index = std::min(from, text.size());
  while (index < text.size() &&
         !IsWordByte(static_cast<unsigned char>(text[index]))) {
    index = NextCodePointStart(text, index);
  }
  while (index < text.size() &&
         IsWordByte(static_cast<unsigned char>(text[index]))) {
    index = NextCodePointStart(text, index);
  }
  return index;
}

auto TruncateUtf8(std::string& text, std::size_t max_bytes) -> void {
  if (text.size() <= max_bytes) {
    return;
  }
  std::size_t end = max_bytes;
  while (end > 0 && IsContinuationByte(static_cast<unsigned char>(text[end]))) {
    --end;
  }
  text.resize(end);
}

auto AppendUtf8(std::string& text, std::string_view suffix,
                std::size_t max_bytes) -> void {
  text.append(suffix);
  TruncateUtf8(text, max_bytes);
}

auto EraseLastCodePoint(std::string& text) -> void {
  if (!text.empty()) {
    text.resize(PreviousCodePointStart(text));
  }
}

}  // namespace dnd
