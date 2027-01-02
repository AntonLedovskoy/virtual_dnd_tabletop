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
auto WriteFogRecords(ByteWriter& writer, const std::vector<FogRecord>& records)
    -> void {
  writer.U32(static_cast<std::uint32_t>(records.size()));
  for (const FogRecord& record : records) {
    writer.String(record.owner);
    writer.U32(static_cast<std::uint32_t>(record.explored.size()));
    writer.Bytes(record.explored.data(), record.explored.size());
  }
}

// Каждая запись обязана описывать ровно клетки этой карты: иначе файл чужой.

auto ReadFogRecords(ByteReader& reader, std::uint32_t map_cells,
                    std::vector<FogRecord>& records) -> bool {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxFogRecords) {
    return false;
  }
  records.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    FogRecord record;
    std::uint32_t cells = 0;
    if (!reader.String(record.owner, kMaxNameLength) || !reader.U32(cells) ||
        cells != map_cells || !reader.Bytes(cells, record.explored)) {
      return false;
    }
    records.push_back(std::move(record));
  }
  return true;
}

// Палитра урона карты: индекс 0 — «нет урона», остальные ссылаются клетки.

auto WriteHazards(ByteWriter& writer, const std::vector<HazardProfile>& hazards)
    -> void {
  writer.U32(static_cast<std::uint32_t>(hazards.size()));
  for (const HazardProfile& hazard : hazards) {
    writer.String(hazard.damage);
    writer.U8(static_cast<std::uint8_t>(hazard.type));
    writer.U8(hazard.triggers);
    writer.I32(hazard.save_dc);
    writer.U8(hazard.half_on_success ? 1 : 0);
  }
}

auto ReadHazards(ByteReader& reader, std::vector<HazardProfile>& hazards)
    -> bool {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count == 0 || count > kMaxHazards) {
    return false;
  }
  hazards.clear();
  hazards.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    HazardProfile hazard;
    std::uint8_t type = 0;
    std::uint8_t triggers = 0;
    std::uint8_t half = 0;
    if (!reader.String(hazard.damage, kMaxDamageExpression) ||
        !reader.U8(type) || !reader.U8(triggers) ||
        !reader.I32(hazard.save_dc) || !reader.U8(half)) {
      return false;
    }
    if (type > static_cast<std::uint8_t>(DamageType::kThunder) ||
        !IsValidHazardTriggers(triggers) || hazard.save_dc < 0 ||
        hazard.save_dc > 100 || half > 1 ||
        (i == kNoHazard && !hazard.damage.empty())) {
      return false;
    }
    DiceExpression expression;
    if (!hazard.damage.empty() &&
        !ParseDiceExpression(hazard.damage, expression)) {
      return false;
    }
    hazard.type = static_cast<DamageType>(type);
    hazard.triggers = triggers;
    hazard.half_on_success = half != 0;
    hazards.push_back(std::move(hazard));
  }
  return true;
}

auto WriteCellProps(ByteWriter& writer, const CellProps& props,
                    const SnapshotFormat& format) -> void {
  writer.U8(props.flags);
  writer.U8(static_cast<std::uint8_t>(props.water));
  writer.U8(props.current_dir);
  writer.U8(props.current_strength);
  writer.U8(props.hazard);
  writer.I32(props.slippery_dc);
  writer.U8(props.cover_sides);
  if (format.has_vision) {
    writer.U8(props.light);
    writer.U8(static_cast<std::uint8_t>(props.obscurement));
  }
}

auto ReadCellProps(ByteReader& reader, CellProps& props,
                   const std::vector<HazardProfile>& hazards,
                   const SnapshotFormat& format) -> bool {
  std::uint8_t flags = 0;
  std::uint8_t water = 0;
  std::uint8_t hazard = 0;
  std::uint8_t light = kAmbientLight;
  std::uint8_t obscurement = 0;
  if (!reader.U8(flags) || !reader.U8(water) || !reader.U8(props.current_dir) ||
      !reader.U8(props.current_strength) || !reader.U8(hazard) ||
      !reader.I32(props.slippery_dc) || !reader.U8(props.cover_sides)) {
    return false;
  }
  if (format.has_vision && (!reader.U8(light) || !reader.U8(obscurement))) {
    return false;
  }
  if ((flags & ~static_cast<unsigned>(kCellAllFlags)) != 0 || water > 2 ||
      props.current_dir > 8 || props.current_strength > 3 ||
      hazard >= hazards.size() || props.slippery_dc < 0 ||
      props.slippery_dc > 100 || !IsValidLightValue(light) ||
      !IsValidObscurement(obscurement)) {
    return false;
  }
  props.flags = flags;
  props.water = static_cast<WaterDepth>(water);
  props.hazard = hazard;
  props.light = light;
  props.obscurement = static_cast<Obscurement>(obscurement);
  return true;
}

