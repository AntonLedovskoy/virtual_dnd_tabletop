#include "core/ui_scale.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dnd {

auto UiScaleFits(float requested, int width, int height) -> bool {
  return static_cast<float>(width) >= kMenuMinWidthLogical * requested &&
         static_cast<float>(height) >= kMenuMinHeightLogical * requested;
}

auto EffectiveUiScale(float requested, int width, int height) -> float {
  return UiScaleFits(requested, width, height) ? requested : 1.0F;
}

auto StepUiScaleIndex(int index, int steps) -> int {
  const int count = static_cast<int>(kUiScales.size());
  return std::clamp(index + steps, 0, count - 1);
}

auto UiScalePercent(int index) -> int {
  return static_cast<int>(kUiScales[static_cast<std::size_t>(index)] * 100.0F);
}

auto UiScaleWindowMinimum(float requested) -> std::pair<int, int> {
  const int min_width = std::max(
      1, static_cast<int>(std::ceil(kMenuMinWidthLogical * requested)));
  const int min_height = std::max(
      1, static_cast<int>(std::ceil(kMenuMinHeightLogical * requested)));
  return {min_width, min_height};
}

auto UiScaleLogicalSize(int width, int height, float scale)
    -> std::pair<int, int> {
  const int logical_width =
      std::max(1, static_cast<int>(static_cast<float>(width) / scale));
  const int logical_height =
      std::max(1, static_cast<int>(static_cast<float>(height) / scale));
  return {logical_width, logical_height};
}

}  // namespace dnd
