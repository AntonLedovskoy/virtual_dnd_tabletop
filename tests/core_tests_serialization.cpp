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
auto TestSaveLoadRoundtrip() -> void {
  dnd::GridMap map(6, 4);
  map.SetBlocked(CellAt(2, 1), true);
  map.SetTerrain(CellAt(4, 1), dnd::Terrain::kLava);
  map.SetTerrain(CellAt(5, 2), dnd::Terrain::kTree);
  dnd::CellProps props = map.PropsAt(CellAt(0, 3));
  props.flags = dnd::kCellRoad | dnd::kCellClimbable;
  props.water = dnd::WaterDepth::kShallow;
  props.current_dir = 2;
  props.current_strength = 3;
  props.slippery_dc = 15;
  props.hazard = 2;
  props.light = static_cast<std::uint8_t>(dnd::LightLevel::kDim);
  props.obscurement = dnd::Obscurement::kHeavy;
  dnd::SetCoverOnSide(props.cover_sides, 1, dnd::CoverLevel::kHalf);
  dnd::SetCoverOnSide(props.cover_sides, 2, dnd::CoverLevel::kThreeQuarters);
  map.SetProps(CellAt(0, 3), props);
  map.SetAmbientLight(dnd::LightLevel::kDim);
  const std::vector<std::uint8_t> party_fog(24, 0);
  std::vector<std::uint8_t> alice_fog(24, 0);
  alice_fog[13] = 1;
  const dnd::GameSnapshot original{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 4,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 7,
                  .max_hp = 12,
                  .temp_hp = 3,
                  .hit_die = 10,
                  .con_modifier = 2,
                  .auto_hp = true,
                  .hit_dice_count = 1,
                  .hit_dice_spent = 2,
                  .initiative = 15,
                  .ac = 16,
                  .speed = 9,
                  .swim_speed = 4,
                  .climb_speed = 2,
                  .darkvision_cells = 4,
                  .light_bright_cells = 2,
                  .light_dim_cells = 4,
                  .notes = "Атака: +5, 1d8+3",
                  .attack_bonus = 5,
                  .save_bonus = 2,
                  .damage = "1d8+3 огонь",
                  .resist = dnd::DamageTypeBit(dnd::DamageType::kFire),
                  .vulnerable = dnd::DamageTypeBit(dnd::DamageType::kCold),
                  .immune = dnd::DamageTypeBit(dnd::DamageType::kPoison),
                  .attack_range = 3,
                  .conditions =
                      {
                          dnd::Condition{"испуган", 0, 0, 6},
                          dnd::Condition{"сбит с ног"},
                          dnd::Condition{"концентрация", 60, 12},
                      },
                  .xp = 900,
                  .movement_used = 4,
                  .diagonal_parity = 1,
                  .kind = dnd::TokenKind::kPlayer,
                  .color = 0x507AC8U,
                  .portrait = "hero.png",
                  .cell = CellAt(1, 1),
                  .hazards_done = {1, 5},
              },
              dnd::Token{
                  .id = 6,
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(3, 2),
              },
          },
      .next_token_id = 7,
      .encounter =
          dnd::Encounter{
              .active = true,
              .round = 3,
              .order = {4, 6},
              .turn_index = 1,
          },
      .aoe =
          dnd::AoeTemplate{
              .shape = dnd::AoeShape::kCone,
              .origin = CellAt(2, 2),
              .direction = 5,
              .radius = 4,
              .width = 3,
          },
      .background =
          dnd::MapBackground{
              .image = "dungeon.png",
              .opacity = 60,
              .scale = 140,
          },
      .revealed = {CellAt(0, 0), CellAt(5, 3)},
      .fog =
          {
              dnd::FogRecord{.owner = {}, .explored = party_fog},
              dnd::FogRecord{.owner = "alice", .explored = alice_fog},
          },
      .game_time_seconds = 12345,
      .last_long_rest_seconds = 12000,
  };

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_save.bin";

  Expect(dnd::WriteSnapshot(original, path), "snapshot writes");
  const std::optional<dnd::GameSnapshot> loaded = dnd::ReadSnapshot(path);
  Expect(loaded.has_value(), "snapshot reads back");
  if (loaded.has_value()) {
    Expect(loaded->map.Width() == 6 && loaded->map.Height() == 4,
           "dimensions survive the roundtrip");
    Expect(loaded->map.IsBlocked(CellAt(2, 1)), "walls survive the roundtrip");
    Expect(!loaded->map.IsBlocked(CellAt(4, 1)) &&
               loaded->map.TerrainAt(CellAt(4, 1)) == dnd::Terrain::kLava,
           "lava survives the roundtrip");
    Expect(loaded->map.HazardAt(CellAt(4, 1)) != nullptr,
           "lava keeps its default damage profile");
    Expect(loaded->map.IsDifficultTerrain(CellAt(5, 2)),
           "trees survive the roundtrip");
    const dnd::CellProps& loaded_props = loaded->map.PropsAt(CellAt(0, 3));
    Expect(loaded_props.flags == (dnd::kCellRoad | dnd::kCellClimbable) &&
               loaded_props.water == dnd::WaterDepth::kShallow &&
               loaded_props.current_dir == 2 &&
               loaded_props.current_strength == 3 &&
               loaded_props.slippery_dc == 15 && loaded_props.hazard == 2 &&
               dnd::CoverOnSide(loaded_props.cover_sides, 1) ==
                   dnd::CoverLevel::kHalf &&
               dnd::CoverOnSide(loaded_props.cover_sides, 2) ==
                   dnd::CoverLevel::kThreeQuarters,
           "cell properties survive the roundtrip");
    Expect(loaded_props.light ==
                   static_cast<std::uint8_t>(dnd::LightLevel::kDim) &&
               loaded_props.obscurement == dnd::Obscurement::kHeavy,
           "cell light and obscurement survive the roundtrip");
    Expect(loaded->map.AmbientLight() == dnd::LightLevel::kDim,
           "the map ambient light survives the roundtrip");
    Expect(loaded->tokens.size() == 2, "token count survives the roundtrip");
    Expect(loaded->tokens.front().name == "hero", "token name survives");
    Expect(loaded->revealed.size() == 2 &&
               loaded->revealed.front() == CellAt(0, 0) &&
               loaded->revealed.back() == CellAt(5, 3),
           "revealed cells survive the roundtrip");
    Expect(loaded->fog.size() == 2 && loaded->fog.front().owner.empty(),
           "the party fog survives the roundtrip");
    Expect(loaded->fog.size() == 2 && loaded->fog.back().owner == "alice",
           "the player fog survives the roundtrip");
    Expect(loaded->fog.size() == 2 &&
               loaded->fog.back().explored.size() == 24 &&
               loaded->fog.back().explored[13] == 1,
           "explored cells survive the roundtrip");
    Expect(loaded->game_time_seconds == 12345 &&
               loaded->last_long_rest_seconds == 12000,
           "the game clock and long rest time survive the roundtrip");
    Expect(loaded->tokens.front().owner == "alice", "token owner survives");
    Expect(loaded->tokens.front().hp == 7, "token hp survives");
    Expect(loaded->tokens.front().xp == 900, "token xp survives");
    Expect(loaded->tokens.front().hit_die == 10 &&
               loaded->tokens.front().con_modifier == 2,
           "hit die and Constitution survive the roundtrip");
    Expect(loaded->tokens.front().hit_dice_spent == 2,
           "spent hit dice survive the roundtrip");
    Expect(loaded->tokens.front().diagonal_parity == 1,
           "the legacy diagonal parity field survives the roundtrip");
    Expect(loaded->tokens.front().max_hp == 12, "token max hp survives");
    Expect(loaded->tokens.front().temp_hp == 3, "token temporary hp survives");
    Expect(loaded->tokens.front().initiative == 15,
           "token initiative survives");
    Expect(loaded->tokens.front().ac == 16, "token AC survives");
    Expect(loaded->tokens.front().speed == 9, "token speed survives");
    Expect(loaded->tokens.front().notes == "Атака: +5, 1d8+3",
           "token notes survive");
    Expect(loaded->tokens.front().attack_bonus == 5,
           "token attack bonus survives");
    Expect(loaded->tokens.front().save_bonus == 2, "token save bonus survives");
    Expect(loaded->tokens.front().damage == "1d8+3 огонь",
           "token damage expression survives");
    Expect(loaded->tokens.front().resist ==
                   dnd::DamageTypeBit(dnd::DamageType::kFire) &&
               loaded->tokens.front().vulnerable ==
                   dnd::DamageTypeBit(dnd::DamageType::kCold) &&
               loaded->tokens.front().immune ==
                   dnd::DamageTypeBit(dnd::DamageType::kPoison),
           "damage defences survive the roundtrip");
    Expect(loaded->tokens.front().attack_range == 3,
           "attack range survives the roundtrip");
    Expect(loaded->tokens.front().swim_speed == 4 &&
               loaded->tokens.front().climb_speed == 2,
           "swim and climb speeds survive the roundtrip");
    Expect(loaded->tokens.front().darkvision_cells == 4 &&
               loaded->tokens.front().light_bright_cells == 2 &&
               loaded->tokens.front().light_dim_cells == 4,
           "darkvision and token light survive the roundtrip");
    Expect(
        loaded->tokens.front().hazards_done == std::vector<std::uint8_t>{1, 5},
        "hazards fired this turn survive the roundtrip");
    Expect(loaded->tokens.front().conditions.size() == 3 &&
               loaded->tokens.front().conditions.back().seconds == 60 &&
               loaded->tokens.front().conditions.back().save_dc == 12,
           "condition duration and КС survive the roundtrip");
    Expect(loaded->tokens.front().conditions.size() == 3 &&
               loaded->tokens.front().conditions.front().source_id == 6,
           "token conditions and their source survive");
    Expect(loaded->tokens.front().movement_used == 4,
           "token spent movement survives");
    Expect(loaded->tokens.front().kind == dnd::TokenKind::kPlayer,
           "token kind survives");
    Expect(loaded->tokens.front().color == 0x507AC8U, "token colour survives");
    Expect(loaded->tokens.front().auto_hp &&
               loaded->tokens.front().hit_dice_count == 1,
           "auto hit points and the monster hit dice count survive");
    Expect(loaded->tokens.front().portrait == "hero.png",
           "token portrait survives");
    Expect(loaded->tokens.front().cell == CellAt(1, 1), "token cell survives");
    Expect(loaded->next_token_id == 7, "next token id survives");
    Expect(loaded->encounter.active && loaded->encounter.round == 3,
           "encounter survives the roundtrip");
    Expect(loaded->encounter.order == std::vector<dnd::TokenId>{4, 6} &&
               loaded->encounter.turn_index == 1,
           "turn order survives the roundtrip");
    Expect(loaded->aoe == original.aoe, "aoe template survives the roundtrip");
    Expect(loaded->background.image == "dungeon.png" &&
               loaded->background.opacity == 60 &&
               loaded->background.scale == 140,
           "map background survives the roundtrip");
  }

  std::filesystem::remove(path);
  Expect(!dnd::ReadSnapshot(path).has_value(), "missing file is rejected");

  const std::filesystem::path bad_path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_bad.bin";
  {
    std::ofstream out(bad_path, std::ios::binary | std::ios::trunc);
    out.write("nope", 4);
  }
  Expect(!dnd::ReadSnapshot(bad_path).has_value(), "bad magic is rejected");
  std::filesystem::remove(bad_path);
}