auto DecodeSnapshotBody(const std::uint8_t* data, std::size_t size,
                        const SnapshotFormat& format)
    -> std::optional<GameSnapshot> {
  ByteReader reader(data, size);
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  if (!reader.U32(width) || !reader.U32(height)) {
    return std::nullopt;
  }
  if (width == 0 || height == 0 || width > kMaxDimension ||
      height > kMaxDimension) {
    return std::nullopt;
  }

  GridMap map(static_cast<int>(width), static_cast<int>(height));
  for (int y = 0; y < map.Height(); ++y) {
    for (int x = 0; x < map.Width(); ++x) {
      std::uint8_t terrain = 0;
      if (!reader.U8(terrain)) {
        return std::nullopt;
      }
      if (terrain >= kTerrainCount) {
        return std::nullopt;
      }
      map.SetTerrain(Cell{.x = x, .y = y}, static_cast<Terrain>(terrain));
    }
  }
  if (format.has_cell_props) {
    std::vector<HazardProfile> hazards;
    if (!ReadHazards(reader, hazards)) {
      return std::nullopt;
    }
    map.SetHazards(std::move(hazards));
    for (int y = 0; y < map.Height(); ++y) {
      for (int x = 0; x < map.Width(); ++x) {
        CellProps props;
        if (!ReadCellProps(reader, props, map.Hazards(), format)) {
          return std::nullopt;
        }
        map.SetProps(Cell{.x = x, .y = y}, props);
      }
    }
    if (format.has_vision) {
      std::uint8_t ambient = 0;
      if (!reader.U8(ambient) ||
          ambient > static_cast<std::uint8_t>(LightLevel::kBright)) {
        return std::nullopt;
      }
      map.SetAmbientLight(static_cast<LightLevel>(ambient));
    }
  }

  std::uint32_t token_count = 0;
  if (!reader.U32(token_count) || token_count > kMaxTokens) {
    return std::nullopt;
  }
  std::vector<Token> tokens;
  tokens.reserve(token_count);
  for (std::uint32_t i = 0; i < token_count; ++i) {
    Token token;
    if (!ReadToken(reader, token, format) || !map.Contains(token.cell)) {
      return std::nullopt;
    }
    tokens.push_back(std::move(token));
  }

  std::uint32_t next_token_id = 0;
  if (!reader.U32(next_token_id) || next_token_id == 0) {
    return std::nullopt;
  }
  Encounter encounter;
  AoeTemplate aoe;
  MapBackground background;
  if (!ReadEncounter(reader, encounter) || !ReadAoe(reader, aoe) ||
      !ReadMapBackground(reader, background)) {
    return std::nullopt;
  }

  std::uint32_t revealed_count = 0;
  const auto map_cells = static_cast<std::uint32_t>(map.Width()) *
                         static_cast<std::uint32_t>(map.Height());
  if (!reader.U32(revealed_count) || revealed_count > map_cells ||
      revealed_count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<Cell> revealed;
  revealed.reserve(revealed_count);
  for (std::uint32_t i = 0; i < revealed_count; ++i) {
    Cell cell;
    if (!ReadPosition(reader, cell) || !map.Contains(cell)) {
      return std::nullopt;
    }
    revealed.push_back(cell);
  }
  std::vector<FogRecord> fog;
  if (!ReadFogRecords(reader, map_cells, fog)) {
    return std::nullopt;
  }
  std::uint32_t game_time = 0;
  std::int32_t last_long_rest = -1;
  if (format.has_game_clock) {
    if (!reader.U32(game_time) || !reader.I32(last_long_rest) ||
        game_time > static_cast<std::uint32_t>(kMaxGameTimeSeconds) ||
        last_long_rest < -1) {
      return std::nullopt;
    }
    const auto last_rest_time = static_cast<std::int64_t>(last_long_rest);
    const auto scene_time = static_cast<std::int64_t>(game_time);
    if (last_rest_time >= 0 && last_rest_time > scene_time) {
      return std::nullopt;
    }
  }
  std::vector<ActiveEffect> effects;
  if (format.has_spells) {
    std::uint32_t effect_count = 0;
    if (reader.Remaining() >= 4 && reader.U32(effect_count) &&
        effect_count <= kMaxActiveEffects) {
      effects.reserve(effect_count);
      for (std::uint32_t i = 0; i < effect_count; ++i) {
        std::string effect_name;
        std::uint32_t caster = 0;
        std::int32_t x = 0;
        std::int32_t y = 0;
        AoeTemplate aoe;
        std::string effect_damage;
        std::uint8_t effect_damage_type = 0;
        std::int32_t effect_save_dc = 0;
        std::uint8_t effect_save_ability = 0;
        std::int32_t effect_seconds = 0;
        std::uint8_t effect_concentration = 0;
        std::uint8_t effect_obscurement = 0;
        std::uint8_t effect_light_override = 0;
        if (!reader.String(effect_name, kMaxSpellNameBytes) ||
            !reader.U32(caster) || !reader.I32(x) || !reader.I32(y) ||
            !ReadAoe(reader, aoe) ||
            !reader.String(effect_damage, kMaxSpellDamageLength) ||
            !reader.U8(effect_damage_type) || !reader.I32(effect_save_dc) ||
            !reader.U8(effect_save_ability) || !reader.I32(effect_seconds) ||
            !reader.U8(effect_concentration) ||
            !reader.U8(effect_obscurement) ||
            !reader.U8(effect_light_override)) {
          return std::nullopt;
        }
        if (!map.Contains(Cell{.x = x, .y = y}) || !IsValidAoe(aoe) ||
            effect_damage_type >= kDamageTypeCount ||
            effect_save_ability >= kAbilityCount || effect_save_dc < 0 ||
            effect_save_dc > kMaxSaveDc || effect_seconds < 0 ||
            effect_seconds > kMaxConditionSeconds ||
            effect_obscurement >
                static_cast<std::uint8_t>(Obscurement::kHeavy) ||
            effect_light_override > 3) {
          return std::nullopt;
        }
        effects.push_back(ActiveEffect{
            .name = std::move(effect_name),
            .caster = caster,
            .cell = Cell{.x = x, .y = y},
            .aoe = aoe,
            .damage = std::move(effect_damage),
            .damage_type = static_cast<DamageType>(effect_damage_type),
            .save_dc = effect_save_dc,
            .save_ability = static_cast<Ability>(effect_save_ability),
            .seconds = effect_seconds,
            .concentration = effect_concentration != 0,
            .obscurement = static_cast<Obscurement>(effect_obscurement),
            .light_override = effect_light_override,
        });
      }
    }
  }
  if (!reader.Done()) {
    return std::nullopt;
  }

  return GameSnapshot{
      .map = std::move(map),
      .tokens = std::move(tokens),
      .next_token_id = next_token_id,
      .encounter = std::move(encounter),
      .aoe = aoe,
      .background = std::move(background),
      .revealed = std::move(revealed),
      .fog = std::move(fog),
      .game_time_seconds = static_cast<int>(game_time),
      .last_long_rest_seconds = last_long_rest,
      .effects = std::move(effects),
  };
}
}  // namespace

