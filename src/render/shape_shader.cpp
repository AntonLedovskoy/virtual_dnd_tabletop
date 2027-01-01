#include "render/shape_shader.h"

#include <array>
#include <cstdint>

// Собранный шейдер: генерируется на этапе сборки (tools/embed_binary.cmake),
// исходник — src/render/shaders/rounded_rect.frag. Если glslangValidator не
// нашёлся, заголовок содержит DND_HAVE_SHAPE_SHADER 0 и шейдерного пути нет.
#include "shape_shader_spirv.h"

namespace dnd {
namespace {

#if DND_HAVE_SHAPE_SHADER

// Раскладка std140 обязана совпадать с блоком ShapeUniforms в шейдере: три
// vec4 по 16 байт, поэтому каждый член — четыре float.
struct ShapeUniforms {
  // x, y — размер квада, z — режим, w — поле до края фигуры.
  std::array<float, 4> size_mode;
  // x — радиус, y — толщина рамки, z, w — запас.
  std::array<float, 4> shape;
  std::array<float, 4> color;
};

SDL_Renderer* g_renderer = nullptr;
SDL_GPUDevice* g_device = nullptr;
SDL_GPUShader* g_shader = nullptr;
SDL_GPURenderState* g_state = nullptr;
// Белый 1×1 пиксель: SDL при рисовании с кастомным состоянием всегда биндит
// текстуру на set 2, а фигура целиком строится в alpha.
SDL_Texture* g_white = nullptr;

auto CreateWhiteTexture(SDL_Renderer* renderer) -> SDL_Texture* {
  SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                           SDL_TEXTUREACCESS_STATIC, 1, 1);
  if (texture == nullptr) {
    return nullptr;
  }
  const std::uint32_t pixel = 0xffffffffU;
  if (!SDL_UpdateTexture(texture, nullptr, &pixel, sizeof(pixel))) {
    SDL_DestroyTexture(texture);
    return nullptr;
  }
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
  return texture;
}

#endif

}  // namespace

auto ShapeShaderReady() -> bool {
#if DND_HAVE_SHAPE_SHADER
  return g_state != nullptr;
#else
  return false;
#endif
}

auto InitShapeShader(SDL_Renderer* renderer) -> bool {
#if !DND_HAVE_SHAPE_SHADER
  (void)renderer;
  SDL_Log("SDF shader: not built (glslangValidator missing at configure time)");
  return false;
#else
  if (renderer == nullptr) {
    return false;
  }
  if (g_state != nullptr && g_renderer == renderer) {
    return true;
  }
  ReleaseShapeShader();
  // Кастомный шейдер живёт только на GPU-бэкенде: у d3d11/opengl рендерера
  // устройства SDL_GPU нет, и SDL_CreateGPURenderState вернёт ошибку.
  void* device =
      SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
                             SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr);
  if (device == nullptr) {
    SDL_Log("SDF shader: renderer '%s' has no GPU device, keeping baked tiles",
            SDL_GetRendererName(renderer));
    return false;
  }
  SDL_GPUShaderCreateInfo shader_info{};
  shader_info.code = kRoundedRectSpirv.data();
  shader_info.code_size = sizeof(kRoundedRectSpirv);
  shader_info.entrypoint = "main";
  shader_info.format = SDL_GPU_SHADERFORMAT_SPIRV;
  shader_info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
  shader_info.num_samplers = 1;
  shader_info.num_uniform_buffers = 1;
  g_device = static_cast<SDL_GPUDevice*>(device);
  g_shader = SDL_CreateGPUShader(g_device, &shader_info);
  if (g_shader == nullptr) {
    SDL_Log("SDL_CreateGPUShader failed: %s", SDL_GetError());
    return false;
  }
  SDL_GPURenderStateCreateInfo state_info{};
  state_info.fragment_shader = g_shader;
  g_state = SDL_CreateGPURenderState(renderer, &state_info);
  if (g_state == nullptr) {
    SDL_Log("SDL_CreateGPURenderState failed: %s", SDL_GetError());
    ReleaseShapeShader();
    return false;
  }
  g_white = CreateWhiteTexture(renderer);
  if (g_white == nullptr) {
    SDL_Log("SDF shader: white texture failed: %s", SDL_GetError());
    ReleaseShapeShader();
    return false;
  }
  g_renderer = renderer;
  SDL_Log("SDF shader enabled on '%s'", SDL_GetRendererName(renderer));
  return true;
