---
title: Wiki index
tags: [wiki]
lastReviewed: 2027-01-02
---

# Каталог

- [[concepts/character-choice]] — создание персонажа, команды и приёмка развития до 5-го уровня (10.4.5–10.4.6)

- [[concepts/file-decomposition]] — декомпозиция больших файлов проекта: план фаз 0–7, статус, размеры файлов до/после
- [[concepts/ui-input-widgets]] — план доработки UI: редактируемые поля (каретка, выделение, Ctrl/Shift, двойной клик), состояния кнопок, SDF-скругления через 9-grid; фазы 0–5 (0–5 готовы: меню, чат, кнопки, полировка — история чата `↑`/`↓`, undo в поле, `Ctrl+Backspace`, композиция IME; сведение — единый `DrawPanelBox`, подсказки без многоточия, справка `F1`, инспектор по правилу фокуса), политика валидации §11.8 (поля листа на `TextFieldState`/`TextEdit`, `AcceptSheetCandidate` до правки, диапазон на коммите), автодополнение команд чата §11.12 (`core/chat_suggest`, `DrawChatSuggestPanel`, скрытие DM-команд от игрока), скроллбары панелей §11.13 (`core/scrollbar`, `DrawScrollbar`, колесо/клавиши/клик по дорожке/перетаскивание бегунка), §11.15 (полоса в подсказке команд чата `ScrollbarTarget::kChatSuggest`, выбор поля листа мышью через общую геометрию `core/sheet_layout`), §11.16 (`DrawFieldWidget` во всех окнах, hover полей, фиксированная ширина подсказки), §11.17 (наведение и клик мышью в подсказке команд, в листе шаг строк 56 px и прокрутка содержимого страницы `ScrollbarTarget::kSheetPage`), машина `ButtonState` с единым источником состояния (`SyncMenuButtons`), фокус поля своей рамкой в 2 px, итоги ревью фазы 3, матрица клавиш, §11.18 (левая колонка с полосой прокрутки не под чатом, бегущая строка вместо многоточия, закрытие `F1` и листа кликом мимо), риски
- [[concepts/sdf-rounded-shapes]] — скругления виджетов: запечённые SDF-тайлы 9-grid (по умолчанию) и фрагментный SDF-шейдер под `--gpu-ui`, сборка SPIR-V, отступление шейдер → тайл → прямоугольник; круги токенов, кольца, круглый портрет и капсулы HP (§11.14), правила полоски в `core/token_bar`
- [[concepts/plan-audit-2024-11-26]] — аудит правил 2024 (26.11.2026, проходы 01.01.2027 и 02.01.2027): «Соответствует правилам», закрытые P0/P1/P2, что закрыто после аудита (прыжок по Силе, спасброски по способностям, пассивное Восприятие, нокаут, «Вдохновение героя», атака по возможности, ближний бой под водой, автопровал спасбросков и уклонение), история аудитов; открытых пунктов аудита нет
- [[concepts/plan-archive-stages-0-5]] — PLAN-архив этапов 0–5 (инженерная база, сеть по интернету, кампания и редактор, бой и правила, интерфейс стола, контент и карты) и закрытые пункты этапа 6
- [[concepts/plan-archive-stage-7-updates]] — PLAN-архив этапа 7 (раздача, автообновление, ассеты, подмена exe) и решение 7.8 «контент и архивы»
- [[concepts/plan-archive-stage-8-overlay]] — PLAN-архив этапа 8 (авторская кампания `*.dndcamp` и оверлей партии `*.dndoverlay`)
- [[concepts/plan-archive-stage-9-content]] — PLAN-архив этапа 9 (библиотека контента: `content_parser`, `content_library`, бестиарий)
- [[concepts/plan-archive-stage-10-subsystems]] — PLAN-архив этапа 10.1–10.4 (характеристики, снаряжение, заклинания, классы и развитие персонажей)
- [[concepts/plan-archive-stage-11-ui]] — PLAN-архив этапа 11 (поля ввода, кнопки, скругления; фазы 0–5, 11.8–11.9, 11.12–11.17, приёмка и риски)
- [[concepts/decisions-log]] — журнал решений PLAN, прежний «Порядок работ» (пункты 1–14) и архив закрытых «Ближайших шагов»
- [[entities/app]] — `src/app/app.h` (публичный API, не тронут) + 13 TU (`app_lifecycle.cpp`, `app_events.cpp`, `app_editor.cpp`, `app_editor_map.cpp`, `app_menu.cpp`, `app_sheet.cpp`, `app_panels.cpp`, `app_chat.cpp`, `app_net.cpp`, `app_session_log.cpp`, `app_campaign_save.cpp`, `app_party.cpp`, `app_ui.cpp`) + `src/app/app_text.h` (inline свободные функции; фаза 3 декомпозиции, готово)
- [[entities/render]] — `src/render/ui_renderer.h`/`grid_renderer.h` (публичный API, не тронуты) + TU фазы 4: `ui_log.cpp`, `ui_initiative.cpp`, `ui_tokens.cpp`, `ui_sheet.cpp`, `ui_bestiary.cpp`, `ui_conditions.cpp`, `ui_scenes.cpp`, `ui_overlay.cpp` (панели и оверлей, 2042 строки монолита ui_renderer.cpp), `grid_board.cpp`, `grid_tokens.cpp` (доска/рельеф/токены, 785 строк монолита grid_renderer.cpp), плюс `ui_chat.cpp` (§11.12) и `ui_scrollbar.cpp` (§11.13) + `src/render/ui_common.h`/`src/render/grid_common.h` (inline внутренние функции и k*-блоки; фаза 4 декомпозиции, готово)
- [[entities/game_server]] — `src/core/game_server.h` (публичный API) + 9 TU (`game_server_core.cpp`, `game_server_tokens.cpp`, `game_server_movement.cpp`, `game_server_vision.cpp`, `game_server_chat.cpp`, `game_server_encounter.cpp`, `game_server_combat.cpp`, `game_server_rest_time.cpp`, `game_server_spell.cpp`) + `src/core/server_text.h` (inline свободные функции форматирования; фаза 2 декомпозиции, готово)
- [[entities/serialization]] — `src/core/serialization.h` (публичный API) + 4 TU (`serialization_token.cpp`, `serialization_snapshot.cpp`, `serialization_command.cpp`, `serialization_event.cpp`) + `src/core/serialization_internal.h` (объявления Write/Read* и kMax*; фаза 1 декомпозиции, готово)
- [[entities/tests]] — `tests/core_tests.cpp` (main-only) + 24 доменных `tests/core_tests_*.cpp` + `tests/test_support.h` (фаза 0 декомпозиции, готово)

