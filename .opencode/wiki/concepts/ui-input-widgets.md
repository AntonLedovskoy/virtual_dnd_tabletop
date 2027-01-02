---
title: Интерфейс: редактируемые поля, состояния кнопок, SDF-скругления
tags: [ui, input, render, plan, sdl3, widgets]
sourceRefs: [src/core/utf8.h, src/core/utf8.cpp, src/core/text_edit.h, src/core/text_edit.cpp, src/core/chat_history.h, src/core/chat_history.cpp, src/core/chat_suggest.h, src/core/chat_suggest.cpp, src/core/sheet_layout.h, src/core/sheet_layout.cpp, tests/core_tests_sheet.cpp, src/core/chat_command.cpp, src/core/scrollbar.h, src/core/scrollbar.cpp, src/core/navigation.h, src/core/navigation.cpp, src/core/log_scroll.h, src/core/log_scroll.cpp, src/render/ui_scrollbar.cpp, src/render/ui_chat.cpp, tests/core_tests_chat.cpp, src/core/text_field.h, src/core/text_field.cpp, src/render/text_field.h, src/render/text_field.cpp, src/core/button.h, src/core/button.cpp, tests/core_tests_ui_model.cpp, src/core/exit_dialog.h, src/core/exit_dialog.cpp, tests/core_tests_text_edit.cpp, tests/core_tests_button.cpp, tests/core_tests_app_logic.cpp, src/core/chat_input.h, src/core/menu_model.h, src/core/sheet.h, src/core/sheet.cpp, src/core/sheet_update.h, src/core/sheet_update.cpp, src/core/number_input.h, src/core/ui_hint.h, src/core/ui_hint.cpp, src/app/app_events.cpp, src/app/app_menu.cpp, src/app/app_chat.cpp, src/app/app_sheet.cpp, src/app/app_session_log.cpp, src/app/app_ui.cpp, src/app/app_editor_map.cpp, src/app/strings.h, src/render/text_renderer.h, src/render/text_renderer.cpp, src/render/button.h, src/render/button.cpp, src/render/menu_renderer.cpp, src/render/ui_common.h, src/render/ui_overlay.cpp, src/render/ui_log.cpp, src/render/ui_sheet.cpp, src/render/ui_scenes.cpp, src/render/editor_renderer.cpp, src/core/party_dialog.h, src/core/party_dialog.cpp, src/app/app_party.cpp, src/render/menu_renderer.h, src/core/marquee.h, src/core/marquee.cpp, src/render/ui_tokens.cpp, README.md, CMakeLists.txt]
lastReviewed: 2027-01-02
---

# Интерфейс: поля ввода, кнопки, скругления

План доработки UI без изменения сейвов, кампаний и протокола. Версии
`kSaveVersion`/`kCampaignVersion`/`kOverlayVersion`/`kProtocolVersion` не
трогаются ни в одной фазе: меняется только ввод, отрисовка и локальное
состояние виджетов.

Тот же план был в дорожной карте проекта — `PLAN.md`, «Этап 11. Интерфейс:
поля ввода, кнопки и скругления». С 01.01.2027 выполненный этап 11 перенесён
в вики: [[wiki/concepts/plan-archive-stage-11-ui]], а в `PLAN.md` остались
только открытые задачи. Здесь — подробности, обоснования и история проверок.

## Что есть сейчас (отправная точка)

| Область | Текущее состояние | Где |
|---|---|---|
| Поля ввода | одна строка `std::string`, только «дописать в конец» + backspace последнего code point | `core/chat_input.h`, `core/menu_model.h` (`MenuState`), `core/sheet_update.h`, `history_query_`, `dc_buffer`/`custom_buffer`, `editor_state_.edit_text_`/`token_edit_`/`background_edit_` |
| Каретка | литерал `"_"` в конце строки, отдельных каретки/блинка нет | `ui_log.cpp` (`"> " + input + "_"`), `ui_scenes.cpp`, `ui_log.cpp` (журнал), `editor_renderer.cpp` |
| Навигация по тексту | нет: LEFT/RIGHT/HOME/END/DELETE в полях не обрабатываются, `key.repeat` для полей не используется | `app_menu.cpp::HandleMenuKeyDown`, `app_events.cpp::HandleKeyDown` (чат — только BACKSPACE) |
| Выделение | нет ни программного, ни мышиного; копирование/вставка не подключены | — |
| Мышь в поле | клик по прямоугольнику только переводит фокус (`menu_.active_field`), позиции каретки нет, двойного клика нет | `app_menu.cpp::HandleMenuMouseDown` |
| Курсор/IМЕ | `SDL_SetCursor` не вызывается (нет I-beam), `SDL_SetTextInputArea` не вызывается (окно IME не позиционируется) | весь `src/app` |
| Кнопки | прямоугольник + текст; клик срабатывает на `MOUSE_DOWN` (жест не отменяется); состояния — только `busy`/`enabled`; наведения нет | `menu_renderer.cpp` (`action_button`, вкладки, `update_action`/`update_dismiss`, `mismatch_action`/`mismatch_close`), `app_menu.cpp::HandleMenuMouseDown` |
| Скругления | всё прямоугольное: `SDL_RenderFillRect` + `SDL_RenderRect`, плашки выделения строк тоже | `ui_*.cpp`, `menu_renderer.cpp`, `editor_renderer.cpp`, `ui_common.h::DrawEquipList` |
| Текст | `TextRenderer` (`TTF_Text`, пул слотов, `BeginFrame()`), обрезка многоточием по `max_width`, клип-прямоугольник не выставляется | `render/text_renderer.cpp` |
| Масштаб UI | `SDL_SetRenderLogicalPresentation` + `SDL_SetDefaultTextureScaleMode` (LINEAR при >100%) | `app_ui.cpp::ApplyUiScale` |
| Тесты | `main()` + `Expect`, доменные `tests/core_tests_*.cpp`, явный список в `CMakeLists.txt` | `tests/` |

SDL 3.4.20 / SDL_ttf 3.2.2 (`CMakeLists.txt`), `SDL_RenderTexture9Grid`
доступен, `SDL_MouseButtonEvent::clicks` уже используется для двойного клика
(`app_party.cpp`, `app_editor_map.cpp`) — готовые кирпичи для фаз 1–3.

## Целевая архитектура

```
core/text_edit.h/.cpp      TextEdit, TextSelection, CaretMove (без SDL, тесты)
core/utf8.h/.cpp (+API)    границы code point, следующий/предыдущий символ, слова
core/button.h/.cpp         ButtonState + переходы (без SDL, тесты)
core/focus_order.h         порядок виджетов экрана, NextFocus/Contains (без SDL)
render/text_field.h/.cpp   DrawTextField + TextLayoutCache (метрики → x каретки)
render/button.h/.cpp       DrawButton(rect, label, ButtonVisual)
render/shape_renderer.h    скругления: запечённые SDF-тайлы 9-grid (fill/border/shadow)
render/shape_shader.h      тот же контракт на фрагментном SDF-шейдере (`--gpu-ui`)
render/shaders/*.frag      GLSL-исходник, на сборке → SPIR-V → заголовок
app/app_text_input.cpp     единая точка: TEXT_INPUT/KEY_DOWN/мышь → TextEdit
```

Правило слоёв сохраняется: `dnd_core` без SDL, геометрия и пиксели — только
в `render`, SDL-события и состояние фокуса — в `app`.

## Фазы

