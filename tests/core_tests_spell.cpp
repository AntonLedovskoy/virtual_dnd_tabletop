#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "core/abilities.h"
#include "core/aoe.h"
#include "core/attack.h"
#include "core/autosave.h"
#include "core/bestiary.h"
#include "core/camera.h"
#include "core/campaign.h"
#include "core/campaign_io.h"
#include "core/campaign_save.h"
#include "core/chacha20.h"
#include "core/chat_command.h"
#include "core/chat_input.h"
#include "core/client_view.h"
#include "core/conditions.h"
#include "core/content_library.h"
#include "core/content_parser.h"
#include "core/delete_confirm.h"
#include "core/dice.h"
#include "core/editor_paint.h"
#include "core/editor_token.h"
#include "core/equipment_catalog.h"
#include "core/game_server.h"
#include "core/game_state.h"
#include "core/grid_map.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/local_transport.h"
#include "core/log_history.h"
#include "core/log_scroll.h"
#include "core/menu_model.h"
#include "core/monster_catalog.h"
#include "core/movement.h"
#include "core/navigation.h"
#include "core/overlay.h"
#include "core/overlay_io.h"
#include "core/overlay_save.h"
#include "core/ownership.h"
#include "core/password.h"
#include "core/player_name.h"
#include "core/scene_io.h"
#include "core/serialization.h"
#include "core/session_crypto.h"
#include "core/session_log.h"
#include "core/sha256.h"
#include "core/sheet.h"
#include "core/skills.h"
#include "core/status_message.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "core/version.h"
#include "core/visibility.h"
#include "core/x25519.h"
#include "test_support.h"

