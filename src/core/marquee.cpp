#include "core/marquee.h"

#include <cmath>

namespace dnd {

auto MarqueeShift(float overflow, double elapsed) -> float {
  if (overflow <= 0.0F || elapsed <= kMarqueePause) {
    return 0.0F;
  }
  const double travel =
      static_cast<double>(overflow) / static_cast<double>(kMarqueeSpeed);
  if (travel <= 0.0) {
    return 0.0F;
  }
  const double cycle = 2.0 * (kMarqueePause + travel);
  double t = std::fmod(elapsed, cycle);
  if (t < kMarqueePause) {
    return 0.0F;
  }
  t -= kMarqueePause;
  if (t < travel) {
    return overflow * static_cast<float>(t / travel);
  }
  t -= travel;
  if (t < kMarqueePause) {
    return overflow;
  }
  t -= kMarqueePause;
  if (t < travel) {
    return overflow * static_cast<float>(1.0 - t / travel);
  }
  return 0.0F;
}

}  // namespace dnd