// Заголовок файла версии: magic, версия, размер, payload. Пишем вручную,
// чтобы проверить чтение файлов прошлых релизов, а не только roundtrip.

auto TestReadsPreviousVersions() -> void {
  dnd::GridMap old_map(5, 4);
  old_map.SetAmbientLight(dnd::LightLevel::kDim);
  dnd::CellProps old_props = old_map.PropsAt(CellAt(0, 0));
  old_props.light = static_cast<std::uint8_t>(dnd::LightLevel::kDark);
  old_props.obscurement = dnd::Obscurement::kHeavy;
  old_map.SetProps(CellAt(0, 0), old_props);
  const dnd::GameSnapshot original{
      .map = old_map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .hp = 5,
                  .max_hp = 10,
                  .auto_hp = true,
                  .hit_dice_count = 3,
                  .hit_dice_spent = 1,
                  .darkvision_cells = 4,
                  .light_bright_cells = 2,
                  .light_dim_cells = 4,
                  .skill_bonus = 4,
                  .skill_proficiency = dnd::SkillBit(dnd::Skill::kStealth),
                  .resist = dnd::DamageTypeBit(dnd::DamageType::kFire),
                  .attack_range = 3,
                  .conditions =
                      {
                          dnd::Condition{"испуган", 60, 12, 2,
                                         dnd::Ability::kWisdom},
                      },
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
                  .action_used = true,
                  .dodging = true,
                  .helped = true,
                  .readied = true,
                  .hidden = true,
                  .stealth_total = 17,
                  .abilities =
                      dnd::AbilityScores{
                          .strength = 16,
                          .dexterity = 14,
                          .constitution = 12,
                          .intelligence = 8,
                          .wisdom = 18,
                          .charisma = 10,
                      },
                  .save_proficiency =
                      dnd::AbilitySaveBit(dnd::Ability::kConstitution),
                  .ability_mode = true,
                  .attacks =
                      {
                          dnd::AttackProfile{
                              .name = "Глефа",
                              .ability = dnd::WeaponAbility::kStrength,
                              .damage = "1d10",
                              .damage_type = dnd::DamageType::kSlashing,
                              .reach_cells = 2,
                              .properties = static_cast<dnd::WeaponProperties>(
                                  dnd::WeaponProperty::kReach),
                              .weight_lb = 6,
                          },
                      },
                  .attack_index = 0,
                  .armor =
                      dnd::ArmorProfile{
                          .name = "Кольчуга",
                          .ac_base = 16,
                          .strength_req = 13,
                          .stealth_disadvantage = true,
                          .weight_lb = 55,
                      },
                  .shield = true,
                  .auto_ac = true,
                  .items =
                      {
                          dnd::ItemEntry{
                              .name = "Верёвка",
                              .quantity = 2,
                              .weight_lb = 5,
                          },
                      },
                  .ammo = 17,
                  .ammo_spent = 3,
                  .equip_used = true,
                  .loading_used = true,
                  .heroic_inspiration = true,
                  .inspiration_armed = true,
                  .class_name = "Воин",
              },
          },
      .next_token_id = 2,
      .game_time_seconds = 7200,
      .last_long_rest_seconds = 3600,
  };
  constexpr std::uint32_t save_magic = 0x53444E44U;
  constexpr std::uint32_t campaign_magic = 0x43444E44U;
  const std::filesystem::path save_path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_old_save.bin";

  for (std::uint32_t version = dnd::kMinSaveVersion;
       version <= dnd::kSaveVersion; ++version) {
    WriteVersionedFile(save_path, save_magic, version,
                       dnd::EncodeSnapshotAs(original, version));
    const std::optional<dnd::GameSnapshot> loaded =
        dnd::ReadSnapshot(save_path);
    Expect(loaded.has_value(), "a previous save version reads back");
    if (!loaded.has_value()) {
      continue;
    }
    const dnd::Token& token = loaded->tokens.front();
    Expect(token.conditions.size() == 1 &&
               token.conditions.front().seconds == 60 &&
               token.conditions.front().save_dc == 12,
           "condition duration and КС survive previous versions");
    Expect(token.conditions.front().source_id == (version >= 35 ? 2U : 0U),
           "the condition source appears with its version");
    Expect(token.conditions.front().save_ability ==
               (version >= 36 ? dnd::Ability::kWisdom
                              : dnd::Ability::kConstitution),
           "the condition save ability appears with its version");
    Expect(token.abilities.strength == (version >= 36 ? 16 : 10) &&
               token.abilities.wisdom == (version >= 36 ? 18 : 10) &&
               token.ability_mode == (version >= 36) &&
               token.save_proficiency ==
                   (version >= 36
                        ? dnd::AbilitySaveBit(dnd::Ability::kConstitution)
                        : 0U),
           "abilities and save proficiency appear with their version");
    Expect(token.hit_dice_spent == 1,
           "spent hit dice survive previous versions");
    Expect(token.auto_hp == (version >= 33) &&
               token.hit_dice_count == (version >= 33 ? 3 : 0),
           "the auto hit point fields appear with their version");
    Expect(token.action_used == (version >= 28) &&
               token.dodging == (version >= 28),
           "turn economy fields appear with their version");
    Expect(token.resist == (version >= 29
                                ? dnd::DamageTypeBit(dnd::DamageType::kFire)
                                : 0U) &&
               token.attack_range == (version >= 29 ? 3 : 0),
           "damage defences appear with their version");
    Expect(loaded->game_time_seconds == (version >= 30 ? 7200 : 0) &&
               loaded->last_long_rest_seconds == (version >= 30 ? 3600 : -1),
           "the game clock appears with its version");
    Expect(token.darkvision_cells == (version >= 32 ? 4 : 0) &&
               token.light_bright_cells == (version >= 32 ? 2 : 0) &&
               token.light_dim_cells == (version >= 32 ? 4 : 0),
           "darkvision and token light appear with their version");
    Expect(
        loaded->map.AmbientLight() ==
            (version >= 32 ? dnd::LightLevel::kDim : dnd::LightLevel::kBright),
        "the ambient light appears with its version");
    Expect(
        loaded->map.PropsAt(CellAt(0, 0)).light ==
            (version >= 32 ? static_cast<std::uint8_t>(dnd::LightLevel::kDark)
                           : dnd::kAmbientLight),
        "cell light appears with its version");
    Expect(token.skill_bonus == (version >= 34 ? 4 : 0) &&
               token.skill_proficiency ==
                   (version >= 34 ? dnd::SkillBit(dnd::Skill::kStealth) : 0U),
           "skill check fields appear with their version");
    Expect(token.helped == (version >= 34) &&
               token.readied == (version >= 34) &&
               token.hidden == (version >= 34) &&
               token.stealth_total == (version >= 34 ? 17 : 0),
           "help, ready and stealth appear with their version");
    if (version >= 37) {
      Expect(
          token.attacks.size() == 1 && token.attacks.front().name == "Глефа" &&
              token.attacks.front().damage_type == dnd::DamageType::kSlashing &&
              token.attacks.front().reach_cells == 2,
          "weapon profiles survive the save");
    } else {
      Expect(token.attacks.empty(), "weapons appear with their version");
    }
    Expect(token.armor.name == (version >= 37 ? "Кольчуга" : "") &&
               token.armor.ac_base == (version >= 37 ? 16 : 10) &&
               token.shield == (version >= 37) &&
               token.auto_ac == (version >= 37),
           "armor and shield appear with their version");
    Expect(token.items.size() == (version >= 37 ? 1U : 0U) &&
               token.ammo == (version >= 37 ? 17 : 0) &&
               token.ammo_spent == (version >= 37 ? 3 : 0) &&
               token.equip_used == (version >= 37) &&
               token.loading_used == (version >= 37),
           "inventory and ammo appear with their version");
    Expect(token.class_name == (version >= 40 ? "Воин" : ""),
           "Класс в версии сохранения");
    Expect(token.heroic_inspiration == (version >= 39) &&
               token.inspiration_armed == (version >= 39),
           "heroic inspiration appears with its version");
  }

  WriteVersionedFile(save_path, save_magic, dnd::kMinSaveVersion - 1,
                     dnd::EncodeSnapshotAs(original, dnd::kMinSaveVersion));
  Expect(!dnd::ReadSnapshot(save_path).has_value(),
         "a save older than the supported window is rejected");
  WriteVersionedFile(save_path, save_magic, dnd::kSaveVersion + 1,
                     dnd::EncodeSnapshotAs(original, dnd::kSaveVersion));
  Expect(!dnd::ReadSnapshot(save_path).has_value(),
         "a save from a newer version is rejected");
  std::filesystem::remove(save_path);

  const dnd::Campaign campaign = dnd::MakeCampaign(original, "Пролог");
  const std::filesystem::path campaign_path =
      std::filesystem::temp_directory_path() /
      "dnd_core_tests_old_campaign.dndcamp";
  for (std::uint32_t version = dnd::kMinCampaignVersion;
       version <= dnd::kCampaignVersion; ++version) {
    WriteVersionedFile(campaign_path, campaign_magic, version,
                       dnd::EncodeCampaignAs(campaign, version));
    const std::optional<dnd::Campaign> loaded =
        dnd::ReadCampaign(campaign_path);
    Expect(loaded.has_value(), "a previous campaign version reads back");
    if (!loaded.has_value()) {
      continue;
    }
    Expect(
        loaded->scenes.size() == 1 && loaded->scenes.front().name == "Пролог",
        "scene names survive previous campaign versions");
    Expect(loaded->scenes.front().id == 1 && loaded->next_scene_id == 2,
           "campaign scene ids are derived for old files and kept for new");
    const dnd::Token& token = loaded->scenes.front().snapshot.tokens.front();
    Expect(
        token.conditions.size() == 1 && token.conditions.front().save_dc == 12,
        "condition КС survives previous campaign versions");
    Expect(token.class_name == (version >= 27 ? "Воин" : ""),
           "Класс в версии кампании");
    Expect(token.conditions.front().source_id == (version >= 22 ? 2U : 0U),
           "the campaign condition source appears with its version");
    Expect(token.conditions.front().save_ability ==
                   (version >= 23 ? dnd::Ability::kWisdom
                                  : dnd::Ability::kConstitution) &&
               token.abilities.strength == (version >= 23 ? 16 : 10) &&
               token.ability_mode == (version >= 23),
           "campaign abilities appear with the campaign version");
    Expect(token.action_used == (version >= 15),
           "campaign turn economy appears with its version");
    Expect(
        token.resist ==
            (version >= 15 ? dnd::DamageTypeBit(dnd::DamageType::kFire) : 0U),
        "campaign damage defences appear with their version");
    Expect(loaded->scenes.front().snapshot.game_time_seconds ==
               (version >= 16 ? 7200 : 0),
           "the campaign game clock appears with its version");
    Expect(token.darkvision_cells == (version >= 19 ? 4 : 0),
           "campaign darkvision appears with its version");
    Expect(token.auto_hp == (version >= 20) &&
               token.hit_dice_count == (version >= 20 ? 3 : 0),
           "campaign auto hit points appear with their version");
  }

  WriteVersionedFile(campaign_path, campaign_magic,
                     dnd::kMinCampaignVersion - 1,
                     dnd::EncodeCampaignAs(campaign, dnd::kMinCampaignVersion));
  Expect(!dnd::ReadCampaign(campaign_path).has_value(),
         "a campaign older than the supported window is rejected");
  WriteVersionedFile(campaign_path, campaign_magic, dnd::kCampaignVersion + 1,
                     dnd::EncodeCampaignAs(campaign, dnd::kCampaignVersion));
  Expect(!dnd::ReadCampaign(campaign_path).has_value(),
         "a campaign from a newer version is rejected");
  std::filesystem::remove(campaign_path);
}