| # | Фаза | Содержание | Файлы | Тесты | Гейт |
|---|---|---|---|---|---|
| 0 | SDF-скругления (фундамент) — **готово** | `FillRoundedRect`/`StrokeRoundedRect`/`FillRoundedShadow`/`DrawPanelBox`: кэш текстур по `{вид, радиус, поле}`, CPU-SDF-тайл, `SDL_RenderTexture9Grid`, tint через `SDL_SetTextureColorMod/AlphaMod`; опция `--gpu-ui` поднимает рендерер `gpu` и фрагментный SDF-шейдер, отступление шейдер → тайл → прямоугольник | `render/shape_renderer.{h,cpp}`, `render/shape_shader.{h,cpp}`, `render/shaders/rounded_rect.frag`, `tools/embed_binary.cmake`, `render/ui_common.h` (`DrawPanelBox`), `CMakeLists.txt`, все `ui_*.cpp`/`menu_renderer`/`editor_renderer` | визуально | сборка+ctest+tidy, снимки панелей 100 %/125 % на d3d11 и `gpu` |
| 1 | Текстовый движок — **готово** | `TextEdit`: каретка+якорь (byte-смещения на границе code point), `Insert`/`DeleteBackward`/`DeleteForward`/`DeleteWord*`, `MoveCaret(kChar/kWord/kHome/kEnd, extend)`, `SelectAll`/`SelectWordAt`/`Collapse`/`SelectedText`, лимит в байтах с обрезкой по границе; расширение `core/utf8` (`IsCodePointBoundary`, `NextCodePointStart`, `CountCodePoints`, `Utf8PrefixLength`, `IsWordByte`, `PrevWordStart`, `NextWordEnd`) | `core/text_edit.{h,cpp}`, `core/utf8.{h,cpp}` | новый `tests/core_tests_text_edit.cpp` (`RunTextEditTests`, 7 групп), CMake + `core_tests.cpp` | сборка+ctest+tidy — пройдено |
| 2 | Виджет поля — **готово** (поля листа/условий/журнала переведены в фазе 4) | `TextFieldState{TextEdit edit, bool focused, float scroll_x, bool dragging, CaretBlink blink}`; `DrawTextField` (клип `SDL_SetRenderClipRect`, плашка выделения, каретка с блинком 500 мс, placeholder, маска пароля по code point); `TextFieldCache` (x каждой границы, инвалидация по тексту); клик → каретка, `Shift+клик` → продлить, `button.clicks==2` → слово, drag → выделение; `SDL_SYSTEM_CURSOR_TEXT` по наведению, `SDL_SetTextInputArea` под поле; фокус — `core/focus_order` + цепочка меню, `Tab`/`Shift+Tab` — единственный переход | `core/text_field.{h,cpp}`, `core/focus_order.{h,cpp}`, `render/text_field.{h,cpp}`, `render/menu_renderer.cpp`, `render/ui_log.cpp`, `app/app.h`, `app/app_menu.cpp`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `core/menu_model.{h,cpp}`, `core/chat_input.{h,cpp}` | `core_tests_ui_model.cpp` (`TestFocusOrder`, `TestTextFieldState`, `TestMenuFocusChain`), обновлены `TestMenuModel`/`TestChatInput` | сборка+ctest+tidy, снимки полей — пройдено |
| 3 | Кнопки — **готово** | `ButtonState` + переходы (нажатие/наведение/нажата-вне/отмена), захват указателя, кнопки в цепочке `Tab` (вкладки меню тоже), `DrawButton` со стилями по состоянию и кольцом фокуса; `MenuHitTest(layout,x,y,tab) -> MenuWidget`, чтобы попадание и отрисовка шли из одной геометрии | `core/button.{h,cpp}`, `render/button.{h,cpp}`, `render/menu_renderer.cpp` (`ComputeMenuLayout` + `MenuHitTest`), `app/app_menu.cpp`, `app/app.h` (`hot_widget_`/`captured_widget_`), `app/app_events.cpp` (`WINDOW_FOCUS_LOST`) | новый `tests/core_tests_button.cpp` (`RunButtonTests`: клик, отмена, возврат курсора, выключенная кнопка, фокус) | сборка+ctest+tidy, снимки: idle/hover/press/press-outside/disabled/focus — снимки частично (см. «Фаза 3»: opened findings) |
| 4 | Полировка — **готово** | история команд в чате (`↑`/`↓` при пустом поле), undo внутри поля (`Ctrl+Z` при активном поле — только текст, мировый undo вне полей), `Ctrl+Backspace` в полях редактора, композиция IME (`SDL_EVENT_TEXT_EDITING`); старые буфера полей листа/условий/инспектора/журнала переведены на `TextFieldState` | `core/chat_history.{h,cpp}`, `core/text_edit.{h,cpp}`, `core/text_field.{h,cpp}`, `core/number_input.{h,cpp}`, `core/sheet_update.{h,cpp}`, `render/text_field.{h,cpp}`, `render/menu_renderer.cpp`, `render/ui_log.cpp`, `app/*` | `TestChatHistory`, `TestUndo`, `TestTextFieldState` (композиция), `TestNumberInput`, `TestSheetTextInput` | сборка+ctest+tidy, снимки: чат `↑`/`↓`, `Ctrl+Z` в поле и вне, `Ctrl+Backspace` в редакторе — пройдено (IME живьём не проверялся: нет IME в системе) |
| 5 | Сведение — **готово** | единый `DrawPanelBox` во всех `ui_*.cpp`/`menu_renderer`/`editor_renderer`, удаление дублей `SetDrawColor` (остался только в `grid_common.h` для доски), короткие подсказки панелей без многоточия, `core/ui_hint` (нижняя строка, разделение `kSpellbook`/`kSpellbookKeys`), справка `F1` в `strings.h`, инспектор редактора по правилу фокуса, таблица клавиш в `README.md` | `src/render/*`, `src/core/ui_hint.*`, `src/app/strings.h`, `src/app/app_editor_map.cpp`, `README.md`, `tests/core_tests_ui_model.cpp` | `TestUiHint` (нет дублей, клавиши режимов не протекают в подсказку стола) | сборка+ctest+tidy, полный прогон + снимки — пройдено |
| 6 | §11.12 автодополнение команд чата — **готово** | список команд по алфавиту прямо над полем ввода чата при строке с `/`: префикс без учёта регистра, скрытие DM-команд от игрока, `↑`/`↓` — выбор, `Enter` — подстановка (с пробелом, если команда ждёт аргумент), `Esc` — закрыть список; `core/chat_suggest` — один список имён и для `ParseChatCommand` | `core/chat_suggest.{h,cpp}`, `core/chat_command.cpp`, `render/ui_chat.cpp`, `render/ui_renderer.h`, `app/app.h`, `app/app_chat.cpp`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `app/app_text.h`, `app/strings.h`, `tests/core_tests_chat.cpp` | `TestChatSuggest` | сборка+ctest+tidy, снимки хост+клиент — пройдено |
| 7 | §11.13 скроллбары в панелях — **готово** | видимая полоса прокрутки в панелях, которые листаются колесом и клавишами: `core/scrollbar` — геометрия бегунка, попадание и пересчёт смещения по курсору (одна на рисунок и мышь); `DrawScrollbar` на `FillRoundedRect` справа внутри рамки; клик по дорожке и перетаскивание бегунка с захватом на `MOUSE_DOWN`; колесо и клавиши двигают то же окно; строк не больше окна — полосы нет | `core/scrollbar.{h,cpp}`, `core/navigation.{h,cpp}`, `core/log_scroll.{h,cpp}`, `render/ui_scrollbar.cpp`, `render/ui_renderer.h`, `render/ui_*.cpp`, `app/app.h`, `app/app_events.cpp`, `app/app_panels.cpp`, `app/app_party.cpp`, `app/app_editor_map.cpp`, `app/app_sheet.cpp`, `app/app_lifecycle.cpp`, `tests/core_tests_ui_model.cpp` | `TestScrollbar` (+ `SetOffset`, `CenterWindow`/`FollowWindow`/`ClampRowToWindow`) | сборка+ctest+tidy, снимки хост+клиент+редактор — пройдено |
| 8 | §11.15 подсказка команд: полоса прокрутки; лист: выбор поля мышью — **готово** | полоса в подсказке автодополнения чата (`ChatSuggest::Scroll`/`SetFirstRow`, `ScrollbarTarget::kChatSuggest`, колесо и drag водят `first_row`, ширина панели растёт на полосу); геометрия листа вынесена в `core/sheet_layout` (`SheetPanelLayout`/`SheetFieldRect`/`SheetFieldAt`, страницы заклинаний и списки снаряжения) — одна на отрисовку и клик; клик выбирает поле и ставит каретку (`PlaceSheetCaret`: `CaretByteAt`, двойной клик — слово, `Shift` — продлить, drag — выделение), строка снаряжения выбирается кликом, просмотр листает страницы | `core/sheet_layout.{h,cpp}`, `core/chat_suggest.{h,cpp}`, `render/ui_chat.cpp`, `render/ui_sheet.cpp`, `render/ui_renderer.h`, `app/app.h`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `app/app_sheet.cpp`, `tests/core_tests_chat.cpp`, `tests/core_tests_sheet.cpp` | `TestChatSuggest` (полоса, клампы), `TestSheetLayout` (попадание на каждой странице, границы, промахи, заклинания, снаряжение) | сборка+ctest+tidy, живой GUI хост+клиент (полоса, колесо, drag; поле «КД», двойной клик, ввод, строки оружия/доспеха) — пройдено |
| 9 | §11.16 общий виджет поля и ширина подсказки — **готово** | `DrawFieldWidget`/`TextFieldWidgetOptions` в `render/text_field` — все поля всех панелей (меню, чат, лист, условия, журнал, сцены, редактор) рисуются им; `DrawSheetPanel` получает hover-поле, `HandleSheetMouseMotion` считает его через `SheetFieldAt` и ставит I-beam; ширина подсказки чата — по самому длинному элементу всего списка; `DrawModalField` и `FieldDisplayText` удалены; `Focus`/`Blur` полей условий, журнала и редактора | `render/text_field.{h,cpp}`, `render/ui_chat.cpp`, `render/ui_sheet.cpp`, `render/ui_log.cpp`, `render/ui_conditions.cpp`, `render/ui_scenes.cpp`, `render/editor_renderer.{h,cpp}`, `render/ui_renderer.h`, `app/app.h`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `app/app_panels.cpp`, `app/app_sheet.cpp`, `app/app_editor*.cpp` | `ctest` (существующие) | сборка+ctest, живой GUI: hover листа, ширина подсказки, рамки фокуса полей — пройдено |
| 10 | §11.17 подсказка команд: наведение и клик; лист: отступы и прокрутка страницы — **готово** (выбор подсказки сведён в один: наведение, стрелки и колесо двигают `ChatSuggest::Selected`) | `ComputeChatSuggestLayout` + `ChatSuggestRowAt` (одна геометрия панели и строки под курсором), `DrawChatSuggestPanel` рисует одну выбранную строку, `ChatSuggest::Select(index)` (`FollowRow`), `App::SelectChatSuggestUnderCursor` (строка под курсором становится выбором; зовётся на движении мыши и после колеса, так что под неподвижным курсором выбор встаёт на новую строку), `ChatSuggestView`/`AcceptChatSuggest`/`HandleChatSuggestClick` (клик по строке = `Enter`); в листе `kSheetRowStep`/`kSheetWideStep` 44/40 → 56 px и подпись `kSheetLabelOffset` 20 px над рамкой, прокрутка содержимого страницы в пикселях (`SheetPanelLayout::scroll`, `SheetViewport` между `kSheetViewportTop` и `kSheetFooterHeight`, `SheetContentBottom`/`SheetMaxScroll`/`SheetScrollForField`, `scroll` в `SheetFieldRect`/`SheetFieldAt`/`ComputeSheetSpellsLayout`), клип содержимого `SDL_SetRenderClipRect` (и `text_field.cpp` сужает клип поля до внешнего и восстанавливает), `ScrollbarTarget::kSheetPage` — колесо, дорожка, бегунок; `SelectSheetField` сбрасывает прокрутку при смене страницы и доводит поле в окно (`ScrollSheetToField`), `ClampSheetScroll` | `render/ui_chat.cpp`, `render/ui_sheet.cpp`, `render/text_field.cpp`, `render/ui_renderer.h`, `core/chat_suggest.{h,cpp}`, `core/sheet_layout.{h,cpp}`, `app/app.h`, `app/app_chat.cpp`, `app/app_sheet.cpp`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `tests/core_tests_chat.cpp`, `tests/core_tests_sheet.cpp` | `TestChatSuggest` (`Select`), `TestSheetLayout` (шаг строк, `SheetMaxScroll`, прокрутка сдвигает сетку и попадание, доводка поля в окно) | сборка+ctest, живой GUI: выбор и клик в подсказке (`/cast`), колесо под неподвижным курсором, лист без наезжающих подписей, колесо и дорожка листают страницу — пройдено |
| 11 | §11.18 левая колонка, бегущая строка, закрытие по клику — **готово** | карточка токена и список игроков ограничены сверху панелью лога (`LogPanelTop`) и при переполнении листаются полосой и колесом (`ScrollbarTarget::kTokenPanel` — пиксели, `kPlayersPanel` — строки, `VisibleRowsInHeight`); `TextRenderer::Draw` больше не ставит многоточие: переполненная строка клипуется и под курсором бежит влево-вправо (`core/marquee` `MarqueeShift`, `SetMouse`/`BeginFrame`), `F1` и лист `L` закрываются кликом мимо панели (`HelpPanelBounds`, `CloseSheet`) | `core/marquee.{h,cpp}`, `core/scrollbar.{h,cpp}`, `render/text_renderer.{h,cpp}`, `render/ui_tokens.cpp`, `render/ui_overlay.cpp`, `render/ui_log.cpp`, `render/ui_renderer.h`, `app/app.h`, `app/app_events.cpp`, `app/app_lifecycle.cpp`, `app/app_sheet.cpp`, `tests/core_tests_ui_model.cpp` | `TestMarquee`, `VisibleRowsInHeight` в `TestScrollbar` | сборка+ctest, живой GUI (хост+клиент): бегущая строка в карточке и логе, листание карточки и списка игроков (колесо, полоса), `F1`/лист по клику мимо — пройдено |

