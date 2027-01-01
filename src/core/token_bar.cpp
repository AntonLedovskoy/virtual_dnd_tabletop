#include "core/token_bar.h"

#include <algorithm>

#include "core/hit_points.h"

namespace dnd {

auto ComputeHpBar(const Token& token) -> HpBarState {
  HpBarState state;
  if (token.max_hp <= 0) {
    return state;
  }
  state.visible = true;
  // Отрицательные HP и HP выше максимума зажимаются: полоска не выходит
  // за свои края.
  const int hp = std::clamp(token.hp, 0, token.max_hp);
  const auto max_hp = static_cast<float>(token.max_hp);
  state.ratio = static_cast<float>(hp) / max_hp;

  const int temp = std::max(0, token.temp_hp);
  const int room = token.max_hp - hp;
  state.temp_ratio = static_cast<float>(std::min(temp, room)) / max_hp;

  // Пороги считаются в целых долях, чтобы половина и четверть не зависели
  // от округления float.
  if (hp * 4 <= token.max_hp) {
    state.color = HpBarColor::kCritical;
  } else if (hp * 2 <= token.max_hp) {
    state.color = HpBarColor::kWounded;
  }
  state.bloodied = IsBloodied(token);
  return state;
}

}  // namespace dnd
