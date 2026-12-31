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

// Знаковое расстояние до скруглённого прямоугольника: < 0 внутри.
float SdRoundBox(vec2 p, vec2 half_size, float radius) {
  vec2 q = abs(p) - half_size + vec2(radius);
  return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
}

void main() {
  vec2 size = u.size_mode.xy;
  float mode = u.size_mode.z;
  float inset = u.size_mode.w;
  float radius = u.shape.x;
  float border = u.shape.y;

  // Локальные координаты пикселя внутри квада: uv идёт 0..1 по обеим осям.
  vec2 p = (v_uv - vec2(0.5)) * size;
  float distance = SdRoundBox(p, (size * 0.5) - inset, radius);
  // Ширина сглаживания — производная расстояния: ровно один логический
  // пиксель на любом размере и любом масштабе.
  float feather = max(fwidth(distance), 0.0001);

  float coverage;
  if (mode < 0.5) {
    coverage = clamp(0.5 - (distance / feather), 0.0, 1.0);
  } else if (mode < 1.5) {
    // Кольцо постоянной толщины вокруг того же контура.
    float ring = abs(distance + (border * 0.5)) - (border * 0.5);
    float ring_feather = max(fwidth(ring), 0.0001);
    coverage = clamp(0.5 - (ring / ring_feather), 0.0, 1.0);
  } else {
    // Тень: плавный спад наружу на размах поля, квадрат даёт мягкий край.
    float spread = max(inset, 0.0001);
    float falloff = clamp(1.0 - (distance / spread), 0.0, 1.0);
    coverage = falloff * falloff;
  }

  vec4 texel = texture(u_texture, v_uv);
  o_color = vec4(u.color.rgb * texel.rgb, u.color.a * texel.a * coverage);
}