Порядок намеренный: 0 → 3 или 1 → 2 разделяются свободно (ничего общего),
но SDF лучше до кнопок, иначе кнопки придётся перерисовывать дважды.

## Текстовый движок: семантика (фаза 1)

`core/text_edit.{h,cpp}` — однострочное поле без SDL: `std::string` в UTF-8,
`caret_` и `anchor_` — байтовые смещения, всегда на границах символа.

- **Каретка не режет кириллицу.** `SetCaret`/`PlaceCaret` делают snap к началу
  символа: позиция внутри двухбайтовой буквы откатывается назад, позиция за
  текстом — к концу. Поэтому backspace, вставка и выделение никогда не дают
  битый UTF-8 — это проверяется тестом (`IsCodePointBoundary` на результате).
- **Якорь и каретка.** `SelectionStart/End` — `min`/`max` независимо от
  направления; `MoveCaret(..., extend=false)` при непустом выделении сворачивает
  его к краю (стандартное поведение `←`/`→`).
- **`Extend` — не «продлить», а «оставить якорь»**: `Shift+стрелка` двигает
  каретку, якорь стоит; обычная стрелка ставит якорь на каретку.
- **Слово** — цифры, латиница, `_` и любые байты не-ASCII (кириллица целиком).
  `Ctrl+Backspace`/`Ctrl+Delete` съедают слово вместе с промежуточными
  разделителями, но не соседнее слово.
- **Лимит байтов.** `Insert` сначала считает свободное место (с учётом
  заменяемого выделения), затем берёт `Utf8PrefixLength` — самый длинный
  префикс, влезающий целиком. Символ, который не влезает, отбрасывается
  полностью: поле никогда не заканчивается половиной буквы.
- **Выделение главнее удаления.** Любой `Delete*` при непустом выделении стирает
  только выделение — так `Ctrl+Backspace` в выделенном слове не уносит лишнее.
- **`SelectWordAt`** (двойной клик в фазе 2): слово под позицией; на разделителе
  или в конце строки выделяется ровно один символ, иначе жест был бы пустым.
- `kUnlimitedTextBytes == 0` — поле без предела (`TextEdit()` по умолчанию);
  поля интерфейса передают свой лимит из `core`-константы.

Правила полей (только цифры, диапазоны, префикс урона) остаются снаружи:
`TextEdit` даёт кандидата, проверяющая функция принимает или отклоняет его
(см. «Политика валидации»). Проверки — `tests/core_tests_text_edit.cpp`:
границы и слова UTF-8, набор текста, движение каретки, выделение, удаление
слов, лимит байтов.

## Фаза 2: виджет поля (как сделано)

Сделано для меню и чата. Файлы: `core/text_field.{h,cpp}`
(`TextFieldState`, `CaretBlink`, `ClampFieldScroll`), `core/focus_order.{h,cpp}`
(цепочка фокуса), `render/text_field.{h,cpp}` (`DrawTextField`,
`TextFieldCache`, `TextFieldTextRect`, `CaretByteAt`, `BoundaryIndexOfByte`),
`render/menu_renderer.cpp` (`MenuFieldRect`, `MenuFieldCaches`),
`render/ui_log.cpp`, `app/app_menu.cpp`, `app/app_events.cpp`,
`app/app_lifecycle.cpp`.

- **Один источник текста.** Поле — это `TextFieldState{TextEdit edit,
  bool focused, float scroll_x, bool dragging, CaretBlink blink}`. Строки
  `MenuState` заменены на `TextFieldState`; чтение — `MenuFieldText`, правка —
  `ActiveMenuEdit`. Чат держит такое же состояние, поэтому каретка, выделение и
  лимит байтов ведут себя одинаково. Старые `NextMenuField`/`NextMenuTab`/
  `ActiveMenuText` удалены.
- **Фокус — цепочка, а не стрелки.** `MenuFocusChain(menu_.tab)` отдаёт
  `MenuFocusItem`: три вкладки, затем поля вкладки, последней — кнопка
  действия. `menu_focus_` — индекс в цепочке, `kNoFocus` пропускает горячие
  клавиши меню. `menu_.active_field` остался производным (`MenuFocusIndexOf`)
  и нужен только отрисовке.
- **Стрелки принадлежат полю.** Пока `ActiveMenuEdit(menu_) != nullptr`,
  `HandleMenuKeyDown` отдаёт событие `HandleFieldKey` (каретка, `Home`/`End`,
  `Ctrl+←/→` по словам, `Delete`, `Ctrl+A/C/X/V`) и только потом смотрит
  горячие клавиши. `↑`/`↓` листают кампании лишь при пустом поле.
- **Рамка фокуса.** Фокус поля виден по его собственной рамке: в
  `DrawTextField` она толще (2 px вместо 1) и цвета `#6ca8ff`. `DrawMenu`
  индекс фокуса для полей не получает — состояние живёт в `TextFieldState`, а
  попадание мыши и отрисовка берут одну геометрию (`MenuFieldRect`), поэтому
  клик и картинка не расходятся.
- **Метрики между кадрами.** `TextFieldCache` хранит x каждой границы code
  point и пересчитывается только при смене текста; кэши живут в `App`
  (`menu_field_caches_`, `chat_field_cache_`), а не в рендере.
- **Мышь и IME.** Клик ставит каретку (`PlaceMenuCaret` + `CaretByteAt`),
  `Shift+клик` продлевает выделение от якоря, двойной клик выделяет слово,
  drag тянет выделение (`menu_field_dragging_`). I-beam включается по наведению
  (`text_cursor_`, `arrow_cursor_`, `cursor_is_text_`), область IME —
  `SDL_SetTextInputArea` под поле и сброс `nullptr` при снятии фокуса. Наведение
  даёт полю рамку и подпись светлее покоя (`menu_hovered_field_` →
  `DrawMenu(hovered_field)` → `TextFieldView::hovered`, `border_hovered`
  `#5a5a72`, 1 px), фокус остаётся 2 px `#6ca8ff`. Меню стартует и
  возвращается из игры с фокусом на активной вкладке (`SetMenuFocus(menu_.tab)`
  в `Initialize` и `ExitToMenu`).
- **Маска пароля** считается по code point (`CountCodePoints`): кириллица даёт
  столько же звёздочек, сколько символов, а не байт.
- **Чат.** `DrawLogPanel` получает `TextFieldState*`, `TextFieldCache&` и `now`
  и рисует строку через `DrawTextField`. Приглашение «> » стоит вне рамки поля
  (иначе рамка съедала промпт), длинная строка прокручивается
  (`ClampFieldScroll`), а не уезжает за панель.
- **Снятие фокуса** (`Esc`) — `BlurMenuFields`: `Blur()` сворачивает выделение,
  рамка становится обычной, текст сохраняется.
- Тесты: `TestFocusOrder`, `TestTextFieldState`, `TestMenuFocusChain` в
  `tests/core_tests_ui_model.cpp`; обновлены `TestMenuModel` и `TestChatInput`.

Проверено на живом окне (клиент 1280×720): `Tab`/`Shift+Tab` идут по цепочке,
кольцо фокуса на вкладке и поле, клик ставит каретку в середину «7777»,
`Ctrl+A` даёт плашку, `Delete` по выделению очищает поле, `Ctrl+V` вставляет из
буфера, `Home`/`End`/`←`/`→`/`Backspace` двигают каретку, кириллица вставляется
целиком, маска пароля по code point, предел порта (5 байт) режет вставку по
целым символам, `Esc` снимает фокус; в чате — каретка в конце и в середине,
`Home`, выделение, очистка, длинная строка со скроллом, отправка по `Enter`.

**Остаток фазы 2 закрыт в фазе 4:** поля листа, условий, инспектора редактора и
исторического журнала переведены со старых буферов (`edit_text_`,
`token_edit_buffer_`, `conditions_dc_buffer_`, `history_query_`) на
`TextFieldState`; поведение и лимиты прежние.

## Фаза 4: полировка (как сделано)

- **История команд чата** — `core/chat_history.{h,cpp}` (`ChatHistory`):
  `Push` помнит отправленную строку как есть (даже если команда не
  разобралась), пустую и повтор последней не пишет, кольцо до
  `kMaxChatHistoryLines` (50). `Previous(draft, out)` листает только при пустом
  поле и запоминает черновик; `Next(out)` возвращает черновик и выходит из
  просмотра; `Reset()` сбрасывает просмотр (не строки). В `App` — `chat_history_`;
  `HandleChatHistoryKey` вызывается из `HandleKeyDown` до `HandleFieldKey`.
  `Reset` на открытии/закрытии чата, наборе текста и правке поля; строки
  переживают отправку и переподключение.
- **Undo в поле** — снимки в `TextEdit` (`kTextEditUndoDepth` = 64):
  `RecordUndo` перед фактической правкой (отклонённая вставка/удаление шаг не
  пишет), `Undo()`/`CanUndo()`/`ClearUndo()`, `SetText` начинает свежую историю.
  `HandleFieldKey`: `Ctrl+Z` → `Undo()`; в чате `Ctrl+Z` не доходит до мирового
  `UndoLastAction`, вне поля — прежний мировой undo. Каждое изменение — отдельный
  шаг (набор «abc» отменяется по символу).
- **`Ctrl+Backspace`** — тот же `HandleFieldKey` → `DeleteWordBackward`. Тогда
  у листа был свой стек undo (`SheetText`, `PushSheetUndo`/`UndoSheetEdit`) и
  `DeleteWordSheetText`; в §11.8 поля листа переведены на `TextFieldState` /
  `TextEdit`, и оба заменены валидатором `AcceptSheetCandidate` (см.
  «Политика валидации»).
- **Перевод старых буферов** — `TextFieldState` у полей сцены, имени токена и
  подложки редактора, DC и произвольного условия, поиска `F3`
  (`kMaxHistoryQueryBytes` = 64). Панели, которые рендер получает строкой,
  показывают текст через `FieldDisplayText` (`app_text.h`): `edit.Text()` плюс
  текущий состав IME. Кандидат числовых полей проверяет `AcceptBoundedNumber`
  (`core/number_input`).