auto TestAbilityCompatibility() -> void {
  const dnd::GameSnapshot original{
      .map = dnd::GridMap(4, 4),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .hit_die = 10,
                  .con_modifier = 2,
                  .save_bonus = 4,
                  .conditions =
                      {
                          dnd::Condition{"оглушён", 30, 13, 0,
                                         dnd::Ability::kConstitution},
                      },
                  .cell = CellAt(1, 1),
                  .abilities =
                      dnd::AbilityScores{
                          .strength = 20,
                          .dexterity = 18,
                          .constitution = 16,
                          .intelligence = 14,
                          .wisdom = 12,
                          .charisma = 8,
                      },
                  .save_proficiency = dnd::kAllAbilitySaves,
                  .ability_mode = true,
              },
          },
      .next_token_id = 2,
  };
  constexpr std::uint32_t save_magic = 0x53444E44U;
  const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     "dnd_core_tests_ability_compat.bin";
  for (const std::uint32_t version : {34U, 35U}) {
    WriteVersionedFile(path, save_magic, version,
                       dnd::EncodeSnapshotAs(original, version));
    const std::optional<dnd::GameSnapshot> loaded = dnd::ReadSnapshot(path);
    Expect(loaded.has_value(), "a pre-ability save is readable");
    if (!loaded.has_value()) {
      continue;
    }
    const dnd::Token& token = loaded->tokens.front();
    // До 36 характеристик в файле нет: режим выключен, значения 10, а
    // состояние ждёт спасбросок Телосложения.
    Expect(!token.ability_mode && token.abilities.strength == 10 &&
               token.abilities.charisma == 10 && token.save_proficiency == 0,
           "an old save opens with the manual sheet mode");
    Expect(token.conditions.front().save_ability == dnd::Ability::kConstitution,
           "an old condition saves on Constitution");
    Expect(dnd::SaveBonus(token, dnd::Ability::kDexterity) == 4 &&
               dnd::EffectiveConModifier(token) == 2 &&
               dnd::InitiativeBonus(token) == 0,
           "an old sheet keeps its manual bonuses after loading");
  }
  // Файл 36 хранит характеристики и характеристику спасброска.
  WriteVersionedFile(path, save_magic, dnd::kSaveVersion,
                     dnd::EncodeSnapshotAs(original, dnd::kSaveVersion));
  const std::optional<dnd::GameSnapshot> fresh = dnd::ReadSnapshot(path);
  Expect(fresh.has_value() && fresh->tokens.front().ability_mode &&
             fresh->tokens.front().abilities.strength == 20 &&
             fresh->tokens.front().save_proficiency == dnd::kAllAbilitySaves,
         "the current save keeps abilities");
  std::filesystem::remove(path);
}