auto ReadPosition(ByteReader& reader, Cell& cell) -> bool {
  std::int32_t x = 0;
  std::int32_t y = 0;
  if (!reader.I32(x) || !reader.I32(y)) {
    return false;
  }
  cell = Cell{.x = x, .y = y};
  return true;
}

auto WriteEncounter(ByteWriter& writer, const Encounter& encounter) -> void {
  writer.U8(encounter.active ? 1 : 0);
  writer.I32(encounter.round);
  writer.U32(static_cast<std::uint32_t>(encounter.order.size()));
  for (const TokenId id : encounter.order) {
    writer.U32(id);
  }
  writer.U32(static_cast<std::uint32_t>(encounter.turn_index));
}

auto ReadEncounter(ByteReader& reader, Encounter& encounter) -> bool {
  std::uint8_t active = 0;
  std::int32_t round = 0;
  std::uint32_t count = 0;
  if (!reader.U8(active) || !reader.I32(round) || !reader.U32(count) ||
      count > kMaxTokens) {
    return false;
  }
  std::vector<TokenId> order;
  order.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint32_t id = 0;
    if (!reader.U32(id)) {
      return false;
    }
    order.push_back(id);
  }
  std::uint32_t turn_index = 0;
  if (!reader.U32(turn_index)) {
    return false;
  }
  if (round < 0 || turn_index > count) {
    return false;
  }
  if (count == 0 && active != 0) {
    return false;
  }
  if (count > 0 && turn_index >= count) {
    return false;
  }
  encounter = Encounter{
      .active = active != 0,
      .round = round,
      .order = std::move(order),
      .turn_index = turn_index,
  };
  return true;
}

