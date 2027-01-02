#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

#include "core/byte_io.h"
#include "core/conditions.h"
#include "core/levels.h"
#include "core/map_background.h"
#include "core/movement.h"
#include "core/serialization.h"
#include "core/serialization_internal.h"
#include "core/skills.h"
#include "core/spell.h"

namespace dnd {

namespace {
constexpr std::uint8_t kEventTokenMoved = 1;

constexpr std::uint8_t kEventViewUpdated = 2;

constexpr std::uint8_t kEventLogLineAdded = 3;

constexpr std::uint8_t kEventTokenAdded = 4;

constexpr std::uint8_t kEventTokenRemoved = 5;

constexpr std::uint8_t kEventTokenUpdated = 6;

constexpr std::uint8_t kEventEncounterUpdated = 7;

constexpr std::uint8_t kEventAoeUpdated = 8;

constexpr std::uint8_t kEventPingMarker = 9;

constexpr std::uint8_t kEventMapBackgroundUpdated = 10;

constexpr std::uint8_t kEventRevealedUpdated = 11;

constexpr std::uint8_t kEventFogChanged = 12;

// Запись профиля заклинания из книги токена (сохранение 38): уровень, школа,
// время сотворения, дистанция, площадь, урон и усиление, флаги, свет и
// затемнение эффекта. Порядок фиксирован — ReadSpellProfile читает так же.

auto DecodeAoeUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  AoeTemplate aoe;
  if (!ReadAoe(reader, aoe) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{AoeUpdated{.aoe = aoe}};
}

auto DecodePingMarkerEvent(ByteReader& reader) -> std::optional<Event> {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::string author;
  if (!reader.I32(x) || !reader.I32(y) ||
      !reader.String(author, kMaxNameLength) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{
      PingMarker{.cell = Cell{.x = x, .y = y}, .author = std::move(author)}};
}

auto DecodeMapBackgroundUpdatedEvent(ByteReader& reader)
    -> std::optional<Event> {
  MapBackground background;
  if (!ReadMapBackground(reader, background) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{MapBackgroundUpdated{.background = std::move(background)}};
}

auto DecodeRevealedUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<Cell> cells;
  cells.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Cell cell;
    if (!ReadPosition(reader, cell) || cell.x < 0 || cell.y < 0 ||
        std::cmp_greater_equal(cell.x, kMaxDimension) ||
        std::cmp_greater_equal(cell.y, kMaxDimension)) {
      return std::nullopt;
    }
    cells.push_back(cell);
  }
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Event{RevealedUpdated{.cells = std::move(cells)}};
}

auto DecodeFogChangedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<FogCell> cells;
  cells.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Cell cell;
    std::uint8_t flags = 0;
    std::uint8_t light = 0;
    if (!ReadPosition(reader, cell) || cell.x < 0 || cell.y < 0 ||
        std::cmp_greater_equal(cell.x, kMaxDimension) ||
        std::cmp_greater_equal(cell.y, kMaxDimension) || !reader.U8(flags) ||
        flags > 3 || !reader.U8(light) ||
        light > static_cast<std::uint8_t>(LightLevel::kBright)) {
      return std::nullopt;
    }
    cells.push_back(FogCell{
        .cell = cell,
        .visible = (flags & 1U) != 0,
        .explored = (flags & 2U) != 0,
        .light = light,
    });
  }
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Event{FogChanged{.cells = std::move(cells)}};
}

auto DecodeEncounterUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  Encounter encounter;
  if (!ReadEncounter(reader, encounter) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{EncounterUpdated{.encounter = std::move(encounter)}};
}

auto DecodeTokenMovedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t id = 0;
  Cell from;
  Cell to;
  if (!reader.U32(id) || !ReadPosition(reader, from) ||
      !ReadPosition(reader, to) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenMoved{.id = id, .from = from, .to = to}};
}

auto DecodeViewUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t snapshot_size = 0;
  std::vector<std::uint8_t> snapshot_bytes;
  if (!reader.U32(snapshot_size) ||
      !reader.Bytes(snapshot_size, snapshot_bytes)) {
    return std::nullopt;
  }
  std::optional<GameSnapshot> snapshot =
      DecodeSnapshot(snapshot_bytes.data(), snapshot_bytes.size());
  if (!snapshot.has_value()) {
    return std::nullopt;
  }

  std::uint32_t fog_size = 0;
  std::vector<std::uint8_t> fog_bytes;
  if (!reader.U32(fog_size) || !reader.Bytes(fog_size, fog_bytes) ||
      !reader.Done()) {
    return std::nullopt;
  }
  std::optional<FogSnapshot> fog =
      DecodeFog(fog_bytes.data(), fog_bytes.size());
  if (!fog.has_value()) {
    return std::nullopt;
  }
  return Event{ViewUpdated{
      .snapshot = std::move(*snapshot),
      .fog = std::move(*fog),
  }};
}

auto DecodeLogLineEvent(ByteReader& reader) -> std::optional<Event> {
  std::string author;
  std::string text;
  std::uint32_t timestamp = 0;
  if (!reader.String(author, kMaxLogAuthor) ||
      !reader.String(text, kMaxLogText) || !reader.U32(timestamp) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Event{LogLineAdded{
      .line =
          LogLine{
              .author = std::move(author),
              .text = std::move(text),
              .timestamp = timestamp,
          },
  }};
}

auto DecodeTokenAddedEvent(ByteReader& reader) -> std::optional<Event> {
  Token token;
  if (!ReadToken(reader, token, SnapshotFormat{}) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenAdded{.token = std::move(token)}};
}

auto DecodeTokenRemovedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenRemoved{.id = id}};
}