- **Композиция IME** — `TextFieldState::composition`
  (`SetComposition`/`ClearComposition`/`HasComposition`), `Focus`/`Blur` её
  чистят. `SDL_EVENT_TEXT_EDITING` рано перехватывается в `HandleEvent` →
  `HandleTextEditing` в `ActiveTextField()` (меню, чат, поля листа, редактора,
  журнала, условий; модальные панели и диалоги текст не принимают). В
  `DrawTextField` состав рисуется в позиции каретки с подчёркиванием (для пароля
  — нет), каретка стоит в конце состава; `TEXT_INPUT` и потеря фокуса состав
  чистят.
- **Проверено живьём** (хост + клиент, снимки): `↑` → последняя команда
  (`/heal 5`), второй `↑` → `/roll d20`, `↓` → назад к `/heal 5`, ещё `↓` →
  пустой черновик; `Ctrl+Backspace` в чате и в поле подложки редактора удаляет
  слово, `Ctrl+Z` возвращает; в чате `Ctrl+Z` правит только текст (токен,
  добавленный `P`, остаётся), вне поля `Ctrl+Z` отменяет мировое действие
  (токен исчезает). IME живьём не проверялся — в системе нет IME.

## Фаза 5: сведение (как сделано)

- **Панели — только `DrawPanelBox`.** Сырые плашки и рамки в панелях
  переведены на скругления: `DrawEquipList` (`ui_common.h`) подсвечивает
  выбранную строку `FillRoundedRect(..., kChipRadius)`, `DrawModalField` —
  `DrawPanelBox(..., kModalBackground, border, kFieldRadius)`. Панель лога
  (`ui_log.cpp`) рисует `DrawPanelBox` прямоугольником, выходящим за края окна
  на `kPanelRadius` (x = −радиус, ширина = ширина окна + 2 радиуса, низ за
  нижним краем): углы срезаны окном, поэтому видны прямые края и верхняя рамка,
  как раньше. Локальный `SetDrawColor` в `menu_renderer.cpp` удалён —
  `SDL_RenderClear` получает `kBackground` через `SDL_SetRenderDrawColor`;
  `SetDrawColor` убран из `ui_common.h` и живёт только в `grid_common.h` для
  доски. Клетки, токены и плашка/каретка поля ввода остаются сырыми
  прямоугольниками — это не панели.
- **Подсказки.** `core/ui_hint`: `Hint::kSpellbook` даёт короткую нижнюю строку
  `kHintSpellbook` («U — книга заклинаний»), клавиши панели — отдельный
  `Hint::kSpellbookKeys` → `kSpellCastHint`; `HintLabel` обновлён. Тексты
  панелей укорочены под ширину содержимого (лист, снаряжение, бестиарий,
  прокрутка списка): `TextRenderer::Draw` режет по `max_width` многоточием, и
  прежние строки в панель 560 px не влезали (SDL-метрика чуть шире GDI-оценки).
- **Справка `F1`.** `kHelpCommon` — 23 строки (история чата, `Tab`/`Shift+Tab`,
  клавиши полей, `Ctrl+Z` в поле и вне, клавиши меню), `kHelpPlayer` — 2
  строки (устаревшая `R` убрана), `kHelpDm` — 21 строка (`C`
  взять/отпустить, `R`, `Ctrl+Z`); `kHintChat` и `kHintExitMenu` обновлены.
  Тексты подобраны так, чтобы колонки влезали в панель без переноса и
  многоточия.
- **Инспектор редактора.** Приведён к правилу фокуса: `Tab`/`Shift+Tab` — поле
  (`StepInspectorField`, Shift назад), стрелки — значение (`StepInspectorValue`),
  `Enter` — применить, `Esc` — закрыть; `kInspectorHint` =
  «Tab — поле | стрелки — значение | Enter — применить | Esc — закрыть»,
  `AGENTS.md`/README говорят то же. Высота боковой панели редактора
  `kPanelHeight` 520 → 580: обёрнутые подсказки (`kEditorMouseHint`,
  `kEditorKeyHint`) больше не вылезают за рамку.
- **Документы и тесты.** `README.md` — таблица клавиш: правило фокуса, клавиши
  полей, история чата, клавиши меню, `U`/`Tab` помечены DM, формулировка
  инспектора. `tests/core_tests_ui_model.cpp`: `TestBottomHints` →
  `TestUiHint` — нет дублей в списке подсказок, у DM есть книга заклинаний,
  клавиши режимов (`spellbook`, `bestiary`, `actions`, `combat`) не протекают
  в подсказку стола.
- **Проверено живьём** (хост + клиент, снимки
  `%TEMP%\opencode\phase5\shots`): `F1` у DM и игрока влезает целиком; панели
  листа («Основное», «Снаряжение»), бестиария, книги заклинаний, условий,
  действий и сцен — подсказки без многоточия; скруглённая подсветка строки
  снаряжения (кроп 4×); лог — прямые края и верхняя рамка; меню рисуется как
  раньше; инспектор `G` переключает поле `Tab`/`Shift+Tab` и шагает значение
  стрелками, подсказка в две строки внутри рамки, последняя строка панели
  редактора больше не обрезается. Масштаб >100 % на окне 1280×720 не
  включается (`UiScaleFits`: минимум 680×720 логических при 125 % требует
  900 px по высоте).

## Фокус и клавиши (решения)

**Правило фокуса:** виджет меняется только `Tab`/`Shift+Tab`. Стрелки
(`←`/`→`/`↑`/`↓`) фокус никогда не переводят — они принадлежат
сфокусированному виджету. Фокус может быть пустым (`kNone`).

| Вид виджета | Что делают стрелки в фокусе |
|---|---|
| Текстовое поле | `←`/`→` — каретка по символам, `Ctrl+←/→` — по словам, `Home`/`End` — в начало/конец; `↑`/`↓` — ничего (однострочное) |
| Числовое поле и переключатель (лист, инспектор, условия) | любые стрелки — шаг значения, как сейчас; цифры и текст вводятся в любом месте строки |
| Список (кампании, сцены, бестиарий, книга заклинаний, состав боя, условия, действия) | `↑`/`↓`/`PgUp`/`PgDn`/колесо — выделение строки; `Enter`/`Space`/`1`–`9` — действие строки, как сейчас |
| Кнопка | стрелки игнорируются |

| Клавиша | Где | Действие |
|---|---|---|
| `Tab`/`Shift+Tab` | везде | следующий/предыдущий виджет; значение текущего фиксируется |
| `Enter` | кнопка в фокусе | активация этой кнопки |
| `Enter` | поле в фокусе | меню — `SubmitMenu()`; лист — зафиксировать и перейти к следующему полю |
| `Space` | кнопка, переключатель | активация / смена значения |
| `Esc` | поле | снять фокус, значение сохраняется; на панелях — закрыть панель (как сейчас) |
| `Delete` | текстовое поле | удалить вперёд (или выделение) |
| `Backspace` | текстовое поле | удалить назад (или выделение), `Ctrl` — слово |
| `Ctrl+A`/`C`/`X`/`V` | текстовое поле | выделить всё / копировать / вырезать / вставить (SDL clipboard в `app`) |
| `Ctrl+=`/`-`/`0` | везде | масштаб UI (перехват остаётся выше виджетов) |
| `Ctrl+Z` | поле в фокусе | undo текста; вне поля — мировый undo |
| `↑`/`↓` | чат, пустое поле | история отправленных строк (`↑` старше, `↓` к черновику) |

Что меняется относительно текущего поведения (осознанно):

- меню: `←`/`→` больше не переключают вкладки — вкладки становятся кнопками в
  цепочке `Tab` и активируются `Enter`/`Space` (клик остаётся);
- лист, условия, инспектор редактора: `↑`/`↓` больше не выбирают поле, только `Tab`;
- «два режима поля» (навигация / правка) не нужны: поле всегда редактируется,
  а стрелки в нём либо двигают каретку, либо шагают значение;
- списки сохраняют стрелки — это выделение строки внутри виджета, не фокус;
- подсказки переписываются: `core/ui_hint` (нижняя строка), справка `F1` в
  `strings.h`, таблица клавиш в `README.md`.

## Политика валидации (лист и числовые поля) — готово

`TextEdit` не знает о правилах поля: кандидата целиком после вставки или
удаления проверяет функция `core`, а `App` подставляет её через
`TextEdit::SetValidator`.

```cpp
// core/sheet_update.h: правила поля на кандидата целиком.
auto AcceptSheetCandidate(SheetField field, std::string_view candidate) -> bool;
```

- **Отказ до правки.** `TextEdit::Insert`/`Delete*` строят кандидата и
  спрашивают `Accepts(candidate)` (валидатор `std::function<bool(
  std::string_view)>`, пустой — пропускает) до `RecordUndo` и смены каретки:
  отклонённая правка не меняет текст и не пишет шаг `Ctrl+Z`. Для диапазона
  есть `DeleteRange(begin, end)`.
- **`AcceptSheetCandidate`.** Пустой кандидат разрешён всегда. Дальше лимит
  `SheetFieldTextLimit` (`kSpellSlots`/`kSpellList` — 64 байта; переключатели
  и списки снаряжения — 0 и отказ), `IsHitDiePrefix` для `kHitDie`,
  `IsDamageProfilePrefix` для `kDamage`, свободный текст (защиты, владения,
  заметки), ячейки заклинаний (`0`–`9`, `:`, `,`, `;`, пробел), id заклинания
  (`[A-Za-z0-9_-]`) и число (только цифры; `-` только первым символом у
  знаковых полей `SheetFieldBounds`). Диапазон проверяет `ParseSheetValues` на
  коммите `Enter`. Переключатели меняет `ToggleSheetFlag`.
- **Лист на `TextFieldState`.** `SheetState::edit_` — активное поле с
  валидатором своего поля (`SheetEditFromText`/`SheetTextFromEdit`/
  `SelectSheetField`/`CanEditSheetField`), `SheetText` — последний принятый
  текст. Клавиши поля идут через общий `HandleFieldKey`, ввод/IME — через
  `TextFieldState`, активное поле рисует `DrawTextField` (`ui_sheet.cpp`,
  кэш `sheet_field_cache_`), остальные — `DrawModalField`. Undo листа — стек
  `TextEdit` текущего поля: переключение поля начинает новую историю (общий
  стек `SheetText` удалён). Заблокированные поля (`SheetFieldLocked`) и
  `kMaxHp` в авто-режиме правку не принимают; `kAutoHp`/`kAbilityMode`
  переключаются `Space`/стрелками.
- **DC условий.** `conditions_dc_field_` получает валидатор
  `AcceptBoundedNumber(candidate, 0, kMaxSaveDc, false)`.