auto WriteAoe(ByteWriter& writer, const AoeTemplate& aoe) -> void {
  writer.U8(static_cast<std::uint8_t>(aoe.shape));
  writer.I32(aoe.origin.x);
  writer.I32(aoe.origin.y);
  writer.I32(aoe.direction);
  writer.I32(aoe.radius);
  writer.I32(aoe.width);
}

auto ReadAoe(ByteReader& reader, AoeTemplate& aoe) -> bool {
  std::uint8_t shape = 0;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t direction = 0;
  std::int32_t radius = 0;
  std::int32_t width = 0;
  if (!reader.U8(shape) || !reader.I32(x) || !reader.I32(y) ||
      !reader.I32(direction) || !reader.I32(radius) || !reader.I32(width)) {
    return false;
  }
  if (shape > static_cast<std::uint8_t>(AoeShape::kLine)) {
    return false;
  }
  const AoeTemplate decoded{
      .shape = static_cast<AoeShape>(shape),
      .origin = Cell{.x = x, .y = y},
      .direction = direction,
      .radius = radius,
      .width = width,
  };
  if (!IsValidAoe(decoded)) {
    return false;
  }
  aoe = decoded;
  return true;
}

auto WriteMapBackground(ByteWriter& writer, const MapBackground& background)
    -> void {
  writer.String(background.image);
  writer.I32(background.opacity);
  writer.I32(background.scale);
}

auto ReadMapBackground(ByteReader& reader, MapBackground& background) -> bool {
  std::string image;
  std::int32_t opacity = 0;
  std::int32_t scale = 0;
  if (!reader.String(image, kMaxImageNameLength) || !reader.I32(opacity) ||
      !reader.I32(scale)) {
    return false;
  }
  const MapBackground decoded{
      .image = std::move(image),
      .opacity = opacity,
      .scale = scale,
  };
  if (!IsValidMapBackground(decoded)) {
    return false;
  }
  background = decoded;
  return true;
}

auto EncodeSnapshot(const GameSnapshot& snapshot) -> std::vector<std::uint8_t> {
  return EncodeSnapshot(snapshot, SnapshotFormat{});
}

