---
title: Слой приложения (App)
tags: [app, sdl, ui]
sourceRefs: [src/app/app.h, src/app/app_text.h, src/app/strings.h, src/app/app_lifecycle.cpp, src/app/app_events.cpp, src/app/app_menu.cpp, src/app/app_chat.cpp, src/app/app_sheet.cpp, src/app/app_panels.cpp, src/app/app_ui.cpp, src/core/text_field.h, src/core/chat_history.h, src/core/chat_suggest.h, src/core/scrollbar.h, src/core/sheet_layout.h, src/core/navigation.h, src/core/button.h, src/core/exit_dialog.h, src/core/party_dialog.h, src/app/app_party.cpp]
lastReviewed: 2027-01-01
---

# Слой приложения (App)

`src/app` — единственное место с SDL-окнами и вводом. `App` держит окно, рендерер, меню Host/Join, шрифт, `GameServer` (host) или `NetClient`, и переводит события SDL в команды/функции core.

Рендерер создаётся в `app_lifecycle.cpp`: без флага — драйвер по умолчанию (d3d11), с `--gpu-ui` — `gpu` на Vulkan с тихим откатом; сразу после создания поднимается SDF-шейдер скруглений ([[concepts/sdf-rounded-shapes]]), а `Shutdown` зовёт `ReleaseShapeTextures()` до `SDL_DestroyRenderer`.

## Состав (после фаз 3 и 7 декомпозиции)

