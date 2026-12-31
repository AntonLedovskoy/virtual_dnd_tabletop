#include "core/focus_order.h"

namespace dnd {

auto FocusIndexValid(int index, int count) -> bool {
  return index >= 0 && index < count;
}

auto NextFocusIndex(int current, int count, FocusDirection direction) -> int {
  if (count <= 0) {
    return kNoFocus;
  }
  if (!FocusIndexValid(current, count)) {
    // Из «нет фокуса» идём к краю, с которого начинается обход.
    return direction == FocusDirection::kForward ? 0 : count - 1;
  }
  const int step = direction == FocusDirection::kForward ? 1 : -1;
  const int next = (current + step + count) % count;
  return next;
}

}  // namespace dnd