auto EncodeSnapshot(const GameSnapshot& snapshot, const SnapshotFormat& format)
    -> std::vector<std::uint8_t> {
  ByteWriter writer;
  writer.U32(static_cast<std::uint32_t>(snapshot.map.Width()));
  writer.U32(static_cast<std::uint32_t>(snapshot.map.Height()));
  for (int y = 0; y < snapshot.map.Height(); ++y) {
    for (int x = 0; x < snapshot.map.Width(); ++x) {
      writer.U8(static_cast<std::uint8_t>(
          snapshot.map.TerrainAt(Cell{.x = x, .y = y})));
    }
  }
  if (format.has_cell_props) {
    WriteHazards(writer, snapshot.map.Hazards());
    for (int y = 0; y < snapshot.map.Height(); ++y) {
      for (int x = 0; x < snapshot.map.Width(); ++x) {
        WriteCellProps(writer, snapshot.map.PropsAt(Cell{.x = x, .y = y}),
                       format);
      }
    }
    if (format.has_vision) {
      writer.U8(static_cast<std::uint8_t>(snapshot.map.AmbientLight()));
    }
  }
  writer.U32(static_cast<std::uint32_t>(snapshot.tokens.size()));
  for (const Token& token : snapshot.tokens) {
    WriteToken(writer, token, format);
  }
  writer.U32(snapshot.next_token_id);
  WriteEncounter(writer, snapshot.encounter);
  WriteAoe(writer, snapshot.aoe);
  WriteMapBackground(writer, snapshot.background);
  writer.U32(static_cast<std::uint32_t>(snapshot.revealed.size()));
  for (const Cell cell : snapshot.revealed) {
    writer.I32(cell.x);
    writer.I32(cell.y);
  }
  WriteFogRecords(writer, snapshot.fog);
  if (format.has_game_clock) {
    writer.U32(
        static_cast<std::uint32_t>(std::max(0, snapshot.game_time_seconds)));
    writer.I32(snapshot.last_long_rest_seconds);
  }
  // Длительные эффекты на сцене — сохранение 38 (идут вместе с книгой).
  if (format.has_spells) {
    writer.U32(static_cast<std::uint32_t>(snapshot.effects.size()));
    for (const ActiveEffect& effect : snapshot.effects) {
      writer.String(effect.name);
      writer.U32(effect.caster);
      writer.I32(effect.cell.x);
      writer.I32(effect.cell.y);
      WriteAoe(writer, effect.aoe);
      writer.String(effect.damage);
      writer.U8(static_cast<std::uint8_t>(effect.damage_type));
      writer.I32(effect.save_dc);
      writer.U8(static_cast<std::uint8_t>(effect.save_ability));
      writer.I32(effect.seconds);
      writer.U8(effect.concentration ? 1 : 0);
      writer.U8(static_cast<std::uint8_t>(effect.obscurement));
      writer.U8(effect.light_override);
    }
  }
  return writer.Data();
}

auto DecodeSnapshot(const std::uint8_t* data, std::size_t size,
                    const SnapshotFormat& format)
    -> std::optional<GameSnapshot> {
  if (const auto decoded = DecodeSnapshotBody(data, size, format);
      decoded.has_value()) {
    return decoded;
  }
  // Старый файл без блока заклинаний/эффектов: с has_spells=true декодер
  // уходит в revealed/туман-хвост как в книгу и обрывается. Повторяем в
  // legacy-формате с того же начала потока — один поток не неоднозначен.
  if (format.has_spells) {
    SnapshotFormat legacy = format;
    legacy.has_spells = false;
    return DecodeSnapshotBody(data, size, legacy);
  }
  return std::nullopt;
}

auto EncodeFog(const FogSnapshot& fog) -> std::vector<std::uint8_t> {
  ByteWriter writer;
  writer.U32(static_cast<std::uint32_t>(fog.width));
  writer.U32(static_cast<std::uint32_t>(fog.height));
  writer.Raw(fog.visible);
  writer.Raw(fog.explored);
  writer.Raw(fog.light);
  return writer.Data();
}

auto DecodeFog(const std::uint8_t* data, std::size_t size)
    -> std::optional<FogSnapshot> {
  ByteReader reader(data, size);
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  if (!reader.U32(width) || !reader.U32(height)) {
    return std::nullopt;
  }
  if (width == 0 || height == 0 || width > kMaxDimension ||
      height > kMaxDimension) {
    return std::nullopt;
  }
  const auto cells = width * height;
  if (reader.Remaining() != static_cast<std::size_t>(cells) * 3) {
    return std::nullopt;
  }

  FogSnapshot fog;
  fog.width = static_cast<int>(width);
  fog.height = static_cast<int>(height);
  if (!reader.Bytes(cells, fog.visible) || !reader.Bytes(cells, fog.explored) ||
      !reader.Bytes(cells, fog.light) || !reader.Done()) {
    return std::nullopt;
  }
  for (const std::uint8_t level : fog.light) {
    if (level > static_cast<std::uint8_t>(LightLevel::kBright)) {
      return std::nullopt;
    }
  }
  return fog;
}

}  // namespace dnd
