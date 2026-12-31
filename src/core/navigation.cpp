#include "core/navigation.h"

#include <algorithm>
#include <cstdint>

namespace dnd {
namespace {

auto ClampIndex(std::size_t current, std::size_t count) -> std::size_t {
  if (count == 0) {
    return 0;
  }
  return current < count ? current : count - 1;
}

}  // namespace

auto WrapIndex(std::size_t current, int delta, std::size_t count)
    -> std::size_t {
  if (count == 0) {
    return 0;
  }
  const auto size = static_cast<std::int64_t>(count);
  std::int64_t next = (static_cast<std::int64_t>(current) + delta) % size;
  if (next < 0) {
    next += size;
  }
  return static_cast<std::size_t>(next);
}

auto StepIndex(std::size_t current, int delta, std::size_t count)
    -> std::size_t {
  if (count == 0) {
    return 0;
  }
  const std::size_t index = ClampIndex(current, count);
  if (delta < 0) {
    return index > 0 ? index - 1 : 0;
  }
  if (delta > 0) {
    return index + 1 < count ? index + 1 : count - 1;
  }
  return index;
}

auto IndexAfterDelete(std::size_t removed, std::size_t remaining)
    -> std::size_t {
  if (remaining == 0) {
    return 0;
  }
  const std::size_t previous = removed == 0 ? 0 : removed - 1;
  return previous < remaining ? previous : remaining - 1;
}

auto IndexForDigit(int digit, std::size_t count) -> std::optional<std::size_t> {
  if (digit < 1 || digit > 9) {
    return std::nullopt;
  }
  const auto index = static_cast<std::size_t>(digit - 1);
  if (index >= count) {
    return std::nullopt;
  }
  return index;
}

auto ScrollWindow(std::size_t first, int delta, std::size_t count,
                  std::size_t visible) -> std::size_t {
  if (visible == 0 || count <= visible) {
    return 0;
  }
  const auto last_first = static_cast<std::int64_t>(count - visible);
  std::int64_t target = static_cast<std::int64_t>(first) + delta;
  target = std::max<std::int64_t>(0, target);
  target = std::min(target, last_first);
  return static_cast<std::size_t>(target);
}

auto FollowRow(std::size_t row, std::size_t first, std::size_t count,
               std::size_t visible) -> std::size_t {
  if (visible == 0 || count <= visible) {
    return 0;
  }
  if (row < first) {
    return std::min(row, count - visible);
  }
  if (row >= first + visible) {
    return std::min(row + 1 - visible, count - visible);
  }
  return std::min(first, count - visible);
}

auto CenterWindow(std::size_t row, std::size_t count, std::size_t visible)
    -> std::size_t {
  if (visible == 0 || count <= visible) {
    return 0;
  }
  const std::size_t first = row > visible / 2 ? row - (visible / 2) : 0;
  return std::min(first, count - visible);
}

auto FollowWindow(std::size_t row, std::size_t count, std::size_t visible)
    -> std::size_t {
  if (visible == 0 || count <= visible) {
    return 0;
  }
  const std::size_t first = row >= visible ? row - visible + 1 : 0;
  return std::min(first, count - visible);
}

auto ClampRowToWindow(std::size_t row, std::size_t first, std::size_t count,
                      std::size_t visible) -> std::size_t {
  if (count == 0 || visible == 0) {
    return 0;
  }
  const std::size_t last_first = count > visible ? count - visible : 0;
  const std::size_t start = std::min(first, last_first);
  if (row < start) {
    return start;
  }
  if (row >= start + visible) {
    return std::min(start + visible - 1, count - 1);
  }
  return row;
}

}  // namespace dnd