- `AppendBoundedNumber` из `core/number_input` остаётся для стрелок и не
  конфликтует с кареткой.
- **Тесты:** `TestSheetTextInput` (`AcceptSheetCandidate`, `ToggleSheetFlag`,
  `TextEdit` с валидатором: вставка в середину, отказ от `-`, удаление,
  ломающее `d12`, отказ без шага undo).
- **Живой GUI** (хост, снимки `%TEMP%\opencode\sheet-check`): вставка в
  середину «10» → «5101» с кареткой, `-` отклонён (кадр не менять), `Ctrl+Z`,
  `Ctrl+A`, «2000» + `Enter` отвергнут, «15» и `d12` сохранены, переключатель
  «Авто HP» без каретки.

## Фаза 3: кнопки (как сделано)

```
                    enter
      Idle ⇄ Hover ──press──▶ Pressed ──release внутри──▶ click
                 ▲               │
                 │  leave        │ move outside
                 └───────────────▼
                             PressedOutside ──move inside──▶ Pressed
                                   │ release вне
                                   ▼
                                 отмена
```

- **Машина** — `core/button.{h,cpp}`, без SDL: `ButtonState` с `Hover(bool)`,
  `Press(bool) -> bool` (захват), `Release(bool) -> bool` (клик только при
  «нажали внутри и отпустили внутри»), `CancelPress()`, `Focus(bool)`,
  `SetEnabled(bool)`, `Visual()`. Вид (`ButtonVisual`): `kIdle`, `kHover`,
  `kPressed`, `kPressedOutside`, `kDisabled`; приоритет в `Visual()`:
  disabled → pressed+outside → pressed → hover → idle. Фокуса в виде нет: он
  отдельный признак `Focused()` для кольца, поэтому наведение его не гасит.
- **Один источник состояния.** `App::SyncMenuButtons()` разносит по машинам
  фокус цепочки (`MenuWidgetOfFocus` в `render/menu_renderer`) и включённость
  (`MenuWidgetEnabled`: `busy` у кнопки действия, `action_enabled` у
  обновления, пустое действие у диалога версий). Вызывается из
  `SetMenuFocus`, в начале `HandleMenuMouseDown` и в кадре меню перед
  `DrawMenu`; поэтому серая кнопка не берёт захват, а кольцо рисуется из
  машины (`ButtonFocused`), без отдельных параметров.
- **Клик по `MOUSE_UP`.** `App` держит `captured_widget_`; наведение живёт в
  машинах (`SetMenuHot` → `Hover`), `MOUSE_UP` вызывает
  `ReleaseMenuCapture(x, y)`: отпускание внутри захваченного виджета →
  `PerformMenuWidget`, снаружи — отмена. `Esc` и
  `SDL_EVENT_WINDOW_FOCUS_LOST` сбрасывают захват (`ReleaseMenuCapture()`), как
  уже было для `drag_token_`/`panning_`.
- **Одна геометрия.** `MenuHitTest(layout, x, y, tab) -> MenuWidget` рядом с
  `ComputeMenuLayout`; `MenuWidget`: `kNone`, `kHostTab`, `kJoinTab`,
  `kEditorTab`, `kActionButton`, `kCampaignLine`, `kPartyLine`,
  `kUpdateAction`, `kUpdateDismiss`, `kMismatchAction`, `kMismatchClose`,
  `kCount`. Поля ввода в перечисление не входят — у них свой цикл попадания
  (`MenuFieldRect`) и I-beam. Модальны диалог версий и диалог партии
  (`party_dialog_open_`, свои кнопки — `MenuPartyDialogHitTest` и
  `DrawPartyDialog`); баннер обновления глушит клики лишь внутри своей полосы.
- **Фокус.** `kHostTab`..`kEditorTab` идут в перечислении в порядке `MenuTab`,
  поэтому индекс фокуса вкладки = `static_cast<int>(widget) - 1`, кнопка
  действия — последний виджет цепочки. Нажатие мыши на вкладку/кнопку ставит
  фокус. Клавиатурная активация не идёт через машину: `Enter`/`Space` читают
  `MenuFocusItemNow()` — вкладку переключает `SwitchMenuTab`, кнопку действия
  запускает `SubmitMenu`, кольцо фокуса берётся из `ButtonState::Focused()`.
- **Отрисовка.** `DrawButton(renderer, text, rect, label, visual, selected,
  focused)` в `render/button.h` на `shape_renderer` (`kButtonRadius`):
  idle `#0c0c12`, hover `#262632`, pressed `#1e1e28` (подпись сдвинута на
  пиксель), disabled `#323240`, активная вкладка `#6ca8ff`, рамка `#3a3a48`,
  кольцо фокуса отдельным `StrokeRoundedRect`. Палитра одна —
  `ButtonBoxFor` в `render/button.cpp`, им же пользуются плашки строк
  кампании/партии (`DrawRowHighlight` + `RowHighlightRect` — по высоте текста).
  Строки подсвечиваются только когда клик что-то делает: кампания — при двух и
  более файлах (`SelectCampaign`), партия — при расхождении версии кампании
  (`AcceptParty` иначе сразу выходит); это решает `MenuWidgetEnabled`, серая
  строка в `Visual()` даёт `kDisabled` и плашки нет. Пары
  `SDL_RenderFillRect`+`SDL_RenderRect` у вкладок, кнопки действия, кнопок
  баннера и диалога версий заменены. Полям кольцо не рисуется: их фокус — своя
  двухпиксельная рамка в `DrawTextField` (см. «Фокус поля: одна рамка вместо
  двух»).
- **Тесты** — `tests/core_tests_button.cpp` (`RunButtonTests`): клик, отмена
  уходом курсора, возврат курсора, выключенная кнопка (в том числе выключение
  во время нажатия), фокус, отмена захвата. Попадание (`MenuHitTest`) тестами
  не покрыто — оно живёт в `render` с SDL.
- **Живая проверка (31.12.2026).** Заливка кнопки действия в снимках меняется
  `#0C0C12` (idle) → `#262632` (hover) → `#1E1E28` (pressed) → обратно в
  `#0C0C12` при уводе курсора и после отпускания снаружи; вкладка
  переключается на отпускании. Кольцо фокуса видно на «Начать игру»
  (`StrokeRoundedRect` на 2 px наружу) и не гаснет при наведении — заливка
  становится hover, кольцо остаётся. Серая кнопка: во время попытки
  подключения заливка `#323240`, наведение и нажатие её не меняют, после
  неудачи она снова `#262632` под курсором. Баннер обновления (оффлайн-манифест
  `DND_UPDATE_MANIFEST` с версией 99.9.9): клик по вкладке «Игрок» под баннером
  переключает вкладку, поле адреса получает рамку фокуса, hover кнопок баннера
  `#262632`, «Позже» закрывает баннер. Снимки:
  `C:\Users\anton\AppData\Local\Temp\opencode\btn2|btn3|btn5`.

### Находки ревью и что исправлено (31.12.2026)

Первая версия фазы 3 прошла с четырьмя долгами; коммит переписан:

- **Баннер обновления был модальным для мыши** — `HandleMenuMouseDown` при
  `update.visible` выходил сразу, и пока на экране «доступна версия», мышь не
  работала ни для вкладок, ни для полей. Теперь модален только диалог версий;
  баннер глотает клики лишь внутри своей полосы, а его кнопки обрабатываются
  как раньше.
- **Два источника правды.** `Focus()`/`SetEnabled()` не вызывались, `kFocused`/
  `kDisabled` из `Visual()` были недостижимы, а `DrawMenu` подсовывал
  `kDisabled` для `busy` и отдельный `bool focused`. Теперь `SyncMenuButtons`
  разносит фокус и включённость по машинам, `kFocused`/`kDisabled` из
  перечисления убраны (фокус — отдельный признак для кольца), второй проверки
  состояния в `CaptureMenuWidget` нет.
- **Дубли палитры** (hover/pressed/active-border в `render/button.cpp` и
  `render/menu_renderer.cpp`) сведены в `ButtonBoxFor`.
- **Форматирование и tidy**: `clang-format` применён к новым файлам
  (`core/button.{h,cpp}`, `render/button.{h,cpp}`, `tests/core_tests_button.cpp`),
  `PointInRect` ушёл в анонимное пространство, клоны ветвей диалога версий и
  вложенные тернарники подписи кнопки заменены общими ветками и `ActionLabel`.
- **Документация**: `AGENTS.md` получил строки про `core/button`,
  `core/focus_order`, `core/text_field` и про клик на `MOUSE_UP`; `PLAN.md`
  §11.5 описывает итоговое устройство.

### Строки кампании и партии: подсветка только там, где клик работает (31.12.2026)

После коммита всплыл вопрос: почему строки «Кампания: …» и «Партия: …»
подсвечиваются при наведении. Подсветка — наследие того же коммита (строки
стали виджетами `kCampaignLine`/`kPartyLine`), но она обещала больше, чем есть:

- `kPartyLine` → `AcceptParty()`, а тот сразу выходит, пока `party_mismatch_`
  (чужая версия кампании) не выставлен. В обычной партии строка кликабельности
  не имеет, хотя подсвечивалась. С 01.01.2027 при расхождении клик открывает
  диалог выбора (`OpenPartyDialog`), см. «Диалог партии от другой версии
  кампании».
- `kCampaignLine` → `SelectCampaign(1)`: при единственном файле листать некуда.
- Прямоугольник строки партии был 44 px и накрывал подсказку «N — новая
  партия | R — сбросить…», рамка выглядела выше текста.

Теперь включённость строк идёт через `MenuWidgetEnabled` (кампания — больше
одного файла, партия — только расхождение версии), а плашка рисуется
`RowHighlightRect` по измеренной высоте текста; попадание остаётся на всей
строке. Проверено на живом GUI: два файла кампании — плашка есть, один файл —
нет; партия без расхождения — плашки нет.

### Фокус поля: одна рамка вместо двух (31.12.2026)

Жалоба по снимку: у поля ввода в углах фокусной рамки видны тёмные пиксели.
Причина — фокус рисовался дважды поверх одной геометрии:

- само поле красило рамку в `#6ca8ff` (1 px, радиус 6) — `DrawTextField`;
- `DrawMenu` дополнительно рисовал кольцо `StrokeRoundedRect` на 2 px наружу
  (радиус 8) тем же цветом.

На прямых участках это давало тройную линию (в снимке три строки `#6CA8FF`), а
на дуге угла две полупрозрачные кромки шли рядом: покрытие каждой ~0.3–0.5, в
сумме меньше единицы, и между ними просвечивал фон (`0F1219`, `23324C`,
`4A71AB` в пикселях). Отсюда «тёмные пиксели».