auto TestDamagedPayloads() -> void {
  dnd::GridMap map(6, 4);
  map.SetBlocked(CellAt(2, 2), true);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  const std::vector<std::uint8_t> snapshot_bytes =
      dnd::EncodeSnapshot(snapshot);
  const std::vector<std::uint8_t> command_bytes = dnd::EncodeCommand(
      dnd::Command{dnd::MoveToken{.id = 1, .target = CellAt(2, 1)}});
  const std::vector<std::uint8_t> event_bytes =
      dnd::EncodeEvent(dnd::Event{dnd::TokenRemoved{.id = 1}});

  // Зерно фиксировано, чтобы поломка воспроизводилась.
  // NOLINTNEXTLINE(bugprone-random-generator-seed)
  std::mt19937 rng(2024);
  const auto mutate =
      [&rng](std::vector<std::uint8_t> bytes) -> std::vector<std::uint8_t> {
    const int edits = 1 + static_cast<int>(rng() % 4);
    for (int i = 0; i < edits && !bytes.empty(); ++i) {
      bytes[rng() % bytes.size()] = static_cast<std::uint8_t>(rng());
    }
    if (rng() % 2 == 0) {
      bytes.resize(rng() % (bytes.size() + 1));
    }
    return bytes;
  };

  std::size_t accepted_snapshots = 0;
  for (int round = 0; round < 300; ++round) {
    const std::vector<std::uint8_t> damaged = mutate(snapshot_bytes);
    const std::optional<dnd::GameSnapshot> decoded =
        dnd::DecodeSnapshot(damaged.data(), damaged.size());
    if (decoded.has_value()) {
      ++accepted_snapshots;
      const std::vector<std::uint8_t> again = dnd::EncodeSnapshot(*decoded);
      Expect(dnd::DecodeSnapshot(again.data(), again.size()).has_value(),
             "accepted snapshot survives re-encoding");
    }

    const std::vector<std::uint8_t> broken_command = mutate(command_bytes);
    if (const std::optional<dnd::Command> command =
            dnd::DecodeCommand(broken_command.data(), broken_command.size())) {
      const std::vector<std::uint8_t> again = dnd::EncodeCommand(*command);
      Expect(dnd::DecodeCommand(again.data(), again.size()).has_value(),
             "accepted command survives re-encoding");
    }

    const std::vector<std::uint8_t> broken_event = mutate(event_bytes);
    if (const std::optional<dnd::Event> event =
            dnd::DecodeEvent(broken_event.data(), broken_event.size())) {
      const std::vector<std::uint8_t> again = dnd::EncodeEvent(*event);
      Expect(dnd::DecodeEvent(again.data(), again.size()).has_value(),
             "accepted event survives re-encoding");
    }
  }
  Expect(accepted_snapshots < 300,
         "damaged snapshots are almost always rejected");

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_garbage.bin";
  for (int round = 0; round < 50; ++round) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(rng() % 96));
    for (std::uint8_t& value : bytes) {
      value = static_cast<std::uint8_t>(rng());
    }
    {
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    }
    Expect(!dnd::ReadCampaign(path).has_value(),
           "garbage campaign file is rejected");
  }
  std::filesystem::remove(path);
}