#endif
}

auto ReleaseShapeShader() -> void {
#if DND_HAVE_SHAPE_SHADER
  if (g_white != nullptr) {
    SDL_DestroyTexture(g_white);
    g_white = nullptr;
  }
  if (g_state != nullptr) {
    SDL_DestroyGPURenderState(g_state);
    g_state = nullptr;
  }
  if (g_shader != nullptr && g_device != nullptr) {
    SDL_ReleaseGPUShader(g_device, g_shader);
    g_shader = nullptr;
  }
  g_device = nullptr;
  g_renderer = nullptr;
#endif
}

#if DND_HAVE_SHAPE_SHADER
namespace {

// Общая часть обоих публичных вызовов: текстура подменяется, остальное —
// юниформы фигуры.
auto DrawShapeShaderInternal(SDL_Renderer* renderer, SDL_Texture* texture,
                             const SDL_FRect& rect, ShapeMode mode,
                             float radius, float border, float inset,
                             SDL_Color color) -> bool {
  if (g_state == nullptr || renderer != g_renderer || texture == nullptr ||
      rect.w <= 0.0F || rect.h <= 0.0F) {
    return false;
  }
  ShapeUniforms uniforms{};
  uniforms.size_mode[0] = rect.w;
  uniforms.size_mode[1] = rect.h;
  uniforms.size_mode[2] = static_cast<float>(static_cast<int>(mode));
  uniforms.size_mode[3] = inset;
  uniforms.shape[0] = radius;
  uniforms.shape[1] = border;
  uniforms.color[0] = static_cast<float>(color.r) / 255.0F;
  uniforms.color[1] = static_cast<float>(color.g) / 255.0F;
  uniforms.color[2] = static_cast<float>(color.b) / 255.0F;
  uniforms.color[3] = static_cast<float>(color.a) / 255.0F;
  if (!SDL_SetGPURenderState(renderer, g_state)) {
    return false;
  }
  // Юниформы меняются на каждую фигуру: SDL сбрасывает накопленные команды
  // перед их обновлением, поэтому кадр остаётся корректным.
  const bool uniforms_ok = SDL_SetGPURenderStateFragmentUniforms(
      g_state, 0, &uniforms, sizeof(uniforms));
  const bool drawn =
      uniforms_ok && SDL_RenderTexture(renderer, texture, nullptr, &rect);
  SDL_SetGPURenderState(renderer, nullptr);
  // Одна строка в лог за запуск: по ней видно, что кадр действительно прошёл
  // через шейдер, а не через запечённые тайлы. Дальше молчим, чтобы не
  // засорять лог на каждый виджет.
  static bool logged_once = false;
  if (drawn && !logged_once) {
    logged_once = true;
    SDL_Log("SDF shader: first widget drawn through the fragment shader");
  }
  return drawn;
}

}  // namespace
#endif

auto DrawShapeShader(SDL_Renderer* renderer, const SDL_FRect& rect,
                     ShapeMode mode, float radius, float border, float inset,
                     SDL_Color color) -> bool {
#if DND_HAVE_SHAPE_SHADER
  return DrawShapeShaderInternal(renderer, g_white, rect, mode, radius, border,
                                 inset, color);
#else
  (void)renderer;
  (void)rect;
  (void)mode;
  (void)radius;
  (void)border;
  (void)inset;
  (void)color;
  return false;
#endif
}

auto DrawShapeShaderTexture(SDL_Renderer* renderer, SDL_Texture* texture,
                            const SDL_FRect& rect, ShapeMode mode, float radius,
                            float border, float inset, SDL_Color color)
    -> bool {
#if DND_HAVE_SHAPE_SHADER
  return DrawShapeShaderInternal(renderer, texture, rect, mode, radius, border,
                                 inset, color);
#else
  (void)renderer;
  (void)texture;
  (void)rect;
  (void)mode;
  (void)radius;
  (void)border;
  (void)inset;
  (void)color;
  return false;
#endif
}

}  // namespace dnd