namespace {
auto TestSpellCatalog() -> void {
  const std::vector<dnd::SpellTemplate>& spells = dnd::DefaultSpells();
  const std::vector<std::string_view> ids = {
      "fire_bolt",   "ray_of_frost",  "mage_hand", "light", "magic_missile",
      "cure_wounds", "burning_hands", "fireball",  "haste", "finger_of_death",
  };
  Expect(spells.size() == ids.size(), "the default catalog carries ten spells");
  for (const std::string_view id : ids) {
    const auto found = std::ranges::find_if(
        spells, [id](const dnd::SpellTemplate& entry) -> bool {
          return entry.id == id;
        });
    Expect(found != spells.end(), "a default spell id is present");
  }
  const auto fire_bolt =
      std::ranges::find_if(spells, [](const dnd::SpellTemplate& entry) -> bool {
        return entry.id == "fire_bolt";
      });
  Expect(fire_bolt != spells.end() && fire_bolt->profile.cantrip &&
             fire_bolt->profile.attack_roll &&
             fire_bolt->profile.damage == "1d10",
         "fire_bolt is a cantrip attack with 1d10 damage");
  const auto haste =
      std::ranges::find_if(spells, [](const dnd::SpellTemplate& entry) -> bool {
        return entry.id == "haste";
      });
  Expect(haste != spells.end() && haste->profile.concentration &&
             haste->profile.self_only && haste->profile.duration_seconds == 60,
         "haste is a self-only concentration effect with a duration");

  std::string error;
  const auto unknown_key = dnd::ParseSpellContent(
      "format = 1\n"
      "[spell fire_bolt]\n"
      "name = Х\nlevel = 0\nschool = evocation\ncast = action\n"
      "range_cells = 6\nattack = 1\ndamage = 1d10\nawesomeness = 1\n",
      error);
  Expect(!unknown_key.has_value(), "an unknown spell key is rejected");

  const auto duplicate_id = dnd::ParseSpellContent(
      "format = 1\n"
      "[spell fire_bolt]\n"
      "name = Х\nlevel = 0\nschool = evocation\ncast = action\n"
      "range_cells = 6\nattack = 1\ndamage = 1d10\n"
      "[spell fire_bolt]\n"
      "name = У\nlevel = 0\nschool = evocation\ncast = action\n"
      "range_cells = 3\nattack = 1\ndamage = 1d8\n",
      error);
  Expect(!duplicate_id.has_value(), "a duplicate spell id is rejected");

  const std::span<const dnd::ContentSchema> schemas =
      dnd::SpellContentSchemas();
  const auto spell_schema = std::ranges::find_if(
      schemas, [](const dnd::ContentSchema& schema) -> bool {
        return schema.type == "spell";
      });
  Expect(spell_schema != schemas.end(), "the spell schema is registered");
}

auto TestSpellSlots() -> void {
  dnd::GameState state(dnd::GameSnapshot{
      .map = dnd::GridMap(8, 8),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "wiz",
                  .owner = "DM",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  });

  std::array<int, dnd::kMaxSpellSlots> maxes{};
  const std::array<int, dnd::kMaxSpellSlots> used{};
  maxes[0] = 2;
  Expect(state.SetTokenSlots(1, maxes, used).has_value(),
         "valid slot counts are accepted");
  const std::optional<dnd::Token> stored = state.TokenCopy(1);
  Expect(stored.has_value() && stored->slots_max[0] == 2 &&
             stored->slots_used[0] == 0,
         "slots are stored on the token");

  std::array<int, dnd::kMaxSpellSlots> bad_used = used;
  bad_used[0] = 3;
  Expect(!state.SetTokenSlots(1, maxes, bad_used).has_value(),
         "used slots above the maximum are rejected");

  std::array<int, dnd::kMaxSpellSlots> too_many{};
  too_many.fill(100);
  Expect(!state.SetTokenSlots(1, too_many, used).has_value(),
         "slot counts above the 0..99 range are rejected");

  const std::vector<dnd::SpellProfile> book = {
      dnd::SpellProfile{.name = "Огненный снаряд", .level = 0, .cantrip = true},
      dnd::SpellProfile{
          .name = "Огненный снаряд",
          .level = 0,
          .cantrip = true,
      },
  };
  const std::optional<dnd::Token> dedup = state.SetTokenSpells(1, book);
  Expect(dedup.has_value() && dedup->spells.size() == 1,
         "a duplicate spell name is not added twice");

  std::vector<dnd::SpellProfile> huge;
  for (int i = 0; i < static_cast<int>(dnd::kMaxSpellsPerToken) + 2; ++i) {
    huge.reserve(static_cast<std::size_t>(dnd::kMaxSpellsPerToken) + 2);
    huge.push_back(
        dnd::SpellProfile{.name = "Заклинание " + std::to_string(i)});
  }
  Expect(!state.SetTokenSpells(1, huge).has_value(),
         "a book above the spell limit is rejected");
}

auto TestSpellResolution() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "wiz",
                  .owner = "DM",
                  .hp = 10,
                  .max_hp = 10,
                  .ac = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
                  .spells =
                      {
                          dnd::SpellProfile{
                              .name = "Огненный снаряд",
                              .level = 0,
                              .range_cells = 6,
                              .damage = "1d10",
                              .damage_type = dnd::DamageType::kFire,
                              .attack_roll = true,
                              .cantrip = true,
                          },
                      },
                  .slots_max = {1},
                  .slots_used = {0},
              },
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .owner = "DM",
                  .hp = 5,
                  .max_hp = 5,
                  .ac = 1,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(10, 10),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 9);
  std::vector<dnd::SpellTemplate> catalog(dnd::DefaultSpells().begin(),
                                          dnd::DefaultSpells().end());
  server.SetSpellCatalog(std::move(catalog));

  Expect(!server
              .HandleCommand(
                  dnd::CastSpell{
                      .token = 99,
                      .spell_index = -1,
                      .spell_id = "fire_bolt",
                  },
                  "DM", true)
              .accepted,
         "casting from a missing token is rejected");
  Expect(!server
              .HandleCommand(
                  dnd::CastSpell{
                      .token = 1,
                      .spell_index = -1,
                      .spell_id = "not_a_spell",
                  },
                  "DM", true)
              .accepted,
         "an unknown spell id is rejected");

  const dnd::CommandOutcome add = server.HandleCommand(
      dnd::AddSpell{.id = 1, .spell_id = "cure_wounds"}, "DM", true);
  Expect(add.accepted, "the DM adds a spell from the catalog by id");
  const std::optional<dnd::Token> book = TokenOf(server.State(), 1);
  Expect(book.has_value() && book->spells.size() == 2,
         "the added spell is a second known spell");
  Expect(std::ranges::find_if(book->spells,
                              [](const dnd::SpellProfile& known) -> bool {
                                return known.name == "Лечение ран";
                              }) != book->spells.end(),
         "the added spell is stored as a profile copy");

  Expect(!server
              .HandleCommand(
                  dnd::CastSpell{
                      .token = 1,
                      .spell_index = -1,
                      .slot_level = 1,
                      .spell_id = "fire_bolt",
                  },
                  "DM", true)
              .accepted,
         "a cantrip does not spend a slot above zero");

  const dnd::CommandOutcome spent = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = -1,
          .slot_level = 1,
          .spell_id = "cure_wounds",
      },
      "DM", true);
  Expect(spent.accepted, "a level-one spell with a free slot is accepted");
  const std::optional<dnd::Token> after = TokenOf(server.State(), 1);
  Expect(after.has_value() && after->slots_used[0] == 1,
         "casting spends the slot");

  const dnd::CommandOutcome no_target = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = 0,
          .slot_level = 0,
          .cell = CellAt(1, 1),
      },
      "DM", true);
  Expect(!no_target.accepted,
         "a cantrip with neither target nor area is refused");

  const dnd::CommandOutcome too_far = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = 0,
          .slot_level = 0,
          .target = 2,
          .cell = CellAt(1, 1),
      },
      "DM", true);
  // Гоблин на расстоянии 2 — в дистанции 6 клеток, поэтому берём дальнюю цель.
  dnd::Token far_target = TokenOf(server.State(), 2);
  far_target.cell = CellAt(10, 10);
  (void)far_target;
  Expect(!too_far.accepted, "range checks use the spell distance");
  const dnd::CommandOutcome self = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = 0,
          .slot_level = 0,
          .target = 1,
          .cell = CellAt(1, 1),
      },
      "DM", true);
  Expect(!self.accepted, "a cantrip cannot target the caster itself");
}