constexpr std::string_view kExpectedGoldenSnapshot =
    "e5fb77016e3f5f19fb8f4ae5e69d352611b08d70256e5f86499eb2c222c18885";
constexpr std::string_view kExpectedGoldenCommandMove =
    "3654188b82a7143ee5abbc0ea9c78067447ded813f479d8ca3eb15cb10a6a532";
constexpr std::string_view kExpectedGoldenCommandSay =
    "05288c5837dfe0ff6b389547587a142dd4094b0b988657c3fe1bf6dcf0b29900";
constexpr std::string_view kExpectedGoldenEventRemoved =
    "c1a9f96241e26059139be3d278015f1a0358a4a9209f88bd698f181e4e475875";
constexpr std::string_view kExpectedGoldenFog =
    "4d2771d33cdff555eb24ec3914ec48b2d6b2d825cedcf8a2912868c181bac339";

auto GoldenCheck(std::string_view name, const std::vector<std::uint8_t>& bytes,
                 std::string_view expected) -> void {
  const std::string actual =
      HexDigest(dnd::Sha256(std::span<const std::uint8_t>(bytes)));
  if (expected.empty() || actual != expected) {
    if (expected.empty()) {
      std::fprintf(stderr, "GOLDEN-SET sha_%s=%s\n", std::string(name).c_str(),
                   actual.c_str());
    } else {
      std::fprintf(stderr, "GOLDEN-MISMATCH sha_%s expected=%s actual=%s\n",
                   std::string(name).c_str(), std::string(expected).c_str(),
                   actual.c_str());
      ++g_failures;
    }
  }
}

