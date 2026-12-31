---
title: Сериализация сейвов и протокола
tags: [core, serialization, protocol, format]
sourceRefs: [src/core/serialization.h, src/core/serialization_internal.h, src/core/serialization_token.cpp, src/core/serialization_snapshot.cpp, src/core/serialization_command.cpp, src/core/serialization_event.cpp, src/core/scene_io.h, src/core/campaign_io.h]
lastReviewed: 2026-12-31
---

# Сериализация

`src/core/serialization.cpp` — ручной little-endian формат для сейвов и TCP. Строгие декодеры отвергают обрезанные данные, лишние байты и значения вне диапазона.

## Состав (фаза 1 декомпозиции)

- `serialization_internal.h` — объявления `Write*/Read*` и `kMax*`.
- `serialization_token.cpp` — токен и профиль заклинаний.
- `serialization_snapshot.cpp` — `Encode/DecodeSnapshot` + туман, map-слой.
- `serialization_command.cpp` — `Encode/DecodeCommand` + `Decode*Command`.
- `serialization_event.cpp` — `Encode/DecodeEvent` + `Decode*Event`.

## Версии и совместимость

- `kSaveVersion` (`scene_io.h`), `kProtocolVersion` (`net/protocol.h`), `kCampaignVersion` (`campaign_io.h`) — независимы.
- Файлы прежних релизов читаются: `SnapshotFormat` и таблица версий в `scene_io`/`campaign_io` говорят декодеру, какие поля есть в файле, от `kMinSaveVersion`/`kMinCampaignVersion` до текущей.
- `EncodeSnapshotAs`/`EncodeCampaignAs` пишут старые раскладки для теста `TestReadsPreviousVersions`.
- Изменение поля в `Token`/`GameSnapshot`/`Command`/`Event` → правка encode/decode + тесты + бамп версии; смена `kProtocolVersion` означает, что старый клиент будет отвергнут при подключении.

## Ключевые правила

- Golden-хэши (фаза 2) проверяют, что разрез сервера не изменил ни байта кодирования.
- Логин и шифрование кадров — рядом: `core/session_crypto`, `core/x25519`, `core/chacha20`; первый кадр после handshake уже запечатан.

См. [[entities/game_server]] и [[concepts/file-decomposition]].
