#include "core/number_input.h"

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>

namespace dnd {

auto ParseSignedNumber(std::string_view text, int& value) -> bool {
  if (text.empty()) {
    return false;
  }
  int parsed = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return false;
  }
  value = parsed;
  return true;
}

auto AppendBoundedNumber(std::string& buffer, std::string_view text,
                         int minimum, int maximum, bool allow_negative)
    -> void {
  for (const char symbol : text) {
    const bool digit = symbol >= '0' && symbol <= '9';
    const bool sign = allow_negative && symbol == '-' && buffer.empty();
    if (!digit && !sign) {
      continue;
    }
    std::string candidate = buffer;
    candidate.push_back(symbol);
    if (candidate == "-") {
      buffer = std::move(candidate);
      continue;
    }
    int value = 0;
    if (ParseSignedNumber(candidate, value) && value >= minimum &&
        value <= maximum) {
      buffer = std::move(candidate);
    }
  }
}

auto AcceptBoundedNumber(std::string_view candidate, int minimum, int maximum,
                         bool allow_negative) -> bool {
  if (candidate.empty()) {
    return true;
  }
  if (candidate == "-") {
    return allow_negative;
  }
  if (!allow_negative && candidate.front() == '-') {
    return false;
  }
  int value = 0;
  return ParseSignedNumber(candidate, value) && value >= minimum &&
         value <= maximum;
}

}  // namespace dnd
