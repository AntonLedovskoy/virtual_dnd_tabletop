---
title: Авторитетный сервер правил (GameServer)
tags: [core, server, rules, protocol]
sourceRefs: [src/core/game_server.h, src/core/server_text.h, src/core/game_server_core.cpp, src/core/game_server_tokens.cpp, src/core/game_server_movement.cpp, src/core/game_server_vision.cpp, src/core/game_server_chat.cpp, src/core/game_server_encounter.cpp, src/core/game_server_combat.cpp, src/core/game_server_rest_time.cpp, src/core/game_server_spell.cpp]
lastReviewed: 2027-01-02
---

# GameServer

`src/core/game_server.{h,cpp}` — авторитетная логика стола: проверка команд, владение, туман, броски, бой. Живёт в `App` (host) и работает без SDL; `src/net` только возит кадры (`NetServer` не авторитетен: он пересылает команды пиров в `App`, тот отдаёт их `GameServer`).

## Состав (фаза 2 декомпозиции)

`game_server.h` — публичный API (не режется). Тело — 9 TU по доменам команд:

| TU | домен |
|---|---|
| `game_server_core.cpp` | конструктор, `HandleCommand`, `RecomputeFog`, `kMax*` |
| `game_server_tokens.cpp` | add/remove/hp/sheet/equip/claim/owner/light |
| `game_server_movement.cpp` | `HandleMove`/`TryCurrent` |
| `game_server_vision.cpp` | `ClientSnapshot`/`IsVisibleTo`/reveal/туман |
| `game_server_chat.cpp` | `HandleSay`/roll/check/ping/map/aoe/xp |
| `game_server_encounter.cpp` | состав боя, инициатива, ходы |
| `game_server_combat.cpp` | атака/урон/опасности/действия хода |
| `game_server_rest_time.cpp` | отдых/время/падение/спасы смерти |
| `game_server_spell.cpp` | заклинания и длительные эффекты |

`server_text.h` — inline свободные функции форматирования (аналог `app_text.h` в app).

## Ключевые правила

- Видимость и права — только здесь: `ClientSnapshot(actor)`, `FogState(actor)`, `EventVisibleTo(event, actor)`, `can_control_all`. Рендерер ничего не решает.
- После каждого изменения мира пиру уходит дельта: `TakeViewDelta`/`MarkViewSent` (только изменившиеся клетки тумана и токены); полный `ViewUpdated` — на join и смену мира.
- Урон идёт одной дорогой (`DamageAndLog`) для чата, атаки и падения: temp HP, типы урона, концентрация, смерть.
- Спасброски идут одной дорогой (`RollSave` в `game_server_combat.cpp`):
  `SaveRollModesFor` (`core/conditions`) + `SaveBonus` + поправка укрытия,
  вдохновение через `InspiredRollDice`; автопровал Силы/Ловкости у
  парализованного/оглушённого/окаменелого/без сознания кубик не бросает и
  вдохновение не тратит. Ею пользуются движение, опасности, область,
  заклинания, спасбросок состояния в конце хода и концентрация.
- Golden-тесты фазы 2 (`tests/core_tests_server_golden.cpp`) заморозили `HandleCommand`/`EncodeSnapshot` по sha256 до разреза монолита.

См. [[entities/serialization]] и [[concepts/file-decomposition]].