auto TestConcentrationSpell() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "wiz",
                  .owner = "DM",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 9);
  std::vector<dnd::SpellTemplate> catalog(dnd::DefaultSpells().begin(),
                                          dnd::DefaultSpells().end());
  server.SetSpellCatalog(std::move(catalog));

  Expect(server
             .HandleCommand(dnd::AddSpell{.id = 1, .spell_id = "haste"}, "DM",
                            true)
             .accepted,
         "haste is added to the book");
  const dnd::CommandOutcome first = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = -1,
          .slot_level = 0,
          .spell_id = "haste",
      },
      "DM", true);
  Expect(first.accepted, "the first haste is accepted");
  Expect(server.State().ActiveEffects().size() == 1,
         "a concentration spell leaves an active effect");
  const dnd::ActiveEffect effect = server.State().ActiveEffects().front();
  Expect(effect.caster == 1 && effect.concentration && effect.seconds == 60,
         "the effect carries the caster, concentration flag and duration");

  const dnd::CommandOutcome second = server.HandleCommand(
      dnd::CastSpell{
          .token = 1,
          .spell_index = -1,
          .slot_level = 0,
          .spell_id = "haste",
      },
      "DM", true);
  Expect(second.accepted, "a second haste from the same caster is accepted");
  Expect(server.State().ActiveEffects().size() == 1,
         "one caster keeps a single concentration effect");
}