Как теперь:

- **Одна рамка.** `DrawTextField` в фокусе рисует заливку и рамку в 2 px
  (`StrokeRoundedRect(rect, kFieldRadius, 2 * kShapeBorder, border_focused)`).
  Два пикселя дают на дуге пиксели с полным покрытием — угол не выщерблен;
  однопиксельная дуга принципиально не имеет таких пикселей, поэтому тонкая
  линия в углу всегда чуть тусклее прямой.
- **`DrawMenu` больше не знает про фокус.** Параметр `focus` убран из
  `DrawMenu`: кнопки берут фокус из `ButtonState::Focused()`, поля — из
  `TextFieldState::focused`. Второго источника состояния в отрисовке нет.
- **Чат** идёт тем же `DrawTextField` и получает ту же двухпиксельную рамку;
  кольца вокруг него не было и раньше.

Проверено на живом GUI: верхняя грань поля — две строки `#6CA8FF`, угол — одна
непрерывная дуга без тёмных пикселей внутри линии; без фокуса рамка прежняя
(1 px `#3A3A48`). Снимки: `%TEMP%\opencode\field1|field2`.


### Диалог выхода: две кнопки вместо подсказки (31.12.2026)

- **Модель** — `core/exit_dialog.{h,cpp}`: `ExitDialogButton` (`kExit`, `kStay`,
  `kNone`), `ExitDialogState` с двумя `ButtonState` и фокусом. Без SDL, поэтому
  переходы проверяются `TestExitDialog` в `tests/core_tests_button.cpp`.
  `Open()` сбрасывает нажатия и ставит фокус на «Выйти в меню» — `Enter` без
  смены фокуса по-прежнему выходит; `Cancel()` (он же `CancelPress`) снимает
  захват; `CycleFocus()` — `Tab`/`Shift+Tab` ходит по кругу между двумя
  кнопками (стрелки фокус не переводят — общее правило виджетов); `Hover`,
  `Press`, `Release` повторяют машину кнопок меню (клик — нажатие и отпускание
  внутри одной кнопки, `kNone` мимо).
- **Геометрия** — `ComputeExitDialogLayout(renderer, text, is_host)` и
  `ExitDialogHitTest` в `render/ui_overlay.cpp` (объявлены в
  `render/ui_renderer.h`): одна раскладка для отрисовки и попадания мыши;
  панель `min(560, ширина−40)`, ряд из двух кнопок высотой 40 px с зазором
  12 px занимает место бывшей строки подсказки. `DrawExitToMenuPanel` получает
  `const ExitDialogState&` и рисует кнопки через `DrawButton` (вид и кольцо
  фокуса — из машин, как в меню).
- **App** — `OpenExitDialog`/`CloseExitDialog`, `HandleExitDialogKeyDown`
  (`Tab` — фокус, `Enter`/`KP_Enter`/`Space` — нажать кнопку в фокусе, `Esc`
  — закрыть), мышь (`MOUSE_DOWN` ставит фокус на кнопку и захватывает жест,
  `MOUSE_UP` активирует после `Release`, движение обновляет hover,
  `WINDOW_FOCUS_LOST` снимает захват). Пока `exit_confirm_active_`, события
  по-прежнему не доходят до стола. `Esc` без активного режима открывает
  диалог через `OpenExitDialog()`, `ExitToMenu()` закрывает его.
- Строки: `kExitMenuExit` = «Выйти в меню», `kExitMenuStay` = «Остаться»;
  `kExitMenuHint` удалена. Проверено на живом GUI: фокус на «Выйти в меню»,
  `Tab` переводит на «Остаться», `Esc` закрывает, `Enter` без смены фокуса
  возвращает в меню, hover и клик по «Остаться» закрывают диалог, клик по
  «Выйти в меню» — в меню.

### Диалог партии от другой версии кампании (01.01.2027)

Клик по строке партии при `party_mismatch_` больше не принимает партию молча
(раньше `PerformMenuWidget(kPartyLine)` звал `AcceptParty()`, а `A`/`N` из
меню делали то же без выбора). Теперь он открывает модальный диалог с двумя
кнопками, по образцу диалога выхода:

- **Модель** — `core/party_dialog.{h,cpp}`: `PartyDialogButton` (`kAccept`,
  `kNewParty`, `kNone`), `PartyDialogState` с двумя `ButtonState` и фокусом.
  `Open()` ставит фокус на «Принять» (Enter без смены фокуса продолжает
  партию), `Cancel()` снимает захват, `CycleFocus()` — `Tab`/`Shift+Tab` по
  кругу, `SetFocus`/`Focused`/`Hover`/`Press`/`Release`/`CancelPress`/`Button`
  повторяют машину кнопок меню. Без SDL; `TestPartyDialog` в
  `tests/core_tests_button.cpp`.
- **Геометрия и отрисовка** — `ComputeMenuLayout` добавила
  `party_dialog_panel`/`party_accept_button`/`party_new_button` (панель 560×220
  по центру окна, ряд из двух кнопок 40 px), попадание —
  `MenuPartyDialogHitTest` (объявлена в `menu_renderer.h`), отрисовка —
  `DrawPartyDialog` в `menu_renderer.cpp` (заголовок, пояснение, подсказка
  клавиш, кнопки через `DrawButton` по машинам диалога). `DrawMenu` получил
  параметр `const PartyDialogState* party_dialog` (`nullptr` — закрыт).
- **App** — `party_dialog_state_`/`party_dialog_open_`, `OpenPartyDialog(focus)`
  (только при `party_mismatch_` и не в игре), `ClosePartyDialog`,
  `ActivatePartyDialog` («Принять» → `AcceptParty()`, «Начать новую» →
  `StartNewParty()`), `HandlePartyDialogKeyDown` (`Tab` — фокус, `Esc` —
  закрыть, `Enter`/`KP_Enter`/`Space` — кнопка в фокусе). Пока диалог открыт,
  клавиши и поля меню не работают (`HandleMenuKeyDown`,
  `HandleMenuTextInput`, `ActiveTextField`), мышь обрабатывает только кнопки
  диалога (`HandleMenuMouseDown/Motion/Up`), `WINDOW_FOCUS_LOST` снимает
  захват (`CancelPress`). `A`/`N` в меню при расхождении открывают диалог с
  фокусом на соответствующей кнопке; если `party_mismatch_` пропал (приняли,
  начали новую, сменили кампанию), диалог закрывается в кадре меню.
  `StartNewParty()`/`AcceptParty()` закрывают диалог сами.
- Строки: `kPartyDialogTitle`, `kPartyDialogBody`, `kPartyDialogAccept`
  («Принять»), `kPartyDialogNew` («Начать новую»), `kPartyDialogHint`;
  `kPartyMismatchHint`/`kPartyMismatchBlocked`/`kPartyNeedsDecision` теперь
  говорят про диалог, а не про клавиши A/N.
- Живой GUI (01.01.2027): клик по строке партии с чужим отпечатком открывает
  диалог с кольцом на «Принять»; `Tab` переводит кольцо на «Начать новую»;
  клик по «Принять» закрывает диалог, статус «Партия принята», строка партии
  снова «продолжение». Снимки: `.build/guitest/shot_dialog.png`,
  `shot_dialog_tab.png`, `shot_accepted.png` (временная папка удалена).

## SDF-скругления: как именно

Фаза 0 сделана; детали вынесены в [[wiki/concepts/sdf-rounded-shapes]].

Коротко: контракт один (`FillRoundedRect`, `StrokeRoundedRect`,
`FillRoundedShadow`, `DrawPanelBox` в `render/shape_renderer.h`), а реализаций
две, с отступлением **шейдер → запечённый тайл → прямоугольник**. По умолчанию
работают запечённые SDF-тайлы (d3d11: альфа считается на CPU один раз,
растягивается `SDL_RenderTexture9Grid`); `--gpu-ui` поднимает рендерер `gpu`
(Vulkan) и рисует те же фигуры фрагментным SDF-шейдером со сглаживанием по
`fwidth`. Радиусы: `kPanelRadius=10`, `kFieldRadius=6`, `kButtonRadius=8`,
`kChipRadius=4`, `kShadowSpread=8`.

## §11.12: автодополнение команд чата (готово)

Пока строка чата начинается с `/`, вплотную над полем ввода рисуется список
доступных команд по алфавиту: имя и короткое назначение, до
`kChatSuggestVisibleRows` (6) строк, окно следует за выбором (`FollowRow`),
выбранная строка подсвечена плашкой `FillRoundedRect` с `kChipRadius`, внизу —
подсказка клавиш (`kSuggestHint`). Верх рамки поля даёт `ChatInputTop` —
та же раскладка `ComputeLogPanelMetrics`, что у `DrawLogPanel` (`field_top`),
поэтому список стоит над полем, а не над всей панелью лога. С 01.01.2027
`ChatInputTop`/`ChatInputBounds`/`ChatFieldRect` принимают подсказку
(`BottomHintText()`), как и `DrawLogPanel`, а `ComputeLogPanelMetrics` меряет
число строк подсказки и при активном наборе (не меньше одной): панель лога не
меняет высоту при открытии строки ввода (раньше `typing` форсировал одну
строку, и при двухстрочной подсказке панель прыгала). С 02.01.2027
`LogPanelMetrics::max_text_width` — внутренняя ширина панели
(`window_width − 2 × kPadding`) минус место под полосу прокрутки лога
(`kScrollbarWidth + 4`): прежний лишний вычет 160 px сжимал подсказку сильнее
самой панели, и на узком окне она занимала лишние строки. Той же шириной
меряются строки лога, поле чата (`ChatFieldRect`) и число строк подсказки для
высоты панели.

- **Один список имён.** `core/chat_suggest` (без SDL): `ChatCommandInfo{name,
  kind, dm_only, has_args, alias}`, `ChatCommands()` (29 имён по алфавиту —
  в этом порядке и строки подсказки), `ChatCommandName(kind, alternative)`
  (`alias` отличает синоним `/longrest` от основного `/rest`, чтобы основное
  имя не зависело от алфавитного порядка; `alternative` 1 — второе имя).
  `ParseChatCommand` берёт имена оттуда же (локальная `name_of`), поэтому
  подсказка и разбор не расходятся; `TestChatSuggest` проверяет, что каждое имя
  таблицы разбирается в свой вид. Русские назначения — не в ядре:
  `strings.h` (`kSuggest*`) + `ChatSuggestPurpose(name)` в `app_text.h`.
