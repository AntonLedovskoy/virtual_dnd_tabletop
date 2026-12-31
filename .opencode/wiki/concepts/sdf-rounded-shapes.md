---
title: SDF-скругления виджетов: запечённые тайлы и GPU-шейдер
tags: [render, sdl3, ui, sdf, шейдеры, sprites]
sourceRefs:
  - src/render/shape_renderer.h
  - src/render/shape_renderer.cpp
  - src/render/shape_shader.h
  - src/render/shape_shader.cpp
  - src/render/shaders/rounded_rect.frag
  - src/render/ui_common.h
  - tools/embed_binary.cmake
  - CMakeLists.txt
lastReviewed: 2026-12-31
---

# SDF-скругления виджетов

Все панели, поля, кнопки и плашки интерфейса рисуются скруглёнными. За это
отвечает один модуль — `render/shape_renderer` — с двумя реализациями одной
фигуры и жёстким порядком отступления: **шейдер → запечённый тайл → обычный
прямоугольник**.

## Почему не «просто шейдер»

`SDL_Renderer` до 3.4 не даёт фрагментных шейдеров вообще: единственный путь —
`SDL_CreateGPURenderState`, а он работает **только** на бэкенде
`renderer = "gpu"`. На Windows по умолчанию поднимается `direct3d11`, поэтому
безусловный шейдер означал бы смену всего бэкенда рендера ради скруглений.
Отсюда решение: по умолчанию запечённые тайлы, шейдер — опция `--gpu-ui`.

## Публичный контракт (`render/shape_renderer.h`)

| Функция | Смысл |
| --- | --- |
| `FillRoundedRect(rect, radius, color)` | заливка |
| `StrokeRoundedRect(rect, radius, border, color)` | рамка по внутреннему краю контура |
| `FillRoundedRectWithBorder(...)` | заливка + рамка (частый случай панели) |
| `FillRoundedShadow(rect, radius, spread, color)` | тень: фигура расширяется на `spread` |
| `DrawPanelBox(text, renderer, rect, style)` | замена пары `SDL_RenderFillRect` + `SDL_RenderRect` |
| `SetShapeShaderEnabled(bool)` / `ShapeShaderEnabled()` | переключение шейдерного пути |
| `ReleaseShapeTextures()` | освобождение кэша и состояния, звать до `SDL_DestroyRenderer` |

Радиус задаётся в логических пикселях и ограничен половиной меньшей стороны
(иначе 9-grid не остаётся места под центр). При радиусе 0 — честный
прямоугольник.

## Путь 1: запечённый SDF-тайл (по умолчанию)

1. Текстура со стороной `2·(r + pad) + 4`. Альфа — `clamp(0.5 − d, 0, 1)`,
   где `d` — знаковое расстояние до скруглённого прямоугольника, `pad` —
   размах тени (у заливки и рамки 0).
2. **Прямая полоса 4 px в середине обязательна**: при стороне `2r` центральная
   доля 9-grid имела бы нулевую ширину и середина виджета осталась бы пустой.
3. Рисование — `SDL_RenderTexture9Grid(...)` с долей `r + pad`: угол не
   масштабируется (сглаживание сохраняется на любом размере), центр
   растягивается. Цвет и прозрачность — `SDL_SetTextureColorMod` /
   `SDL_SetTextureAlphaMod`.
4. Кэш — `std::map<std::tuple<вид, радиус, поле>, SDL_Texture*>`, считается
   лениво при первом запросе, живёт до `ReleaseShapeTextures()`.

## Путь 2: фрагментный SDF-шейдер (`--gpu-ui`)

- Исходник — `src/render/shaders/rounded_rect.frag` (GLSL 450). На сборке
  `glslangValidator` компилирует его в SPIR-V (`--target-env vulkan1.0`),
  `tools/embed_binary.cmake` встраивает байты в `generated/shape_shader_spirv.h`
  как `std::array`. Нет `glslangValidator` — заголовок получает
  `DND_HAVE_SHAPE_SHADER 0`, exe собирается без шейдера.
- Раскладка обязательна к соблюдению (проверено `spirv-dis`): varyings
  `location 1` — uv (цвет вершины `location 0` не используется), текстура
  `set = 2, binding = 0`, юниформы `set = 3, binding = 0` — три `vec4`
  (`size_mode`: ширина, высота, режим, поле; `shape`: радиус, толщина рамки;
  `color`).
- Отрисовка — белая текстура 1×1 через `SDL_RenderTexture` под
  `SDL_SetGPURenderState`: фигура целиком строится в альфе, сглаживание —
  `fwidth(distance)`, то есть ровно один логический пиксель на любом масштабе.
- Юниформы шлются на каждую фигуру (`SDL_SetGPURenderStateFragmentUniforms`),
  SDL при этом сбрасывает накопленный батч — один flush на виджет; при
  десятках виджетов это доли миллисекунды, но в горячем цикле сетки путь не
  используется.
- Рендерер: `--gpu-ui` создаёт `SDL_CreateRenderer(window, "gpu")` с подсказкой
  `SDL_HINT_GPU_DRIVER=vulkan` (D3D12 потребовал бы DXIL и `dxc`, которого в
  MSYS2 нет). Нет Vulkan — тихий откат на обычный драйвер и тайлы.

## Проверка

- `SDL_Log` пишет одну строку за запуск: `SDF shader enabled on 'gpu'` и
  `first widget drawn through the fragment shader` — по ним видно, каким путём
  реально идёт кадр. На d3d11 лог говорит
  `renderer 'direct3d11' has no GPU device, keeping baked tiles`.
- Снимки 100 % и 125 %: панель меню и игровые панели совпадают с d3d11 до
  различий в сглаживании текста; углы — плавная дуга, внутренность заполнена.

См. [[wiki/concepts/ui-input-widgets]] — план переделки ввода и виджетов, где
этот модуль служит фундаментом для кнопок и полей.

## План: SDF-токены и полоски здоровья (PLAN §11.14)

На столе ещё нет SDF: токен — круг из веера 48 треугольников
(`DrawCircle`/`DrawTexturedCircle`, `grid_common.h`), полоска HP в
`DrawTokens` (`grid_tokens.cpp`) — два `SDL_RenderFillRect` без скругления и
без временных HP. План §11.14: круг (заливка, кольцо, тень) в
`shape_renderer` с тем же отступлением шейдер → тайл → веер; портрет либо
новый шейдер с маской-кругом, либо остаётся веером; кэш тайлов квантует
радиус (зум меняет его каждый кадр); полоска HP — `FillRoundedRect` с
сегментом временных HP, а доля/пороги (0,5 и 0,25) уходят в `core/token_bar`
под `core_tests`. Источник: `PLAN.md` §11.14.
