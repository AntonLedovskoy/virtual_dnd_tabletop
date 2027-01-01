---
title: Слой отрисовки (render)
tags: [render, sdl, ttf, ui]
sourceRefs: [src/render/ui_renderer.h, src/render/grid_renderer.h, src/render/ui_common.h, src/render/grid_common.h, src/render/text_renderer.h, src/render/text_field.h, src/render/button.h, src/render/menu_renderer.h, src/render/shape_renderer.h, src/render/ui_chat.cpp, src/render/ui_scrollbar.cpp, src/render/ui_sheet.cpp, src/render/ui_log.cpp, src/core/sheet_layout.h]
lastReviewed: 2027-01-01
---

# Слой отрисовки (render)

`src/render` только рисует: ни правил, ни ввода. Публичные объявления — `ui_renderer.h` (панели), `grid_renderer.h` (доска) и `text_renderer.h` (текст).

## Состав (фаза 4 декомпозиции)

- UI: 10 TU — `ui_log`, `ui_initiative`, `ui_tokens`, `ui_sheet`, `ui_bestiary`, `ui_conditions`, `ui_scenes`, `ui_overlay` (было 2042 строки `ui_renderer.cpp`), `ui_chat` (`DrawChatSuggestPanel` — список автодополнения команд прямо над полем ввода, верх поля — `ChatInputTop` из `ui_log.cpp`, §11.12; `ChatSuggestEntry` объявлен в `ui_renderer.h`; с §11.15 отдаёт `ScrollbarMetrics*` и при длинном списке расширяет панель на `kScrollbarWidth + 4`, рисуя `DrawScrollbar`; с §11.17 раскладка панели — `ComputeChatSuggestLayout`, строка под курсором — `ChatSuggestRowAt`, прямоугольник панели — `ChatSuggestPanelBounds`, подсветка одна — выбранная строка), `ui_scrollbar` (`DrawScrollbar` — дорожка и бегунок полосы прокрутки на `FillRoundedRect`, §11.13).
- Доска: `grid_board` (доска/рельеф/свойства клетки) + `grid_tokens` (токены/линейка/aoe/пинги/свет/туман) — было 785 строк `grid_renderer.cpp`. С §11.14 токены и полоска HP рисуются SDF-фигурами (`FillCircle`/`FillCircleTexture`, капсулы `FillRoundedRect`), правила полоски — в `core/token_bar`.
- `ui_common.h`/`grid_common.h` — inline внутренние функции и `k*`-константы, нужные ≥2 TU; без `namespace dnd` (TU оборачивает include).
- `menu_renderer`, `editor_renderer`, `text_renderer` — доменные файлы, разрез не требовался (фаза 5).
- `shape_renderer` + `shape_shader` — скругления всех панелей и полей и круги стола (токены, кольца, круглый портрет): запечённые SDF-тайлы по умолчанию, фрагментный SDF-шейдер под `--gpu-ui`; шейдер собирается в SPIR-V на этапе сборки (`src/render/shaders/`, `tools/embed_binary.cmake`). Детали — [[concepts/sdf-rounded-shapes]].
- `text_field` — виджет однострочного поля (`DrawTextField`, `TextFieldCache`, `TextFieldTextRect`, `CaretByteAt`): рамка через `DrawPanelBox`, в фокусе — своя рамка в 2 px (`StrokeRoundedRect`), под курсором (`TextFieldView::hovered`) — рамка и подпись цветом `border_hovered`, клип на текст, плашка выделения, мигающая каретка, placeholder, маска пароля по code point и композиция IME (`TextFieldView::composition` — у каретки с подчёркиванием, кроме пароля). Состояние поля (`TextFieldState`) живёт в `core/text_field`, кэш метрик — в `App`. Детали — [[concepts/ui-input-widgets]].
- `button` — `DrawButton(renderer, text, rect, label, ButtonVisual, selected, focused)` на `shape_renderer` (`kButtonRadius`): заливки по виду (idle/hover/pressed/disabled/активная вкладка), «продавленная» подпись, кольцо фокуса. `ButtonBoxFor(visual, selected)` — единственная палитра кнопок, её же берут плашки строк кампании/партии (`DrawRowHighlight` в `menu_renderer`). Вид (`ButtonVisual`) приходит из машины `core/button`. Детали — [[concepts/ui-input-widgets]].
- `menu_renderer` держит ещё и геометрию меню: `ComputeMenuLayout` + `MenuHitTest` (попадание) + `MenuWidget`/`kMenuWidgetCount` — ввод не дублирует координаты; там же `MenuWidgetOfFocus` (виджет, который держит фокус цепочки) и `ActionLabel` (подпись кнопки действия по вкладке). Кэши полей меню (`MenuFieldCaches`) живут в `App`. С 01.01.2027 — модальный диалог партии: поля раскладки `party_dialog_panel`/`party_accept_button`/`party_new_button`, `MenuPartyDialogHitTest`, `DrawPartyDialog` (кнопки берут вид и кольцо из `PartyDialogState`); `DrawMenu` получает `const PartyDialogState*` (`nullptr` — закрыт). Детали — [[concepts/ui-input-widgets]].
- `ui_log` — `ComputeLogPanelMetrics` меряет подсказку и при активной строке ввода (не меньше одной строки), поэтому высота панели лога не зависит от набора; `ChatFieldRect`/`ChatInputTop`/`ChatInputBounds` (объявлены в `ui_renderer.h`) принимают ту же подсказку, что `DrawLogPanel`.
- `ui_overlay` — диалог выхода: `ComputeExitDialogLayout` + `ExitDialogHitTest` (одна геометрия для рисунка и кликов, объявлены в `ui_renderer.h`) и `DrawExitToMenuPanel(..., const ExitDialogState&)`, который рисует кнопки «Выйти в меню»/«Остаться» через `DrawButton` по машинам диалога. Детали — [[concepts/ui-input-widgets]].
- Сведение UI (фаза 5): панели рисует только `DrawPanelBox` — `DrawEquipList` (`ui_common.h`) выделяет строку через `FillRoundedRect(..., kChipRadius)`, `DrawModalField` — `DrawPanelBox(..., kFieldRadius)`, панель лога (`ui_log.cpp`) выходит за края окна на `kPanelRadius` (углы срезаны, видны прямые края и верхняя рамка). `SetDrawColor` убран из `ui_common.h` и остался только в `grid_common.h` для доски; локальный `SetDrawColor` в `menu_renderer.cpp` удалён (`SDL_RenderClear` получает цвет напрямую). Высота панели редактора `kPanelHeight` 580 — обёрнутые подсказки не вылезают за рамку.

