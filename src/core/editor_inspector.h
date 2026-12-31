#pragma once

#include <cstddef>
#include <cstdint>

#include "core/grid_map.h"

namespace dnd {

// Поля инспектора клетки в редакторе: Tab/↑↓ выбирают, ←→ меняют.
enum class InspectorField : std::uint8_t {
  kWater = 0,
  kCurrentDir = 1,
  kCurrentStrength = 2,
  kHazard = 3,
  kRoad = 4,
  kClimb = 5,
  kSlippery = 6,
  kCoverSide = 7,
  kCoverLevel = 8,
  kLight = 9,
  kObscurement = 10,
  kCount = 11,
};
inline constexpr InspectorField kInspectorFields = InspectorField::kCount;

// Соседнее поле инспектора по кругу: delta — шаг вперёд (+1) или назад (-1).
[[nodiscard]] auto StepInspectorField(int field, int delta) -> int;

// Шаг значения поля инспектора (←→): вода, течение, опасность, флаги,
// скользкость, покрытие, свет и затемнение. cover_side и cover_level —
// выбор стороны и уровня покрытия, которые применяются при Enter.
auto StepInspectorValue(CellProps& props, InspectorField field, int step,
                        int& cover_side, CoverLevel& cover_level,
                        std::size_t hazard_count) -> void;

// Записывает выбранное покрытие в маску сторон клетки.
auto ApplyInspectorCover(CellProps& props, int cover_side,
                         CoverLevel cover_level) -> void;

}  // namespace dnd