- **`ChatSuggest`** держит текст, роль, список индексов совпадений, выбор и
  первую строку окна. `Update(text, is_dm)` рано выходит, если текст **и роль**
  не изменились (иначе смена роли не пересобирала список — на этом упали
  4 проверки первого прогона); подбор по префиксу без учёта регистра
  (`PlayerNameKey`), без ведущего `/` или без совпадений список закрыт.
  `Accept(out)` пишет имя (с пробелом, если `has_args`) и ставит `dismissed_`,
  чтобы повторный `Enter` отправлял команду, а не подставлял её снова; `Close()`
  закрывает до следующей правки текста.
- **Роли.** Только DM: `/map`, `/kick`, `/scene`, `/aoe`, `/owner`, `/rename`,
  `/xp`, `/rest`, `/longrest`, `/time`, `/fall`, `/stabilize`, `/reveal`,
  `/unreveal`, `/check`. Игрок видит `/roll`, `/claim`, `/ping`, `/cast`,
  `/light`, `/equip`, `/unequip`, `/armor`, `/shield`, `/portrait`, `/damage`,
  `/heal`, `/maxhp`, `/deathsave`.
- **Ввод** (`App::HandleKeyDown`, `HandleChatSuggestKey`, `RefreshChatSuggest`):
  подсказка перехватывает `Enter` (подстановка, поле остаётся активным,
  `chat_.Field().edit.SetText` + `ClearComposition` + `Touch`) и `Esc` (закрывает
  только список), `↑`/`↓` листают список до `HandleChatHistoryKey` — история
  остаётся для пустого поля. `RefreshChatSuggest` зовётся после `Open`,
  `OpenWith`, `Append`, `HandleFieldKey` и `HandleChatHistoryKey`.
- **Проверено живьём:** хост — `/` даёт список из 6 строк, `/re` сужает до
  `/rename`, `/rest`, `/reveal`, `↓` переводит подсветку на `/rest`, `Enter`
  подставляет `/rest` и закрывает список, набор `zz` список не открывает; `Esc`
  при открытом списке закрывает только список. Клиент (копия `.exe` в отдельной
  папке — лок мьютекса держит один экземпляр на папку) — `/` показывает список
  без `/kick`, `/owner`, `/scene`, `/xp`, `/aoe`, `/map`; `/k` списка не даёт.

## §11.13: скроллбары в панелях (готово)

Панели, которые листаются колесом и клавишами, показывают полосу прокрутки
справа внутри своей рамки: видно, что список длиннее окна и где он находится.

- **Одна геометрия — `core/scrollbar`.** `ScrollbarMetrics{visible, total,
  window, offset, max_offset, track_x/y/w/h, thumb_y/h}` и
  `ComputeScrollbar(total, window, offset, track_x, track_y, track_w, track_h,
  min_thumb = kScrollbarMinThumb)` (24 px): высота бегунка — доля окна (не
  меньше минимума), позиция — доля `offset` от `max_offset`. `offset` — первая
  видимая строка сверху; лог и журнал (`LogScroll`) держат отступ от свежих
  строк, перевод — `max_offset - offset` (`LogScroll::SetOffset`).
  `total <= window` → `visible = false`, полоса не рисуется. `ScrollbarHitTest`
  (`kNone`/`kTrack`/`kThumb`, сначала бегунок), `ScrollbarOffsetForY(bar, y)` —
  центр бегунка встаёт под курсор. Толщина `kScrollbarWidth` = 8.
- **Окно и выбор.** `core/navigation`: `CenterWindow(row, count, visible)`,
  `FollowWindow(row, count, visible)`, `ClampRowToWindow(row, first, count,
  visible)` — клавиши, колесо и перетаскивание водят один `first_row`/`offset`,
  выбор не уезжает из окна.
- **Отрисовка.** `DrawScrollbar(renderer, bar)` (`render/ui_scrollbar.cpp`) —
  дорожка и бегунок на `FillRoundedRect` с радиусом `track_w / 2`. Каждая
  функция панели отдаёт наружу свои `ScrollbarMetrics` (новый выходной
  параметр у `DrawLogPanel`, `DrawLogHistoryPanel`, `DrawBestiaryPanel`,
  `DrawSpellbookPanel`, `DrawConditionsPanel`, `DrawScenesPanel`,
  `DrawCombatPanel`; у листа — `SheetEquipScrollbars{weapons, armors}`), и `App`
  проверяет попадание по той же копии. Панели больше не центрируют окно сами —
  `first_row` приходит из `App`.
- **Мышь в `App`.** `ScrollbarTarget` (`kNone`, `kLog`, `kHistory`,
  `kBestiary`, `kSpellbook`, `kConditions`, `kCombat`, `kScenes`,
  `kEditorScenes`, `kSheetWeapons`, `kSheetArmors`), `scrollbar_drag_`,
  `scrollbar_grab_dy_`. `HandleScrollbarMouseDown` → `TryGrabScrollbar`:
  клик по дорожке сразу перескакивает к точке и захватывает бегунок; drag
  (`HandleScrollbarMouseMotion`) ставит центр бегунка под курсор;
  `MOUSE_UP` и `WINDOW_FOCUS_LOST` снимают захват (`CancelScrollbarDrag`), как
  `captured_widget_` в меню. Общий разбор стоит в начале `HandleEvent` (после
  перевода координат), поэтому клик по полосе не выбирает строку и не тащит
  токен; при активном чате полоса не перехватывает мышь.
- **Панели:** лог, журнал `F3`, бестиарий `B`, книга заклинаний `U`, условия
  `K` (левая колонка палитры из 16 строк при окне 8), сцены игры и редактора,
  списки снаряжения листа (`L`), состав боя `Shift+T`. Колесо теперь листает и
  там, где его раньше не было (условия, состав боя, сцены, редактор).
- **Проверка:** `TestScrollbar` в `tests/core_tests_ui_model.cpp` — весь список
  (полосы нет), одна страница, середина, конец, попадание, `ScrollbarOffsetForY`,
  пересчёт при смене высоты окна и размера списка; плюс `SetOffset` в
  `TestLogScroll` и `CenterWindow`/`FollowWindow`/`ClampRowToWindow`. Живой GUI
  (хост + клиент + редактор): бегунок виден и двигается колесом,
  перетаскиванием и кликом по дорожке в логе (хост и клиент), бестиарии
  (17 монстров при окне 9), состояниях, сценах игры и редактора, снаряжении
  листа и составе боя; короткий список (книга заклинаний без заклинаний)
  полосы не рисует. Протокол и форматы не тронуты.

## §11.15: подсказка команд и выбор поля листа мышью (готово)

Две дыры живого окна, формат и протокол не тронуты.

- **Полоса в подсказке автодополнения чата.** `DrawChatSuggestPanel`
  (`render/ui_chat.cpp`) получил выходной `ScrollbarMetrics* scrollbar`:
  геометрия `ComputeScrollbar(entries.size(), kChatSuggestVisibleRows,
  first, x + width - kPanelPadding - kScrollbarWidth, cursor_y,
  kScrollbarWidth, visible * line_height - 2)`. При `total >
  kChatSuggestVisibleRows` панель шириной растёт на `kScrollbarWidth + 4`,
  полоса рисуется после строк. У `ChatSuggest` (`core/chat_suggest`) появились
  `Scroll(int)` (колесо: `ScrollWindow` + `ClampRowToWindow`) и
  `SetFirstRow(std::size_t)` (перетаскивание: кламп и сохранение выбора в
  окне). В `App` — `ScrollbarTarget::kChatSuggest = 11`,
  `chat_suggest_scrollbar_`, ветки `ScrollbarOf`/`ApplyScrollbarOffset`;
  `HandleScrollbarMouseDown` при активном чате пускает в `TryGrabScrollbar`
  только открытую подсказку, общий разбор колеса при открытой подсказке зовёт
  `chat_suggest_.Scroll(...)`.
- **Геометрия листа — `core/sheet_layout`.** `SheetRect`, `SheetPanelLayout`
  (`ComputeSheetPanelLayout`: панель, `grid_row`/`column`, `wide_row`),
  `SheetFieldRect`/`SheetFieldAt` (попадание мышью), `SheetSpellsLayout`/
  `ComputeSheetSpellsLayout` (высота строки текста и число известных
  заклинаний сдвигают поле id вниз), `SheetEquipLayout`/`ComputeSheetEquipLayout`
  и `SheetEquipRowAt` (две колонки списков: `kEquipmentVisibleRows` строк).
  Вынесено в `dnd_core`, а не в `render`: `core_tests` линкуется только с
  `dnd_core`, одна геометрия для `DrawSheetPanel` и попадания важнее места.
  `render/ui_sheet.cpp` берёт прямоугольники, подписи и константы оттуда же.
- **Мышь в листе (`App::HandleSheetMouseDown`/`HandleSheetMouseMotion`).**
  `SheetFieldAt` даёт поле и прямоугольник: клик выбирает поле
  (`SelectSheetField`) и ставит каретку — `PlaceSheetCaret` (каретка по
  `CaretByteAt` из `render/text_field`, двойной клик — `SelectWordAt`,
  `Shift+клик` — `PlaceCaret(extend)`, drag тянет выделение через
  `sheet_field_dragging_`). Клик по строке снаряжения выбирает колонку и
  строку (`FollowRow`), строку каталога каретку снимает. Клик мимо поля ничего
  не делает и фокус не сбрасывает. В просмотре (`read_only_`) клик по панели
  листает страницы (`NextSheetPage`), строки снаряжения тоже выбираются.
  Фокусная строка поля рисуется `DrawTextField` (2 px рамка, каретка,
  выделение — `kFieldSelection`). Захват сбрасывают `CloseSheet`/`OpenSheet` и
  `WINDOW_FOCUS_LOST`.
- **Тесты.** `TestSheetLayout` (`tests/core_tests_sheet.cpp`): центр каждого
  поля каждой страницы попадает в себя, границы и промахи (левее, выше
  метки, заголовок, вне панели), сдвиг поля id от числа заклинаний, строки
  снаряжения и окно `kEquipmentVisibleRows`. `TestChatSuggest` дополнен
  геометрией полосы (полный список — видна, короткий — нет) и клампами
  `SetFirstRow`/`Scroll`.
- **Проверка:** `ctest` 2/2; `clang-tidy` — в новых файлах чисто; живой GUI
  (хост): `/` даёт 6 строк и полосу справа, колесо и перетаскивание двигают
  список (`/aoe`… → `/check`… → `/heal`…), короткий список полосы не имеет;
  клиент (`--connect`): `/` без DM-команд, полоса есть. В листе клик по «КД»
  ставит фокус и каретку, двойной клик выделяет «15» (тип «17» заменяет),
  `Enter` сохраняет; клик по строке «Кинжал» и по «Кожаный доспех» выбирает
  строки своих колонок.

