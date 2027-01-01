#version 450

// Скруглённый прямоугольник одним фрагментным шейдером: расстояние до контура
// считается на пикселе, поэтому сглаживание не зависит от размера виджета и
// переживает логический масштаб интерфейса.
//
// Обвязка повторяет договорённости SDL_GPURenderState (SDL 3.4):
//   set 2 binding 0 — фрагментная текстура, которую SDL биндит при рисовании
//                     (здесь белый 1x1 пиксель, фигура целиком в alpha);
//   set 3 binding 0 — фрагментные юниформы, которые шлёт
//                     SDL_SetGPURenderStateFragmentUniforms;
//   location 1 — текстурные координаты (совпадает с out-переменной вершинного
//                     шейдера SDL; location 0 там цвет вершины, он нам не
//                     нужен — цвет фигуры приходит юниформами).

layout(location = 1) in vec2 v_uv;

layout(set = 2, binding = 0) uniform sampler2D u_texture;

// std140: три vec4 по 16 байт — раскладка обязана совпадать с ShapeUniforms
// в src/render/shape_shader.cpp.
layout(set = 3, binding = 0) uniform ShapeUniforms {
  // x, y — размер нарисованного квада в логических пикселях,
  // z — режим фигуры, w — поле до края фигуры (размах тени).
  vec4 size_mode;
  // x — радиус, y — толщина рамки, z, w — запас под будущие параметры.
  vec4 shape;
  // Цвет фигуры в RGBA, компоненты 0..1.
  vec4 color;
} u;

layout(location = 0) out vec4 o_color;

const float kModeBorder = 1.0;
const float kModeShadow = 2.0;
// Круги (11.14): та же тройка вид фигур, но расстояние считается до центра
// квада, поэтому круг не режется полем квада и не зависит от 9-grid.
const float kModeCircle = 3.0;
const float kModeCircleRing = 4.0;
const float kModeCircleShadow = 5.0;

// Знаковое расстояние до скруглённого прямоугольника: < 0 внутри.
float SdRoundBox(vec2 p, vec2 half_size, float radius) {
  vec2 q = abs(p) - half_size + vec2(radius);
  return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
}

// Знаковое расстояние до круга радиуса radius: < 0 внутри.
float SdCircle(vec2 p, float radius) {
  return length(p) - radius;
}

void main() {
  vec2 size = u.size_mode.xy;
  float mode = u.size_mode.z;
  float inset = u.size_mode.w;
  float radius = u.shape.x;
  float border = u.shape.y;

  // Локальные координаты пикселя внутри квада: uv идёт 0..1 по обеим осям.
  vec2 p = (v_uv - vec2(0.5)) * size;
  bool circle = mode > 2.5;
  float distance = circle
      ? SdCircle(p, radius)
      : SdRoundBox(p, (size * 0.5) - inset, radius);
  // Ширина сглаживания — производная расстояния: ровно один логический
  // пиксель на любом размере и любом масштабе.
  float feather = max(fwidth(distance), 0.0001);

  bool fill = mode < 0.5 || (mode > 2.5 && mode < 3.5);
  bool ring = (mode > 0.5 && mode < 1.5) || (mode > 3.5 && mode < 4.5);
  float coverage;
  if (fill) {
    coverage = clamp(0.5 - (distance / feather), 0.0, 1.0);
  } else if (ring) {
    // Кольцо постоянной толщины вокруг того же контура.
    float ring_d = abs(distance + (border * 0.5)) - (border * 0.5);
    float ring_feather = max(fwidth(ring_d), 0.0001);
    coverage = clamp(0.5 - (ring_d / ring_feather), 0.0, 1.0);
  } else {
    // Тень: плавный спад наружу на размах поля, квадрат даёт мягкий край.
    float spread = max(inset, 0.0001);
    float falloff = clamp(1.0 - (distance / spread), 0.0, 1.0);
    coverage = falloff * falloff;
  }

  vec4 texel = texture(u_texture, v_uv);
  o_color = vec4(u.color.rgb * texel.rgb, u.color.a * texel.a * coverage);
}