## Ключевые правила

- Текст только через `text_renderer` (`TTF_Text` + `TTF_DrawRendererText`, пул, `BeginFrame()`); пер-кадровые `TTF_RenderText_Blended` запрещены.
- Геометрия строк для кликов живёт рядом с отрисовкой: `InitiativeTokenAt`, `PlayerRowAt`, `SceneRowAt` — ввод использует их, а не копию расчёта. У листа (`ui_sheet.cpp`) геометрия вынесена в `core/sheet_layout` (`SheetFieldRect`/`SheetEquipRowAt`/`SheetScrollForField`), потому что её проверяет `core_tests`; рисунок и `App::HandleSheetMouseDown` берут одни и те же прямоугольники. С §11.17 строки листа идут шагом 56 px (подпись — `kSheetLabelOffset` 20 px над рамкой), содержимое страницы рисуется под `SDL_SetRenderClipRect` по viewport (`kSheetViewportTop`…`kSheetFooterHeight`) и листается пикселями (`SheetPanelLayout::scroll`); `DrawSheetPanel` отдаёт `ScrollbarMetrics` полосы страницы (`ScrollbarTarget::kSheetPage`).
- Полоса прокрутки: геометрия — `core/scrollbar` (`ComputeScrollbar`, `ScrollbarHitTest`, `ScrollbarOffsetForY`); `DrawScrollbar` рисует её по `ScrollbarMetrics`, который функция панели отдаёт наружу (у листа — `SheetEquipScrollbars{weapons, armors}`), и `App` проверяет попадание по той же копии. Панели не центрируют окно сами — `first_row`/`first` приходит из `App`; строк не больше окна — `visible = false`, полоса не рисуется. Детали — [[concepts/ui-input-widgets]].
- Токены — круги из `SDL_RenderGeometry` (`DrawCircle`/`DrawTexturedCircle` в `grid_board.cpp`).
- Порядок доски: `ClearBoard` → `DrawMapBackground` → `DrawGrid`, затем `DrawCellProps` (дороги/вода/течения/укрытия/опасности) и `DrawLight`, ниже токенов.

См. [[entities/app]] и [[concepts/file-decomposition]].
Скругления панелей — [[concepts/sdf-rounded-shapes]].
Виджеты ввода (`text_field`, `button`) и их план по фазам — [[concepts/ui-input-widgets]].