auto TestCharacterSnapshot() -> void {
  dnd::GameSnapshot snapshot{.map = dnd::GridMap(3, 3), .next_token_id = 2};
  auto& token = snapshot.tokens.emplace_back();
  token.id = 1;
  token.name = "Герой";
  token.xp = dnd::XpForLevel(5);
  Expect(token.ClassLevel() == 0, "У персонажа без класса нет уровня класса");
  token.class_name = "Воин";
  token.subclass_name = "Чемпион";
  token.background_name = "Солдат";
  token.species = {
      .name = "Гном",
      .size = dnd::CreatureSize::kSmall,
      .speed = 6,
      .darkvision_cells = 12,
      .resist = 2,
      .vulnerable = 4,
      .immune = 8,
  };
  token.feats.resize(dnd::kMaxFeats, dnd::FeatProfile{
                                         .name = "Черта",
                                         .skills = 1,
                                         .saves = 2,
                                         .hp_per_level = 2,
                                         .ability_bonuses = {1, 0, 0, 0, 0, 1},
                                     });
  token.feats.back().name = "Последняя";
  token.asi_taken = 1;
  token.features = 5;
  const auto roundtrip = [&snapshot]() -> std::optional<dnd::GameSnapshot> {
    const auto bytes = dnd::EncodeSnapshot(snapshot);
    return dnd::DecodeSnapshot(bytes.data(), bytes.size());
  };
  const auto decoded = roundtrip();
  Expect(decoded && decoded->tokens.size() == 1,
         "Снимок с восемью чертами читается");
  if (decoded && decoded->tokens.size() == 1) {
    const auto& copy = decoded->tokens.front();
    Expect(copy.ClassLevel() == 5 && copy.class_name == token.class_name &&
               copy.subclass_name == token.subclass_name &&
               copy.background_name == token.background_name &&
               copy.species == token.species && copy.feats == token.feats &&
               copy.asi_taken == 1 && copy.features == 5,
           "Снимок сохраняет данные персонажа");
  }
  token.feats.push_back({.name = "Лишняя"});
  Expect(!roundtrip(), "Девятая черта отклоняется");
  token.feats.clear();
  token.species.size = static_cast<dnd::CreatureSize>(255);
  Expect(!roundtrip(), "Неизвестный размер отклоняется");
}