## §11.16: общий виджет поля и ширина подсказки команд (готово)

- **Фиксированная ширина подсказки чата.** `DrawChatSuggestPanel`
  (`render/ui_chat.cpp`) считает `content_width` по всем `entries` списка
  (имя + 12 + назначение) и строке подсказки `strings::kSuggestHint`, а не по
  видимым строкам, поэтому прокрутка не меняет ширину и строки не
  обрезаются; кламп по `max_width` остаётся, многоточие — только у реально
  не влезающих.
- **Один виджет поля на все окна.** `render/text_field.{h,cpp}`:
  `TextFieldWidgetOptions{hovered, password, label, label_offset, placeholder}`
  и `DrawFieldWidget(renderer, text, cache, rect, field, value, now, options)`.
  Виджет сам собирает `TextFieldView` (фокус, hover, прокрутка каретки,
  мигание, IME, маска пароля); `field == nullptr` рисует поле только для
  показа значения. `TextFieldView::label_offset` (24 по умолчанию, 20 у
  листа) задаёт расстояние до подписи над рамкой. Через виджет рисуют меню,
  чат, лист персонажа, условия, журнал `F3`, сцены и поля редактора
  (переименование токена и сцены, фон карты). `DrawModalField`
  (`render/ui_common.h`) и `FieldDisplayText` (`app_text.h`) удалены.
- **Hover в листе.** `DrawSheetPanel` принимает
  `std::optional<SheetField> hovered`; `App::HandleSheetMouseMotion` всегда
  обновляет `mouse_x_`/`mouse_y_`, ищет поле через `SheetFieldAt`, ставит
  I-beam (`UpdateTextCursor`) только над редактируемым полем
  (`SheetFieldEditable`) и при перетаскивании двигает каретку. Фокус ярче
  наведения (`#6ca8ff` против `#5a5a72`), поэтому у активного поля hover не
  виден — так и задумано.
- **Hover остальных полей.** `DrawLogPanel`, `DrawLogHistoryPanel`,
  `DrawScenesPanel`, `DrawEditorPanel`, `DrawConditionsPanel` получают
  `TextFieldState*`/`TextFieldCache&`/`now` (и `hovered` — по
  `ChatInputBounds`/`LogHistorySearchBounds`). В `Iterate` курсор больше не
  сбрасывается вслепую: I-beam — над полем листа, чата или поиска журнала
  (в редакторе — над полем листа). Поля условий, журнала, сцен и редактора
  при входе в правку зовут `Focus(NowSeconds())`, при выходе — `Blur()`.
  В `MOUSE_MOTION` координаты обновляются и при активном чате/журнале.
- **Проверка:** `ctest` 2/2; живой GUI — в листе рамка «КД»/«Скорость»
  светлеет до `#5A5A72` и возвращается к `#3A3A48` при уходе курсора; подсказка
  чата при прокрутке держит ту же ширину (x 22..460); поля `T` (условия),
  `F3` (поиск), `R` (сцена) и `M` (фон) показывают рамку фокуса. Форматы и
  протокол не менялись.

## §11.18: левая колонка, бегущая строка и закрытие по клику (готово)

- **Панели слева не уходят под чат.** `LogPanelTop` (`render/ui_log.cpp`)
  считает верх нижней панели той же метрикой, что `DrawLogPanel`, без
  отрисовки. `App::Iterate` до панелей берёт эту границу и передаёт
  `max_panel_height` в `DrawTokenPanel` и `DrawPlayersPanel`; обе панели
  режут содержимое клипом и рисуют вертикальную полосу, если не вместились.
  Карточка токена листается в пикселях (подсказки в ней переносятся),
  список игроков — построчно; колесо над панелью листает её, а не карту.
  `ScrollbarTarget::kTokenPanel = 13`, `kPlayersPanel = 14`; `PlayerRowAt`
  получает `first_row`/`visible_rows`, `core/scrollbar` — `VisibleRowsInHeight`.
- **Бегущая строка вместо многоточия.** `TextRenderer::Draw` при
  переполнении клипуется по `max_width` (пересечение с внешним клипом) и
  никогда не добавляет «...». Записи вызовов текущего и прошлого кадра
  сопоставляются по номеру `Draw`; `App::Iterate` каждый кадр зовёт
  `SetMouse(mouse_x_, mouse_y_, NowSeconds())`. Пока курсор над обрезанной
  строкой, `MarqueeShift(overflow, elapsed)` (`core/marquee`, 40 px/с, пауза
  1 с на краях) сдвигает текст влево-вправо; уход курсора сбрасывает
  движение. Поля ввода по-прежнему прокручиваются кареткой.
- **Клик мимо закрывает `F1` и лист.** `HelpPanelBounds` (`ui_overlay.cpp`)
  экспортирует общую с `ComputeHelpPanelLayout` геометрию; левый клик вне
  неё закрывает справку, клик внутри — ничего не делает. В
  `HandleSheetMouseDown` левый клик вне `ComputeSheetPanelLayout` вызывает
  `CloseSheet()` без сохранения правок (как `Esc`).
- **Тесты и проверка:** `TestMarquee` (пауза, ход вперёд, возврат, цикл,
  нулевое переполнение) и `VisibleRowsInHeight` в `TestScrollbar`
  (`tests/core_tests_ui_model.cpp`); `ctest` 2/2. Живой GUI (хост и клиент):
  длинное сообщение лога и строка «Состояния» бегут под курсором; при
  сжатом окне карточка токена обрезана по границе лога, полоса листает
  содержимое колесом и перетаскиванием; девять игроков показываются окном с
  полосой; клик мимо `F1` и листа закрывает панель, клик внутри — нет.
  Форматы и протокол не менялись.

## Риски и подводные камни (закрыто 31.12.2026)

Проверка §11.9 `PLAN.md`: правок кода не потребовалось — риски закрыты
фазами 0–5 и §11.8, у масштаба добавлена проверка снимками.

- **Метрики текста — закрыто.** `TextFieldCache` (`render/text_field`) хранит
  x каждой границы code point и пересчитывается только при смене текста;
  кэши живут в `App` (`menu_field_caches_`, `chat_field_cache_`,
  `sheet_field_cache_`). `MeasureTextField` зовёт `Measure` по разу на символ
  только при смене текста, не в кадре; прочие `Measure` в отрисовке — по
  одной строке.
- **Обрезка — закрыто.** `DrawTextField` ставит `SDL_SetRenderClipRect` на
  внутренний прямоугольник и зовёт `TextRenderer::Draw` без `max_width`
  (многоточия нет), а сдвиг строки задаёт `scroll_x`. `Draw` с
  `max_width > 0` не менялся — на нём держатся панели.
- **Маска пароля — принято.** Звёздочек по числу code point
  (`CountCodePoints`), не байт; единственное видимое изменение поведения вне
  новых фич (фаза 2).
- **Валидация vs вставка в середину — закрыто §11.8.** Кандидата целиком
  проверяет `AcceptSheetCandidate` до правки, диапазон — на коммите
  `ParseSheetValues`; без неё вставка в середину давала бы `1-2`, `--5`.
- **Смена привычки — закрыто.** `←`/`→` у вкладок меню и `↑`/`↓` у полей
  листа/условий убраны вместе с обновлением `core/ui_hint`, справки `F1` и
  `README.md`; тесты `ui_hint` — `TestUiHint`.
- **Один виджет фокуса на экран — закрыто.** `core/focus_order`
  (`NextFocusIndex`, `kNoFocus`), цепочка `MenuFocusChain` меню и
  `ExitDialogState::CycleFocus`; `Tab`/`Shift+Tab` в меню, листе, инспекторе
  редактора и диалоге выхода. Списки оставили стрелки как выбор строки
  внутри одного виджета — они по-прежнему достижимы с клавиатуры.
- **Масштаб 125% — проверено снимком, включая 200%.** 9-grid-углы рисуются в
  логическом разрешении, растягивает их вывод (`SDL_SetRenderLogicalPresentation`,
  LINEAR при масштабе > 100 %). На 125 % и 200 % дуги и рамки целые; на 125 %
  края чуть мягче (апскейл 1.25×, как и у текста), на 200 % ровная сетка
  2×2. Снимки: `%TEMP%\opencode\scale_risk` — меню 1600×1000 при 125 % и
  1360×1440 при 200 %, игра (хост) и справка `F1` на 125 %, игра на 200 %.
  Меньше 850×900 (125 %) и 1360×1440 (200 %) масштаб не включается
  (`UiScaleFits`).
- **IME — закрыто в фазе 4.** `SDL_EVENT_TEXT_EDITING` → `HandleTextEditing`,
  композиция в `TextFieldState::composition`, `SDL_SetTextInputArea` под поле;
  живьём не проверялось — в системе нет IME.
- **Формат данных.** Ни одна фаза не трогает `Command`/`Event`/`Snapshot`,
  значит версии не бампаются и `TestReadsPreviousVersions` не затрагивается.

## Проверка (гейты)

Для каждой фазы: `.\build.bat -p debug` → `ctest --test-dir .build/debug
--output-on-failure` (100%) → `.\build.bat -t` (0 находок в новых файлах).
Для фаз 0–3 обязательны снимки живого GUI (AGENTS: клиентская область,
хост + клиент, сценарий пройден):

1. меню: поле с выделением, каретка в середине, `Shift+клик`, двойной клик по слову;
2. меню: кнопка idle/hover/pressed/pressed-outside/disabled/фокус;
3. чат: ввод с кареткой, `Ctrl+A`/`Ctrl+C`, длинная строка со скроллом;
4. лист: правка поля с кареткой, отказ недопустимого кандидата;
5. скругления: панели листа/бестиария/сцен и поля при 100% и 200%;
6. масштаб: снимок тех же кадров после `Ctrl+=`;
7. фокус: `Tab`/`Shift+Tab` обходит поля, вкладки и кнопку действия; стрелки в
   поле двигают каретку и фокус не меняют.

## Что не входит

- многострочные поля и перенос по словам в вводе;
- richtext/разметка в логе;
- undo внутри поля как отдельный стек (только в фазе 4, поверх `TextEdit`);
- переделка модальных панелей на кнопки;
- SDF-обводки токенов/сетки (можно позже на том же `ShapeRenderer`).

## Связанное

- [[entities/render]] — состав `src/render`, где живут новые TU;
- [[entities/app]] — `src/app` и `app_text_input.cpp` в его составе;
- [[entities/tests]] — как добавлять новые тестовые TU;
- [[concepts/file-decomposition]] — правило «явные списки в CMakeLists, один домен = один TU».