- `app.h` — публичный API `App` (не режется). Фаза 7 добавила композиции полей: `EditorState` (30), `UpdateState` (3), `SheetState` (10: поля листа + `TextFieldState edit_` активного поля) и члены `editor_state_`/`update_state_`/`sheet_state_`.
- 13 TU по доменам: `app_lifecycle`, `app_events`, `app_editor`, `app_editor_map`, `app_menu`, `app_sheet`, `app_panels`, `app_chat`, `app_net`, `app_session_log`, `app_campaign_save`, `app_party`, `app_ui`.
- `app_text.h` — общие inline-хелперы домена (без `namespace dnd`: TU оборачивает include): `PointInside`, `NowSeconds`. Числовой ввод оттуда убран в `core/number_input`, ввод листа — в `core/sheet_update` (фаза 7b).
- `strings.h` — все русские строки игрока.
- Поля с кареткой: `menu_focus_` (индекс в `MenuFocusChain`), кэши метрик `menu_field_caches_`/`chat_field_cache_`/`sheet_field_cache_`, курсоры `text_cursor_`/`arrow_cursor_`, захват `menu_field_dragging_`. Состояние самого поля (`TextFieldState`) — в `core/text_field`; им же живут поля редактора (`scene_edit_field_`, `token_edit_field_`, `background_field_`), условий (`conditions_dc_field_`, `conditions_custom_field_`), поиска `F3` (`history_query_field_`) и активное поле листа (`sheet_state_.edit_`, валидатор `AcceptSheetCandidate`, undo — стек `TextEdit` этого поля). `ActiveTextField`/`HandleTextEditing` принимают композицию IME, `FieldDisplayText` (`app_text.h`) отдаёт панелям текст вместе с составом. История чата — `chat_history_` (`core/chat_history`), `HandleChatHistoryKey`. Автодополнение команд чата (§11.12) — `chat_suggest_` (`core/chat_suggest`), `RefreshChatSuggest` (зовётся после правки текста, открытия чата и листания истории), `HandleChatSuggestKey` (`↑`/`↓` до истории), перехват `Enter`/`Esc` в `HandleKeyDown`; с §11.17 — `SelectChatSuggestUnderCursor` (строка под курсором становится выбором `ChatSuggest::Selected`; зовётся на движении мыши и после колеса, отдельного hover-состояния нет), `ChatSuggestView`/`AcceptChatSuggest`/`HandleChatSuggestClick` (клик по строке выбирает её и подставляет команду), `HandleChatMouseDown` (клик мимо открытой подсказки закрывает её, как Esc; при закрытой подсказке клик мимо `ChatInputBounds` закрывает чат, тоже как Esc); в листе `SheetState::scroll_` и `sheet_page_scrollbar_` (`ScrollbarTarget::kSheetPage`), `SelectSheetField` сбрасывает прокрутку при смене страницы и зовёт `ScrollSheetToField`, `ClampSheetScroll` держит её в `SheetMaxScroll`; назначения команд — `ChatSuggestPurpose` в `app_text.h` + `kSuggest*` в `strings.h`. Детали — [[concepts/ui-input-widgets]].
- Кнопки меню (этап 11.5): массив `menu_buttons_` (`ButtonState` на каждый `MenuWidget`) — единственный источник вида; `App::SyncMenuButtons` разносит по нему фокус цепочки (`MenuWidgetOfFocus`) и включённость (`MenuWidgetEnabled`), вызывается из `SetMenuFocus`, в начале `HandleMenuMouseDown` и в кадре меню. Наведение — `SetMenuHot` (в машины), `captured_widget_` — виджет, на котором зажата ЛКМ; клик выполняет `ReleaseMenuCapture` на `MOUSE_UP`, `Esc` и `SDL_EVENT_WINDOW_FOCUS_LOST` захват сбрасывают. Переходы машины — в `core/button`, тесты — `tests/core_tests_button.cpp`.
- Диалог выхода (Esc без активного режима): `exit_confirm_active_` + `ExitDialogState exit_dialog_` (`core/exit_dialog`). `OpenExitDialog`/`CloseExitDialog`, `HandleExitDialogKeyDown` (Tab — фокус, Enter/KP_Enter/Space — кнопка в фокусе, Esc — закрыть), `HandleExitDialogMouseDown`/`Up`/`Motion` (фокус + захват, клик на `MOUSE_UP`, hover). Пока диалог открыт, остальные события не доходят до стола; `ExitToMenu()` закрывает диалог.
- Диалог партии (01.01.2027): `party_dialog_state_` + `party_dialog_open_` (`PartyDialogState` из `core/party_dialog`). Открывается по клику на строку партии при `party_mismatch_` или по `A`/`N` в меню (`OpenPartyDialog(focus)`), кнопки «Принять» → `AcceptParty()`, «Начать новую» → `StartNewParty()` (`ActivatePartyDialog`). `HandlePartyDialogKeyDown` (Tab — фокус, Enter/KP_Enter/Space — кнопка в фокусе, Esc — закрыть), мышь в `HandleMenuMouseDown/Motion/Up` через `MenuPartyDialogHitTest`, захват снимает `WINDOW_FOCUS_LOST`. Пока диалог открыт, поля и клавиши меню не работают; `StartNewParty()`/`AcceptParty()` и кадр меню (если `party_mismatch_` сброшен) его закрывают. Детали — [[concepts/ui-input-widgets]].
- Скроллбары панелей (§11.13, §11.15): у каждой прокручиваемой панели — её `first_row`/`offset` и последние отрисованные `ScrollbarMetrics` (`ScrollbarTarget`: лог, журнал, бестиарий, книга заклинаний, условия, состав боя, сцены игры и редактора, два списка снаряжения листа, `kChatSuggest`/`chat_suggest_scrollbar_` — подсказка команд чата), `scrollbar_drag_`/`scrollbar_grab_dy_`. `HandleScrollbarMouseDown` → `TryGrabScrollbar` (клик по дорожке перескакивает и захватывает бегунок), `HandleScrollbarMouseMotion` ведёт центр под курсор, `HandleScrollbarMouseUp`/`CancelScrollbarDrag` снимают захват (`MOUSE_UP`, `WINDOW_FOCUS_LOST`). Разбор в начале `HandleEvent`, до панелей и стола; при активном чате общий разбор пропускается, полосу подсказки берёт сама ветка чата, и колесо при открытой подсказке зовёт `chat_suggest_.Scroll(...)`. Колесо и клавиши водят тот же `first_row` через `FollowRow`/`ClampRowToWindow`. Детали — [[concepts/ui-input-widgets]].
- Лист мышью (§11.15): `HandleSheetMouseDown`/`HandleSheetMouseMotion`/`PlaceSheetCaret`, `sheet_field_dragging_`, `WINDOW_FOCUS_LOST` в ветке `sheet_state_.active_`. Попадание — `SheetFieldAt`/`SheetEquipRowAt`/`SheetFieldRect` из `core/sheet_layout` (та же геометрия, что у `DrawSheetPanel`); клик выбирает поле и ставит каретку по `CaretByteAt`, двойной клик — слово, `Shift` — продлить, drag — выделение; строка снаряжения выбирает колонку и строку (`FollowRow`), в просмотре клик листает страницы. Детали — [[concepts/ui-input-widgets]].

## Правило тонких методов (фаза 7b)

Чистая логика живёт в `core` и покрыта `core_tests`; метод `App` только читает состояние и зовёт её:

- `chat_route` — `RouteChat` вместо разбора в `SubmitChat`;
- `sheet_update` — `AcceptSheetCandidate` (кандидат поля листа целиком) и `ToggleSheetFlag` (переключатели);
- `conditions_draft` — черновик панели `K`;
- `editor_inspector` — шаги инспектора клетки;
- `ui_scale` — масштаб интерфейса и минимум окна.

Рисующие методы остаются в `App` (они меняют пиксели — проверка живым GUI-снимком по AGENTS.md).

См. [[concepts/file-decomposition]] (фазы 3, 7), [[entities/render]] и [[entities/tests]].
План ввода текста (каретка/выделение, `app_text_input.cpp`, отслеживание наведения и захвата кнопок) — в [[concepts/ui-input-widgets]].