auto TestSerializationGoldenSha() -> void {
  dnd::GridMap map(6, 4);
  map.SetBlocked(CellAt(2, 2), true);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  GoldenCheck("snapshot", dnd::EncodeSnapshot(snapshot),
              kExpectedGoldenSnapshot);

  const dnd::Command move_command{dnd::MoveToken{
      .id = 1,
      .target = CellAt(2, 1),
      .crawl = false,
      .jump = false,
  }};
  GoldenCheck("cmd_move", dnd::EncodeCommand(move_command),
              kExpectedGoldenCommandMove);

  const dnd::Command say_command{dnd::Say{.text = "hi"}};
  GoldenCheck("cmd_say", dnd::EncodeCommand(say_command),
              kExpectedGoldenCommandSay);

  GoldenCheck("evt_removed",
              dnd::EncodeEvent(dnd::Event{dnd::TokenRemoved{.id = 1}}),
              kExpectedGoldenEventRemoved);

  dnd::FogSnapshot fog{.width = 6, .height = 4};
  fog.visible = std::vector<std::uint8_t>(24, 0);
  fog.explored = std::vector<std::uint8_t>(24, 0);
  fog.light = std::vector<std::uint8_t>(24, 0);
  fog.visible[13] = 1;
  GoldenCheck("fog", dnd::EncodeFog(fog), kExpectedGoldenFog);
}

}  // namespace

auto RunSerializationTests() -> void {
  TestSaveLoadRoundtrip();
  TestReadsPreviousVersions();
  TestAbilityCompatibility();
  TestDamagedPayloads();
  TestCharacterSnapshot();
  TestSerializationGoldenSha();
}
