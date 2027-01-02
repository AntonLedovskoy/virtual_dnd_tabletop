#pragma once

namespace dnd {

// Бегущая строка для текста, который не влезает в отведённую ширину: вместо
// многоточия строка сдвигается влево-вправо, пока на неё наведена мышь.
// Скорость в пикселях в секунду и пауза в крайних точках общие для всего
// интерфейса.
inline constexpr float kMarqueeSpeed = 40.0F;
inline constexpr double kMarqueePause = 1.0;

// Сдвиг текста влево на px при переполнении overflow и времени наведения
// elapsed в секундах: пауза в начале, ход до конца, пауза, возврат и снова
// пауза. 0 — строка стоит (переполнения нет или идёт пауза).
[[nodiscard]] auto MarqueeShift(float overflow, double elapsed) -> float;

}  // namespace dnd
