---
title: PLAN-архив: этап 9 — библиотека контента (бестиарий)
tags: [plan, archive, content, bestiary, parser]
sourceRefs: [PLAN.md, src/core/content_parser.h, src/core/content_library.h, src/core/monster_catalog.h]
lastReviewed: 2027-01-02
---

# PLAN-архив: этап 9 — библиотека контента

Этап 9 закрыт: `core/content_parser` — единственный разбор `.dndcontent`,
`core/content_library` собирает built-in → shipped → `assets/content/local/`
слиянием по `id`, `core/monster_catalog` проверяет поля. Формат позже вырос
вместе с этапами 10.2–10.3: `ContentLibrary` получил оружие, доспехи и
заклинания, файлов контента три (`monsters`, `equipment`, `spells`).

## Этап 9. Библиотека контента: бестиарий (P1, M) — готово

Контент — данные, а не код. SQLite не заводим: запросов нет, сотни записей
читаются в память, а файл должен диффиться в git и правиться блокнотом.
Поэтому текстовые файлы рядом с `.exe` и типизированный индекс в `dnd_core`.

Первым — только бестиарий и свой минимальный набор: текущие 9 монстров без
импорта SRD. Формат сразу общий (`[monster id]`), чтобы заклинания и предметы
добавились секциями, а не вторым форматом. Клиентам позже нужны полные
описания заклинаний и предметов, поэтому контент — ассет, который читают обе
стороны, а не данные хоста.

```
# assets/content/monsters.dndcontent
format = 1

[monster goblin]
name = Гоблин
ac = 15
hit_die = d6
con = 0
hit_dice = 2
speed = 9
attack = 4
damage = 1d6+2 рубящий
notes = Скимитар: +4, 1d6+2; короткий лук: +4, 1d6+2
```

- `src/core/content_parser`: построчный разбор (`[тип id]`,
      `ключ = значение`, `#`-комментарии, BOM и CRLF, строгая ошибка с
      номером строки, незнакомый ключ — ошибка). Один парсер на все будущие
      типы контента: схема задаёт тип секции и допустимые ключи.
- `MonsterTemplate::id`; `monster_catalog` проверяет обязательные поля,
      уникальность `id`, кости, урон (`ParseDamageProfile`) и защиты
      (`ParseDamageTypeList`); встроенный `DefaultBestiary` остаётся запасным
      набором.
- `content_library`: фиксированный список имён файлов, а не обход
      каталога; порядок слияния «встроенное → `assets/content/…` →
      `assets/content/local/*`» по `id`. Лишний или переименованный файл не
      читается, поэтому старый ассет после обновления ничего не ломает.
- Нет файла или ошибка разбора — встроенные 9 монстров, строка в
      `virtual_dnd_tabletop.log` и предупреждение в шапке панели `B`; стол
      работает. Локальный файл при этом всё равно применяется.
- `TokenFromTemplate`: один путь спавна для игры и редактора, копирует
      все статы, включая `attack_range`, `resist`, `vulnerable`, `immune`;
      расхождение закрывает тест.
- `App` читает библиотеку один раз на старте (хост, клиент и редактор),
      дальше она неизменна. Сохранения и протокол не меняются: токен
      по-прежнему копирует статы, `id` в снимок не пишется.
- CMake: post-build копирование `assets/content` в каталог сборки для exe
      и `core_tests`, иначе в dev-сборке файла рядом с `.exe` нет.
- `package.sh`: контент в zip, в `dist/upload/` и в `files` манифеста.
- Панель `B` — те же 9 строк и предупреждение в шапке; высота панели
      растёт под текст ошибки. Длинный файл листается окном по девять строк:
      `↑`/`↓` (по строке), `PgUp`/`PgDn` (по экрану), колесо; цифры бьют по
      строкам окна, в заголовке — диапазон, внизу — подсказка прокрутки.
- Тесты: `TestContentParser`, `TestMonsterCatalog`,
      `TestBuiltinMatchesShipped`, `TestContentLibrary`,
      `TestTokenFromTemplate`; `TestBestiary` проверяет валидность вместо
      жёсткого «ровно 9».
- Живой GUI: хост и редактор, `B` читает файл, одиночный и групповой
      спавн, скриншоты; битый файл — предупреждение в шапке и спавн из
      встроенного набора.
- `README.md` (путь и формат), `AGENTS.md` (модуль, фиксированный список
      файлов, контент — ассет), `PLAN.md`.

Не входит: схемы заклинаний и предметов, импорт SRD, отдельные спасброски и
характеристики монстров (только вместе с механикой), синхронизация контента
по сети. Атрибуция CC-BY понадобится вместе с первыми SRD-записями, для
своего набора — нет.

Файлы. Новое: `src/core/content_parser.{h,cpp}`,
`src/core/monster_catalog.{h,cpp}`, `src/core/content_library.{h,cpp}`,
`assets/content/monsters.dndcontent`, тесты в `tests/core_tests.cpp`. Правки:
`core/bestiary.{h,cpp}` (id, fallback), `app/app.{h,cpp}` (загрузка,
`TokenFromTemplate`, предупреждение), `render/ui_renderer.cpp`,
`app/strings.h`, `CMakeLists.txt`, `tools/package.sh`, `README.md`,
`AGENTS.md`.

## Связи

- [[wiki/concepts/plan-archive-stage-10-subsystems]] — оружие, доспехи и
  заклинания на том же формате.
- [[wiki/concepts/plan-archive-stage-7-updates]] — поставка контента ассетом
  и решение 7.8 о фиксированном списке файлов.
- [[wiki/entities/game_server]] — `TokenFromTemplate`, спавн из библиотеки.
- [[wiki/concepts/decisions-log]].
