---
title: Тесты (core_tests, net_tests)
tags: [tests, ctest, gate]
sourceRefs: [tests/core_tests.cpp, tests/test_support.h, tests/core_tests_app_logic.cpp, tests/core_tests_text_edit.cpp, tests/core_tests_token_bar.cpp, tests/core_tests_button.cpp, tests/core_tests_server_golden.cpp, tests/net_tests.cpp, CMakeLists.txt]
lastReviewed: 2027-01-01
---

# Тесты

Без фреймворка: `core_tests` — обычный `main()`, `Expect(condition, message)` и счётчик `g_failures` из `tests/test_support.h`. Фильтра по тестам нет — новый тест это `TestX()` плюс вызов из `Run*Tests()`.

## Состав (фаза 0 декомпозиции)

- `core_tests.cpp` — только `main()`: перечисляет `Run*Tests()` в фиксированном порядке.
- 24 доменных TU `core_tests_*.cpp`: каждый держит тесты в своём анонимном namespace и определяет `Run*Tests()` на file scope.
- `core_tests_token_bar.cpp` (§11.14) — `TestHpBarRatios`/`TestHpBarColors`/`TestHpBarTempHp`/`TestHpBarAlignment`: доля HP, пороги 0,5/0,25, сегмент временных HP (не больше остатка полоски), `max_hp == 0`, «окровавлен».
- `test_support.h` — inline-хелперы (`Expect`, `CellAt`, `HasCell`, `TokenOf`, `FogVisibleAt`…) и объявления всех `Run*Tests()`.
- `core_tests_server_golden.cpp` — golden-sha256 `HandleCommand`/`EncodeSnapshot`, заморожены до разреза сервера (фаза 2).
- `core_tests_app_logic.cpp` (фаза 7b) — чистая логика App: `ui_scale`, `editor_inspector`, `conditions_draft`, `sheet_update` (`AcceptSheetCandidate`, `ToggleSheetFlag`, валидатор `TextEdit` с вставкой в середину и отказом без шага undo), `chat_route`, `number_input`.
- `core_tests_text_edit.cpp` (фаза 1 UI) — границы и слова UTF-8, набор текста, каретка, выделение, `Ctrl+Backspace`/`Ctrl+Delete`, лимит байтов, валидатор и `DeleteRange` (`RunTextEditTests`).
- `core_tests_button.cpp` — машина кнопок (`TestButtonMachine`), диалог выхода (`TestExitDialog`: фокус на «Выйти в меню» при открытии, `Tab` по кругу, захват/отпускание ЛКМ, отмена по `Esc`/потере фокуса, hover) и диалог партии (`TestPartyDialog`: фокус на «Принять», `Tab` по кругу, захват/отпускание, отмена закрытием, hover; 01.01.2027).

## net_tests

Временный localhost-порт, таймауты 3 с, без внешних сервисов. Asio асинхронный: в циклах ожидания надо опрашивать и хост, и клиентов, иначе положенный в очередь кадр не уйдёт.

## Gate проекта

`cmake --build .build/debug --target virtual_dnd_tabletop dnd_core_tests` → EXIT=0, затем `ctest --test-dir .build/debug --output-on-failure` — 100%. GUI тестами не проверяется: визуальные изменения подтверждаются живым снимком (см. AGENTS.md). `build.bat -p debug -t` гоняет clang-tidy по `src` и `tests`; предсуществующие находки вне изменённых файлов не считаются.

См. [[concepts/file-decomposition]].