## Sizes (после фазы 7, строк)

| файл | строк |
|---|---|
| tests/core_tests.cpp | ~90 (main only) |
| tests/core_tests_*.cpp | 23 файла, ~240-4155 каждый |
| tests/test_support.h | inline-хелперы + объявления Run*Tests() |
| tests/core_tests_server_golden.cpp | golden-sha256 HandleCommand/EncodeSnapshot (5 сценариев, заморожены до разреза фазы 2) |
| tests/core_tests_app_logic.cpp | 833 (тесты чистой логики App: ui_scale, editor_inspector, conditions_draft, sheet_update, chat_route, number_input; фаза 7b + этап 11.8) |
| src/core/chat_route.h | 72 (`ChatRoute`/`ChatRouteKind`/`ChatNotice`/`ChatRouteContext` + `RouteChat`; фаза 7b) |
| src/core/chat_route.cpp | 245 (диспетчеризация чата: роль-гейты, токен/HP, payload команд, метры→клетки света; фаза 7b) |
| src/core/sheet_update.h | 18 (`AcceptSheetCandidate`/`ToggleSheetFlag`; этап 11.8) |
| src/core/sheet_update.cpp | 89 (правила кандидата поля листа: кость хитов, префикс урона, число/знак, свободный текст, ячейки и id заклинаний; лимит байт) |
| src/core/chat_suggest.h | 97 (`ChatCommandInfo`/`ChatCommands()`/`ChatCommandName` + `ChatSuggest`; этап 11.12; §11.15: `Scroll`/`SetFirstRow`; §11.17: `Select`) |
| src/core/chat_suggest.cpp | 163 (таблица из 30 команд по алфавиту с `dm_only`/`has_args`/`alias`, фильтр по префиксу без учёта регистра, выбор и окно `FollowRow`; этап 11.12; §11.17: `Select`; 01.01.2027: `/inspiration`) |
| src/core/sheet_layout.h | 153 (`SheetRect`/`SheetPanelLayout`/`SheetFieldHit`/`SheetViewport` + `ComputeSheetPanelLayout`/`SheetFieldRect`/`SheetFieldAt`/`SheetSpellsLayout`/`SheetEquipLayout`/`SheetEquipRowAt`; §11.15 — одна геометрия листа для рисунка и клика; §11.17 — `SheetContentBottom`/`SheetMaxScroll`/`SheetScrollForField`, `scroll` в раскладке) |
| src/core/sheet_layout.cpp | 370 (сетка полей по страницам, широкие строки, сдвиг поля заклинаний от числа известных, строки списков снаряжения; §11.15; §11.17: шаг 56 px, подпись 20 px, прокрутка в пикселях и доводка поля в окно) |
| src/render/ui_chat.cpp | 194 (`DrawChatSuggestPanel`/`ChatSuggestEntry`: список прямо над полем ввода чата, выделенная строка `FillRoundedRect`, подсказка клавиш; этап 11.12; §11.15: `ScrollbarMetrics*` и полоса при длинном списке; §11.17: `ComputeChatSuggestLayout`/`ChatSuggestRowAt`/`ChatSuggestPanelBounds`, одна подсветка — выбранная строка) |
| src/core/scrollbar.h | ~55 (`ScrollbarMetrics` + `ComputeScrollbar`/`ScrollbarHitTest`/`ScrollbarOffsetForY`, `kScrollbarWidth`/`kScrollbarMinThumb`; этап 11.13) |
| src/core/scrollbar.cpp | ~70 (геометрия бегунка, попадание, первая строка по курсору; этап 11.13) |
| src/render/ui_scrollbar.cpp | ~45 (`DrawScrollbar`: дорожка и бегунок на `FillRoundedRect`, §11.13) |
| src/core/conditions_draft.h | 50 (`DraftToggle` + операции черновика состояний; фаза 7b) |
| src/core/conditions_draft.cpp | 113 (toggle/истощение/DC/источник/нормализация имени; фаза 7b) |
| src/core/editor_inspector.h | 41 (`InspectorField`/`kInspectorFields` + шаги; фаза 7b, перенесено из `app.h`) |
| src/core/editor_inspector.cpp | 103 (`StepInspectorField`/`StepInspectorValue`/`ApplyInspectorCover`; фаза 7b) |
| src/core/ui_scale.h | 37 (`kUiScales`, `kMenuMin*Logical`, `UiScale*`; фаза 7b) |
| src/core/ui_scale.cpp | 44 (подбор масштаба под размер окна, проценты, минимум окна, логический размер; фаза 7b) |
| src/core/number_input.h | 17 (`ParseSignedNumber`/`AppendBoundedNumber`; фаза 7b) |
| src/core/number_input.cpp | 47 (разбор числа и ввод цифр в границах; фаза 7b, общий для листа и DC условий) |
| src/core/serialization.h | публичный API (Snapshot/Command/Event/Fog, формат версии) |
| src/core/serialization_token.cpp | ~689 (WriteToken/ReadToken + spell-профиль) |
| src/core/serialization_snapshot.cpp | ~602 (Encode/DecodeSnapshot+Fog, map-слой Write/Read*) |
| src/core/serialization_command.cpp | ~1172 (Encode/DecodeCommand + Decode*Command) |
| src/core/serialization_event.cpp | ~341 (Encode/DecodeEvent + Decode*Event) |
| src/core/serialization_internal.h | ~54 (объявления + kMax*) |
| src/core/server_text.h | ~170 (inline свободные функции форматирования game_server; фаза 2) |
| src/core/game_server_core.cpp | ~391 (конструктор, HandleCommand, RecomputeFog, kMax* анонимный блок) |
| src/core/game_server_tokens.cpp | ~985 (жизненный цикл токенов: add/remove/hp/sheet/equip/claim/owner/light) |
| src/core/game_server_movement.cpp | ~322 (HandleMove/TryCurrent) |
| src/core/game_server_vision.cpp | ~328 (ClientSnapshot/IsVisibleTo/Reveal/туман) |
| src/core/game_server_chat.cpp | ~318 (HandleSay/roll/check/ping/map/aoe/xp — диспетчер и чат-команды) |
| src/core/game_server_encounter.cpp | ~410 (бой: состав/инициатива/ходы) |
| src/core/game_server_combat.cpp | ~747 (атака/урон/опасности/действия хода) |
| src/core/game_server_rest_time.cpp | ~490 (отдых/время/падение/спасы смерти) |
| src/core/game_server_spell.cpp | ~392 (спелы/эффекты) |
| src/app/app.h | 855 — публичный API; §11.15: `ScrollbarTarget::kChatSuggest`, `chat_suggest_scrollbar_`, `sheet_field_dragging_`, `HandleSheetMouse*`/`PlaceSheetCaret`; §11.17: `chat_suggest_hover_`, `SheetState::scroll_`, `ScrollbarTarget::kSheetPage`, `sheet_page_scrollbar_`, `ScrollSheetToField`/`ClampSheetScroll`; фаза 7: 3 структуры-композиции полей (EditorState 30, UpdateState 3, SheetState 9) перед `class App` + члены `editor_state_`/`update_state_`/`sheet_state_` (31 плоское поле убрано); 01.01.2027: `party_dialog_state_`/`party_dialog_open_`, `OpenPartyDialog`/`ClosePartyDialog`/`PartyDialogButtonAt`/`ActivatePartyDialog`/`HandlePartyDialogKeyDown` |
| src/app/app_text.h | 289 (inline свободные функции app; фаза 3; фаза 7: без `namespace dnd`-обёртки — TU открывает namespace перед include; фаза 7b: ParseNumber/ParseSignedNumber/AppendBoundedNumber/AppendHitDieText убраны в `core/number_input` и `core/sheet_update`) |
| src/app/app_lifecycle.cpp | ~1079 (жизненный цикл: App/Initialize/Shutdown/Iterate/Run/StartHost/StartClient/StartEditor/SubmitMenu/ExitToMenu/LoadFont + k*-блок; 01.01.2027: `DrawMenu` с `party_dialog` и общие `BottomHintText` для `ChatInputTop`/`ChatInputBounds`) |
| src/app/app_events.cpp | 1456 (HandleEvent/HandleKeyDown/HandleDmHotkey/HandleMouseDown/HandleMouseUp/HandleMouseMotion/HandleWheel/HandlePanMotion/CellFromPixel/TokenAt/SubmitMove/JumpSelectedToken/SubmitPing/PruneStaleViewState/FollowActiveTurn; §11.13/§11.15: разбор полос и мыши листа; §11.17: `kSheetPage` в полосах и клик/hover подсказки команд; 01.01.2027: диалог партии — `ActiveTextField` и `WINDOW_FOCUS_LOST` снимает захват кнопки) |
| src/app/app_editor.cpp | ~467 (токены редактора: AddEditorToken/SpawnEditorBestiary/ApplyEditorBrush/…/CycleEditorTokenColor) |
| src/app/app_editor_map.cpp | ~848 (фон/инспектор/сцены редактора: HandleEditorKeyDown/OpenEditorInspector/…/HandleEditorMouseUp; фаза 7b: инспектор — `core/editor_inspector`) |
| src/app/app_menu.cpp | ~1157 (меню: MenuTextBuffer/FocusNextMenuField/…/CheckAutosave; 01.01.2027: диалог партии — `OpenPartyDialog`/`ClosePartyDialog`/`ActivatePartyDialog`/`HandlePartyDialogKeyDown`/`PartyDialogButtonAt`, клик по `kPartyLine` и `A`/`N` открывают диалог) |
| src/app/app_sheet.cpp | 867 (лист: OpenSheet/…/RollInitiative + LoadSheetFields/ShowStatus/SheetToken/DrawActiveSheet/SaveSheet/ReadSheetValues; фаза 7b: ввод полей и backspace/переключатели — обёртки над `core/sheet_update`; §11.15: `HandleSheetMouseDown`/`HandleSheetMouseMotion`/`PlaceSheetCaret`; §11.17: `ScrollSheetPage`/`ScrollSheetToField`/`ClampSheetScroll`) |
| src/app/app_panels.cpp | ~1083 (условия/действия/бой/aoe/бестиарий/справка/журнал/выход/выбор цвета + FindSelectedToken/PlayerHasCharacter/ClaimSelectedToken/ReleaseSelectedToken/CanEditToken/CanOpenSheet/IsDm) |
| src/app/app_chat.cpp | 304 (SubmitChat/HandleChatTextInput/HandleChatKeyDown; фаза 7b: SubmitChat — тонкий диспетчер над `core/chat_route` + `ChatNoticeText`; §11.17: `ChatSuggestView`/`AcceptChatSuggest`/`HandleChatSuggestClick`/`UpdateChatSuggestHover`) |
| src/app/app_net.cpp | ~330 (SendCommand/PumpClient/PumpHost/HandleNetEvent/ReconnectClient/Announce/BroadcastWorld) |
| src/app/app_session_log.cpp | ~195 (OpenSessionLog/FlushSessionLog/HandleLogHistoryTextInput/HandleLogHistoryKeyDown/ScrollLog/SyncLogScroll) |
| src/app/app_campaign_save.cpp | ~570 (SaveScene/LoadScene/ResizeScene/CenterCamera/…/ApplyWorld) |
| src/app/app_party.cpp | ~306 (StartNewParty/AcceptParty/ResetActiveSceneToCampaign/SwitchScene/…/HandleScenesKeyDown; 01.01.2027: оба закрывают диалог партии) |
| src/app/app_ui.cpp | ~298 (ApplyUiScale/UpdateWindowMinimumSize/CycleUiScale/VersionWithProtocol/LoadWindowIcon/BackgroundTexture/PortraitTexture/DrawBackground/BottomHintText; фаза 7b: масштаб — `core/ui_scale`) |
| src/core/game_server.h | публичный API (не тронут, 565) |
| src/render/ui_common.h | 251 (inline KindLabel/ParticipantsInTurnOrder/FormatLogTime/BuildHistoryLayout+struct HistoryLayout/FormatPounds/ActiveDamageText/DrawEquipList/DrawModalField + 24 k*; фаза 4; фаза 5: `SetDrawColor` убран — остался в `grid_common.h`, `DrawEquipList` на `FillRoundedRect`, `DrawModalField` на `DrawPanelBox`; фаза 7: без `namespace dnd`-обёртки — TU открывает namespace перед include) |
| src/render/ui_log.cpp | ~410 (DrawLogPanel/DrawLogHistoryPanel/LogHistoryVisibleRows + `ComputeLogPanelMetrics`/`ChatFieldRect`/`ChatInputTop`/`ChatInputBounds`; фаза 5: панель лога — `DrawPanelBox` прямоугольником за края окна; 01.01.2027: подсказка меряется и при активной строке ввода, высота панели не прыгает; §11.18: `LogPanelTop` — верх панели без отрисовки; 02.01.2027: ширина текста/подсказки — внутренняя ширина панели минус полоса прокрутки, без вычета 160 px) |
| src/render/ui_initiative.cpp | ~206 (DrawInitiativePanel/InitiativeTokenAt/DrawCombatPanel) |
| src/render/ui_tokens.cpp | ~380 (DrawTokenPanel/DrawPlayersPanel/PlayerRowAt; §11.18: `max_panel_height`, клип содержимого, пиксельная прокрутка карточки и построчная игроков, `ScrollbarMetrics` наружу, `PlayerRowAt` с `first_row`/`visible_rows`) |
| src/render/ui_sheet.cpp | 542 (DrawSheetPanel + DrawSheetField для активного поля через DrawTextField; геометрия полей и списков — `core/sheet_layout`; §11.17: клип содержимого по viewport и полоса страницы; DrawEquipList inline в ui_common.h) |
| src/render/ui_bestiary.cpp | ~189 (DrawBestiaryPanel/DrawSpellbookPanel) |
| src/render/ui_conditions.cpp | ~259 (DrawConditionsPanel/DrawActionsPanel) |
| src/render/ui_scenes.cpp | ~152 (DrawScenesPanel/SceneRowAt) |
| src/render/ui_overlay.cpp | ~215 (RenderSize/DrawConnectionBanner/DrawHelpPanel/DrawExitToMenuPanel; §11.18: `HelpPanelBounds` — общая геометрия справки для клика мимо) |
| src/render/grid_common.h | 273 (inline SetDrawColor/ToFColor/BuildCircle/CircleIndices/DrawCircle/DrawTexturedCircle/CellCenter/CellRect/TokenColor + 55 k*; фаза 4; фаза 7: без `namespace dnd`-обёртки, DrawCellHighlight перенесён в grid_board.cpp) |
| src/render/grid_board.cpp | 355 (ClearBoard/DrawCellHighlight/DrawMapBackground/DrawGrid/DrawTerrain/DrawCellProps + CellCenter/CellRect; фаза 7: DrawCellHighlight определён здесь — в grid_renderer.h он объявлен не-inline) |
| src/render/grid_tokens.cpp | 278 (DrawTokens/DrawTokenHpBar/DrawMovementRange/DrawRuler/DrawAoe/DrawPings/DrawLight/DrawFog + TokenColor; §11.14: токены на `FillCircle`/`FillCircleTexture`, полоска HP капсулой `FillRoundedRect`) |
| src/core/token_bar.h | 40 (`HpBarColor`/`HpBarState` + `ComputeHpBar`, `kHpWoundedThreshold`/`kHpCriticalThreshold`; §11.14) |
| src/core/token_bar.cpp | 36 (доля, сегмент временных HP не больше остатка полоски, пороги в целых, «окровавлен» через `IsBloodied`; §11.14) |
| tests/core_tests_token_bar.cpp | 114 (`TestHpBarRatios`/`TestHpBarColors`/`TestHpBarTempHp`/`TestHpBarAlignment`; §11.14) |
| src/render/menu_renderer.cpp | 579 — НЕ резался (фаза 5 декомпозиции: доменный файл ниже порога монолита; PartyText/DrawField/DrawMismatch/ComputeMenuLayout/DrawMenu; фаза 5 UI: локальный `SetDrawColor` удалён, `SDL_RenderClear` — напрямую; 01.01.2027: поля диалога партии в раскладке, `MenuPartyDialogHitTest`, `DrawPartyDialog`) |
| src/core/party_dialog.h | 65 (`PartyDialogButton`, `PartyDialogState` — фокус и две `ButtonState`, без SDL; 01.01.2027) |
| src/core/party_dialog.cpp | 88 (переходы диалога партии: `Open`/`Cancel`/`CycleFocus`/`Hover`/`Press`/`Release`/`CancelPress`; 01.01.2027) |
| src/render/editor_renderer.cpp | 196 — НЕ резался (фаза 5 декомпозиции: BrushLabel/EditorPanelBounds/DrawEditorPanel/DrawEditorInspector, домен «редактор»; фаза 5 UI: `kPanelHeight` 580 под обёрнутые подсказки) |
| src/render/text_renderer.cpp | ~210 — НЕ резался (фаза 5: SameColor + 12 методов TextRenderer, домен «текст», один TU на класс — паттерн фазы 2 game_server_core; §11.18: клип переполнения без многоточия, `SetMouse`/`MarqueeEntry` и бегущая строка по номеру вызова `Draw`) |
| src/core/marquee.h | 20 (`kMarqueeSpeed` 40 px/с, `kMarqueePause` 1 с, `MarqueeShift`; §11.18) |
| src/core/marquee.cpp | 32 (пауза — ход вперёд — пауза — возврат — пауза; §11.18) |
| src/core/state_common.h | 195 (inline constexpr kMaxSheetBonus/kShortRestSeconds/kLongRestSeconds + 10 inline свободных CellOrder…ApplyLevelGains в ::dnd; фаза 6; game_state.h не тронут) |
| src/core/state_lifecycle.cpp | 289 (ctor×2, Snapshot/TokenCopy, AddToken/FindToken×2/RemoveToken, SetTokenHp/DamageToken/HealToken/DeathSave/StabilizeToken) |
| src/core/state_fields.cpp | 349 (RestParty, LongRestReadyInSeconds, SetInitiative…SetTokenSlots — поля токена, отдых/время, лист/снаряжение/свет/заклинания) |
| src/core/state_economy.cpp | 303 (AddActiveEffect…StartEncounter — длительные эффекты, условия, расход хода, состав/встреча) |
| src/core/state_turn_time.cpp | 253 (JoinEncounter…ApplyEvent + SetAoe/SetBackground/RevealArea/HideArea/ClearRevealed/NextTurn/AdvanceTime/RebuildOrder — время/сцена/команды) |
| src/core/game_server.h | публичный API (не тронут, 565) |