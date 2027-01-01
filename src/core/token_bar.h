#pragma once

#include <cstdint>

#include "core/token.h"

namespace dnd {

// Цвет доли здоровья: зелёный, жёлтый от половины, красный от четверти.
enum class HpBarColor : std::uint8_t {
  kHealthy = 0,
  kWounded = 1,
  kCritical = 2,
};

// Границы цвета и отметки «окровавлен» — доли максимума HP.
inline constexpr float kHpWoundedThreshold = 0.5F;

inline constexpr float kHpCriticalThreshold = 0.25F;

// Полоска здоровья под токеном: доля текущих HP, сегмент временных HP и
// цвет по порогам. Правила живут в ядре, а не в отрисовке, поэтому их
// проверяют core_tests.
struct HpBarState {
  // Полоски нет только при max_hp == 0 (токен без хитов).
  bool visible = false;
  // hp / max_hp, зажато в 0..1.
  float ratio = 0.0F;
  // Временные HP сегментом справа от текущих: остаток полоски, не больше
  // max_hp − hp, так что сегмент никогда не выходит за правый край.
  float temp_ratio = 0.0F;
  HpBarColor color = HpBarColor::kHealthy;
  // Отметка «окровавлен» на середине полоски: токен в сознании и не выше
  // половины максимума (IsBloodied).
  bool bloodied = false;
};

[[nodiscard]] auto ComputeHpBar(const Token& token) -> HpBarState;

}  // namespace dnd