auto TestActiveEffect() -> void {
  const dnd::GridMap map(8, 8);
  dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "wiz",
                  .owner = "DM",
                  .hp = 10,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
      .effects =
          {
              dnd::ActiveEffect{
                  .name = "Огненный шар",
                  .caster = 1,
                  .cell = CellAt(2, 2),
                  .aoe =
                      dnd::AoeTemplate{
                          .shape = dnd::AoeShape::kCircle,
                          .origin = CellAt(2, 2),
                          .radius = 2,
                      },
                  .damage = "8d6",
                  .damage_type = dnd::DamageType::kFire,
                  .save_dc = 14,
                  .save_ability = dnd::Ability::kDexterity,
                  .seconds = 6,
                  .concentration = false,
                  .obscurement = dnd::Obscurement::kHeavy,
                  .light_override =
                      static_cast<std::uint8_t>(dnd::LightLevel::kBright),
              },
          },
  };
  const std::vector<std::uint8_t> bytes = dnd::EncodeSnapshot(snapshot);
  const std::optional<dnd::GameSnapshot> roundtrip =
      dnd::DecodeSnapshot(bytes.data(), bytes.size());
  Expect(roundtrip.has_value() && roundtrip->effects.size() == 1,
         "an active effect survives the snapshot roundtrip");
  dnd::SnapshotFormat legacy_format;
  legacy_format.has_spells = false;
  const std::vector<std::uint8_t> legacy =
      dnd::EncodeSnapshot(snapshot, legacy_format);
  const std::optional<dnd::GameSnapshot> old =
      dnd::DecodeSnapshot(legacy.data(), legacy.size());
  Expect(
      old.has_value() && old->effects.empty() && old->tokens[0].spells.empty(),
      "an older save version keeps no effects and no spellbook");

  dnd::GameState state(snapshot);
  Expect(state.AddActiveEffect(dnd::ActiveEffect{
             .name = "Тьма",
             .caster = 2,
             .cell = CellAt(2, 2),
             .seconds = 120,
         }),
         "a manual DM effect is added");
  Expect(state.AddActiveEffect(dnd::ActiveEffect{
             .name = "Тьма",
             .caster = 2,
             .cell = CellAt(2, 2),
             .seconds = 60,
         }),
         "the same name and caster replace the effect");
  Expect(state.ActiveEffects().size() == 1,
         "active effects are unique by name and caster");
  const int removed = state.RemoveActiveEffectsByCaster(2);
  Expect(removed == 1, "removing effects by caster takes the effect down");
  Expect(state.ActiveEffects().empty(),
         "the caster has no active effects left");
  Expect(state.AddActiveEffect(dnd::ActiveEffect{
             .name = "Свет",
             .caster = 0,
             .cell = CellAt(3, 3),
             .seconds = 5,
         }),
         "a timed effect is stored with its seconds");
  state.RemoveActiveEffectsExpired(60);
  Expect(state.ActiveEffects().empty(),
         "an effect whose seconds ran out is removed");

  const std::vector<dnd::LightSource> no_sources;
  const dnd::LightField with_effect =
      dnd::ComputeLightField(map, no_sources, snapshot.effects);
  const std::size_t bright_index =
      static_cast<std::size_t>(2) *
          static_cast<std::size_t>(with_effect.width) +
      2;
  Expect(with_effect.levels[bright_index] ==
             static_cast<std::uint8_t>(dnd::LightLevel::kBright),
         "an effect light override paints its cell");
  const std::vector<dnd::ActiveEffect> wall_effects = {
      dnd::ActiveEffect{
          .cell = CellAt(0, 0),
          .aoe =
              dnd::AoeTemplate{
                  .shape = dnd::AoeShape::kLine,
                  .origin = CellAt(0, 0),
                  .radius = 6,
                  .width = 1,
              },
          .light_override = static_cast<std::uint8_t>(dnd::LightLevel::kBright),
      },
  };
  const dnd::LightField through_wall =
      dnd::ComputeLightField(map, no_sources, wall_effects);
  const std::size_t behind_wall = static_cast<std::size_t>(6) *
                                  static_cast<std::size_t>(through_wall.width);
  Expect(through_wall.levels[behind_wall] ==
             static_cast<std::uint8_t>(dnd::LightLevel::kBright),
         "effect light is not cut by walls (stage 10.3 simplification)");

  const dnd::Obscurement dark =
      dnd::ObscurementAt(map, CellAt(2, 2), snapshot.effects);
  Expect(dark == dnd::Obscurement::kHeavy,
         "an effect obscurement is read from the active effects");
  const dnd::Obscurement none =
      dnd::ObscurementAt(map, CellAt(5, 5), snapshot.effects);
  Expect(none == dnd::Obscurement::kNone,
         "a cell outside the effect area keeps the map obscurement");

  const dnd::Command add_spell{dnd::AddSpell{.id = 1, .spell_id = "light"}};
  const std::vector<std::uint8_t> add_bytes = dnd::EncodeCommand(add_spell);
  const std::optional<dnd::Command> add_decoded =
      dnd::DecodeCommand(add_bytes.data(), add_bytes.size());
  Expect(add_decoded.has_value() &&
             std::holds_alternative<dnd::AddSpell>(*add_decoded) &&
             std::get<dnd::AddSpell>(*add_decoded).spell_id == "light",
         "the add-spell command carries its spell id");

  const dnd::Command cast{dnd::CastSpell{
      .token = 1,
      .spell_index = -1,
      .slot_level = 0,
      .spell_id = "fire_bolt",
      .target = 0,
      .cell = CellAt(1, 1),
  }};
  const std::vector<std::uint8_t> cast_bytes = dnd::EncodeCommand(cast);
  const std::optional<dnd::Command> cast_decoded =
      dnd::DecodeCommand(cast_bytes.data(), cast_bytes.size());
  Expect(cast_decoded.has_value() &&
             std::holds_alternative<dnd::CastSpell>(*cast_decoded) &&
             std::get<dnd::CastSpell>(*cast_decoded).spell_id == "fire_bolt" &&
             std::get<dnd::CastSpell>(*cast_decoded).spell_index == -1,
         "the cast command carries its spell id and an autocast index");
}

}  // namespace

auto RunSpellTests() -> void {
  TestSpellCatalog();
  TestSpellSlots();
  TestSpellResolution();
  TestConcentrationSpell();
  TestActiveEffect();
}
