#include "core/token_bar.h"
#include "test_support.h"

namespace {

auto MakeToken(int hp, int max_hp, int temp_hp = 0) -> dnd::Token {
  dnd::Token token;
  token.hp = hp;
  token.max_hp = max_hp;
  token.temp_hp = temp_hp;
  return token;
}

auto TestHpBarRatios() -> void {
  // Токен без максимума HP полоски не имеет вовсе.
  const dnd::HpBarState none = dnd::ComputeHpBar(MakeToken(0, 0));
  Expect(!none.visible, "max_hp 0 hides the bar");
  Expect(none.ratio == 0.0F && none.temp_ratio == 0.0F,
         "a hidden bar has no fill");
  Expect(!none.bloodied, "a hidden bar has no bloodied mark");

  const dnd::HpBarState zero = dnd::ComputeHpBar(MakeToken(0, 20));
  Expect(zero.visible, "0 HP still shows the bar");
  Expect(zero.ratio == 0.0F, "0 HP fills nothing");
  Expect(zero.color == dnd::HpBarColor::kCritical, "0 HP is critical");
  Expect(!zero.bloodied, "0 HP is not bloodied (it is down)");

  const dnd::HpBarState full = dnd::ComputeHpBar(MakeToken(20, 20));
  Expect(full.visible && full.ratio == 1.0F, "full HP fills the bar");
  Expect(full.color == dnd::HpBarColor::kHealthy, "full HP is healthy");
  Expect(!full.bloodied, "full HP is not bloodied");

  const dnd::HpBarState half = dnd::ComputeHpBar(MakeToken(10, 20));
  Expect(half.ratio == 0.5F, "half HP fills half the bar");
  Expect(half.color == dnd::HpBarColor::kWounded, "half HP is wounded");
  Expect(half.bloodied, "half HP is bloodied");

  const dnd::HpBarState quarter = dnd::ComputeHpBar(MakeToken(5, 20));
  Expect(quarter.ratio == 0.25F, "a quarter HP fills a quarter");
  Expect(quarter.color == dnd::HpBarColor::kCritical,
         "a quarter HP is critical");
  Expect(quarter.bloodied, "a quarter HP is bloodied");

  // HP выше максимума зажимается: полоска не выходит за правый край.
  const dnd::HpBarState over = dnd::ComputeHpBar(MakeToken(35, 20));
  Expect(over.ratio == 1.0F, "hp above max_hp clamps to full");
  Expect(over.color == dnd::HpBarColor::kHealthy, "clamped HP is healthy");

  // Отрицательные HP тоже зажимаются.
  const dnd::HpBarState negative = dnd::ComputeHpBar(MakeToken(-7, 20));
  Expect(negative.ratio == 0.0F, "negative hp clamps to zero");
  Expect(negative.color == dnd::HpBarColor::kCritical,
         "negative hp is critical");
}

auto TestHpBarColors() -> void {
  // Пороги: строго больше половины — здоров, до четверти включительно —
  // критический.
  Expect(
      dnd::ComputeHpBar(MakeToken(51, 100)).color == dnd::HpBarColor::kHealthy,
      "51% is healthy");
  Expect(
      dnd::ComputeHpBar(MakeToken(50, 100)).color == dnd::HpBarColor::kWounded,
      "50% is wounded");
  Expect(
      dnd::ComputeHpBar(MakeToken(26, 100)).color == dnd::HpBarColor::kWounded,
      "26% is wounded");
  Expect(
      dnd::ComputeHpBar(MakeToken(25, 100)).color == dnd::HpBarColor::kCritical,
      "25% is critical");
  Expect(
      dnd::ComputeHpBar(MakeToken(1, 100)).color == dnd::HpBarColor::kCritical,
      "1% is critical");
}

auto TestHpBarTempHp() -> void {
  // Без временных HP сегмента нет.
  Expect(dnd::ComputeHpBar(MakeToken(10, 20, 0)).temp_ratio == 0.0F,
         "no temp HP means no temp segment");

  // Временные HP занимают остаток полоски справа от текущих.
  const dnd::HpBarState half_temp = dnd::ComputeHpBar(MakeToken(10, 20, 5));
  Expect(half_temp.ratio == 0.5F, "temp HP do not change the current fill");
  Expect(half_temp.temp_ratio == 0.25F,
         "temp HP add a segment next to the fill");

  // Временные HP больше максимума упираются в правый край полоски.
  const dnd::HpBarState big_temp = dnd::ComputeHpBar(MakeToken(0, 20, 100));
  Expect(big_temp.ratio == 0.0F, "0 HP with temp HP fills nothing current");
  Expect(big_temp.temp_ratio == 1.0F, "temp HP above max_hp clamp to the bar");

  // На полном HP места под сегмент не остаётся.
  Expect(dnd::ComputeHpBar(MakeToken(20, 20, 7)).temp_ratio == 0.0F,
         "full HP leaves no room for temp HP");

  // Отрицательные временные HP не рисуются.
  Expect(dnd::ComputeHpBar(MakeToken(10, 20, -3)).temp_ratio == 0.0F,
         "negative temp HP add no segment");
}

auto TestHpBarAlignment() -> void {
  Expect(dnd::kHpWoundedThreshold == 0.5F, "the wounded threshold is half");
  Expect(dnd::kHpCriticalThreshold == 0.25F,
         "the critical threshold is a quarter");
}

}  // namespace

auto RunTokenBarTests() -> void {
  TestHpBarRatios();
  TestHpBarColors();
  TestHpBarTempHp();
  TestHpBarAlignment();
}