auto DecodeTokenUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  Token token;
  if (!ReadToken(reader, token, SnapshotFormat{}) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenUpdated{.token = std::move(token)}};
}
}  // namespace

auto EncodeEvent(const Event& event) -> std::vector<std::uint8_t> {
  ByteWriter writer;
  std::visit(
      [&writer](const auto& ev) -> void {
        using T = std::decay_t<decltype(ev)>;
        if constexpr (std::is_same_v<T, TokenMoved>) {
          writer.U8(kEventTokenMoved);
          writer.U32(ev.id);
          writer.I32(ev.from.x);
          writer.I32(ev.from.y);
          writer.I32(ev.to.x);
          writer.I32(ev.to.y);
        } else if constexpr (std::is_same_v<T, ViewUpdated>) {
          const std::vector<std::uint8_t> snapshot =
              EncodeSnapshot(ev.snapshot);
          const std::vector<std::uint8_t> fog = EncodeFog(ev.fog);
          writer.U8(kEventViewUpdated);
          writer.U32(static_cast<std::uint32_t>(snapshot.size()));
          writer.Raw(snapshot);
          writer.U32(static_cast<std::uint32_t>(fog.size()));
          writer.Raw(fog);
        } else if constexpr (std::is_same_v<T, LogLineAdded>) {
          writer.U8(kEventLogLineAdded);
          writer.String(ev.line.author);
          writer.String(ev.line.text);
          writer.U32(ev.line.timestamp);
        } else if constexpr (std::is_same_v<T, TokenAdded>) {
          writer.U8(kEventTokenAdded);
          WriteToken(writer, ev.token, SnapshotFormat{});
        } else if constexpr (std::is_same_v<T, TokenRemoved>) {
          writer.U8(kEventTokenRemoved);
          writer.U32(ev.id);
        } else if constexpr (std::is_same_v<T, TokenUpdated>) {
          writer.U8(kEventTokenUpdated);
          WriteToken(writer, ev.token, SnapshotFormat{});
        } else if constexpr (std::is_same_v<T, EncounterUpdated>) {
          writer.U8(kEventEncounterUpdated);
          WriteEncounter(writer, ev.encounter);
        } else if constexpr (std::is_same_v<T, AoeUpdated>) {
          writer.U8(kEventAoeUpdated);
          WriteAoe(writer, ev.aoe);
        } else if constexpr (std::is_same_v<T, PingMarker>) {
          writer.U8(kEventPingMarker);
          writer.I32(ev.cell.x);
          writer.I32(ev.cell.y);
          writer.String(ev.author);
        } else if constexpr (std::is_same_v<T, MapBackgroundUpdated>) {
          writer.U8(kEventMapBackgroundUpdated);
          WriteMapBackground(writer, ev.background);
        } else if constexpr (std::is_same_v<T, RevealedUpdated>) {
          writer.U8(kEventRevealedUpdated);
          writer.U32(static_cast<std::uint32_t>(ev.cells.size()));
          for (const Cell cell : ev.cells) {
            writer.I32(cell.x);
            writer.I32(cell.y);
          }
        } else if constexpr (std::is_same_v<T, FogChanged>) {
          writer.U8(kEventFogChanged);
          writer.U32(static_cast<std::uint32_t>(ev.cells.size()));
          for (const FogCell& cell : ev.cells) {
            writer.I32(cell.cell.x);
            writer.I32(cell.cell.y);
            writer.U8(static_cast<std::uint8_t>((cell.visible ? 1U : 0U) |
                                                (cell.explored ? 2U : 0U)));
            writer.U8(cell.light);
          }
        }
      },
      event);
  return writer.Data();
}

auto DecodeEvent(const std::uint8_t* data, std::size_t size)
    -> std::optional<Event> {
  ByteReader reader(data, size);
  std::uint8_t kind = 0;
  if (!reader.U8(kind)) {
    return std::nullopt;
  }
  switch (kind) {
    case kEventTokenMoved:
      return DecodeTokenMovedEvent(reader);
    case kEventViewUpdated:
      return DecodeViewUpdatedEvent(reader);
    case kEventLogLineAdded:
      return DecodeLogLineEvent(reader);
    case kEventTokenAdded:
      return DecodeTokenAddedEvent(reader);
    case kEventTokenRemoved:
      return DecodeTokenRemovedEvent(reader);
    case kEventTokenUpdated:
      return DecodeTokenUpdatedEvent(reader);
    case kEventEncounterUpdated:
      return DecodeEncounterUpdatedEvent(reader);
    case kEventAoeUpdated:
      return DecodeAoeUpdatedEvent(reader);
    case kEventPingMarker:
      return DecodePingMarkerEvent(reader);
    case kEventMapBackgroundUpdated:
      return DecodeMapBackgroundUpdatedEvent(reader);
    case kEventRevealedUpdated:
      return DecodeRevealedUpdatedEvent(reader);
    case kEventFogChanged:
      return DecodeFogChangedEvent(reader);
    default:
      return std::nullopt;
  }
}

}  // namespace dnd
