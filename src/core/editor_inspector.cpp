#include "core/editor_inspector.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ranges>

#include "core/light.h"

namespace dnd {

auto StepInspectorField(int field, int delta) -> int {
  const int count = static_cast<int>(kInspectorFields);
  return (field + delta + count) % count;
}

auto StepInspectorValue(CellProps& props, InspectorField field, int step,
                        int& cover_side, CoverLevel& cover_level,
                        std::size_t hazard_count) -> void {
  switch (field) {
    case InspectorField::kWater:
      props.water = static_cast<WaterDepth>(
          (static_cast<int>(props.water) + step + 3) % 3);
      break;
    case InspectorField::kCurrentDir:
      props.current_dir = static_cast<std::uint8_t>(
          (static_cast<int>(props.current_dir) + step + 9) % 9);
      if (props.current_dir == 0) {
        props.current_strength = 0;
      } else if (props.current_strength == 0) {
        props.current_strength = 1;
      }
      break;
    case InspectorField::kCurrentStrength:
      props.current_strength = static_cast<std::uint8_t>(
          (static_cast<int>(props.current_strength) + step + 4) % 4);
      break;
    case InspectorField::kHazard: {
      const int count = std::max<int>(1, static_cast<int>(hazard_count));
      props.hazard = static_cast<std::uint8_t>(
          (static_cast<int>(props.hazard) + step + count) % count);
      break;
    }
    case InspectorField::kRoad:
      props.flags ^= kCellRoad;
      break;
    case InspectorField::kClimb:
      props.flags ^= kCellClimbable;
      break;
    case InspectorField::kSlippery:
      if (step > 0) {
        if (props.slippery_dc == 0) {
          props.slippery_dc = 10;
        } else if (props.slippery_dc < 20) {
          props.slippery_dc += 5;
        } else {
          props.slippery_dc = 0;
        }
      } else if (props.slippery_dc == 0) {
        props.slippery_dc = 20;
      } else if (props.slippery_dc > 10) {
        props.slippery_dc -= 5;
      } else {
        props.slippery_dc = props.slippery_dc == 10 ? 0 : 10;
      }
      break;
    case InspectorField::kCoverSide:
      cover_side = (cover_side + step + kCoverSides) % kCoverSides;
      cover_level = CoverOnSide(props.cover_sides, cover_side);
      break;
    case InspectorField::kCoverLevel: {
      const int level = (static_cast<int>(cover_level) + step + 4) % 4;
      cover_level = static_cast<CoverLevel>(level);
      break;
    }
    case InspectorField::kLight: {
      // Сцена → яркий → тусклый → тёмный.
      constexpr std::array<std::uint8_t, 4> values{
          kAmbientLight,
          static_cast<std::uint8_t>(LightLevel::kBright),
          static_cast<std::uint8_t>(LightLevel::kDim),
          static_cast<std::uint8_t>(LightLevel::kDark),
      };
      const auto* const found = std::ranges::find(values, props.light);
      const int index =
          found == values.end() ? 0 : static_cast<int>(found - values.begin());
      props.light = values[static_cast<std::size_t>((index + step + 4) % 4)];
      break;
    }
    case InspectorField::kObscurement:
      props.obscurement = static_cast<Obscurement>(
          (static_cast<int>(props.obscurement) + step + 3) % 3);
      break;
    case InspectorField::kCount:
      break;
  }
}

auto ApplyInspectorCover(CellProps& props, int cover_side,
                         CoverLevel cover_level) -> void {
  SetCoverOnSide(props.cover_sides, cover_side, cover_level);
}

}  // namespace dnd
