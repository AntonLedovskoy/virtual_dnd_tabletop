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
auto TestCommandEventSerialization() -> void {
  const dnd::Command say{dnd::Say{.text = "hi there"}};
  const std::vector<std::uint8_t> say_bytes = dnd::EncodeCommand(say);
  const std::optional<dnd::Command> say_decoded =
      dnd::DecodeCommand(say_bytes.data(), say_bytes.size());
  Expect(say_decoded.has_value() &&
             std::holds_alternative<dnd::Say>(*say_decoded) &&
             std::get<dnd::Say>(*say_decoded).text == "hi there",
         "say survives serialization");

  const dnd::Command roll{dnd::RollDice{.count = 3, .sides = 8}};
  const std::vector<std::uint8_t> roll_bytes = dnd::EncodeCommand(roll);
  const std::optional<dnd::Command> roll_decoded =
      dnd::DecodeCommand(roll_bytes.data(), roll_bytes.size());
  Expect(roll_decoded.has_value() &&
             std::holds_alternative<dnd::RollDice>(*roll_decoded) &&
             std::get<dnd::RollDice>(*roll_decoded).count == 3 &&
             std::get<dnd::RollDice>(*roll_decoded).sides == 8,
         "roll survives serialization");

  const dnd::Command expression_command{
      dnd::RollExpression{.expression = "adv d20+5", .label = "Атака"}};
  const std::vector<std::uint8_t> expression_bytes =
      dnd::EncodeCommand(expression_command);
  const std::optional<dnd::Command> expression_decoded =
      dnd::DecodeCommand(expression_bytes.data(), expression_bytes.size());
  Expect(
      expression_decoded.has_value() &&
          std::holds_alternative<dnd::RollExpression>(*expression_decoded) &&
          std::get<dnd::RollExpression>(*expression_decoded).expression ==
              "adv d20+5" &&
          std::get<dnd::RollExpression>(*expression_decoded).label == "Атака",
      "roll expression survives serialization");

  const dnd::Command ping_command{dnd::PingAt{.cell = CellAt(4, 5)}};
  const std::vector<std::uint8_t> ping_bytes = dnd::EncodeCommand(ping_command);
  const std::optional<dnd::Command> ping_decoded =
      dnd::DecodeCommand(ping_bytes.data(), ping_bytes.size());
  Expect(ping_decoded.has_value() &&
             std::holds_alternative<dnd::PingAt>(*ping_decoded) &&
             std::get<dnd::PingAt>(*ping_decoded).cell == CellAt(4, 5),
         "ping command survives serialization");

  const dnd::Event marker{
      dnd::PingMarker{.cell = CellAt(4, 5), .author = "Аня"}};
  const std::vector<std::uint8_t> marker_bytes = dnd::EncodeEvent(marker);
  const std::optional<dnd::Event> marker_decoded =
      dnd::DecodeEvent(marker_bytes.data(), marker_bytes.size());
  Expect(marker_decoded.has_value() &&
             std::holds_alternative<dnd::PingMarker>(*marker_decoded) &&
             std::get<dnd::PingMarker>(*marker_decoded).cell == CellAt(4, 5) &&
             std::get<dnd::PingMarker>(*marker_decoded).author == "Аня",
         "ping marker survives serialization");

  const dnd::Command reveal_command{
      dnd::RevealArea{.cell = CellAt(2, 3), .radius = 5}};
  const std::vector<std::uint8_t> reveal_bytes =
      dnd::EncodeCommand(reveal_command);
  const std::optional<dnd::Command> reveal_decoded =
      dnd::DecodeCommand(reveal_bytes.data(), reveal_bytes.size());
  Expect(reveal_decoded.has_value() &&
             std::holds_alternative<dnd::RevealArea>(*reveal_decoded) &&
             std::get<dnd::RevealArea>(*reveal_decoded).cell == CellAt(2, 3) &&
             std::get<dnd::RevealArea>(*reveal_decoded).radius == 5,
         "reveal command survives serialization");

  const dnd::Command clear_reveal_command{dnd::ClearRevealed{}};
  const std::vector<std::uint8_t> clear_reveal_bytes =
      dnd::EncodeCommand(clear_reveal_command);
  const std::optional<dnd::Command> clear_reveal_decoded =
      dnd::DecodeCommand(clear_reveal_bytes.data(), clear_reveal_bytes.size());
  Expect(clear_reveal_decoded.has_value() &&
             std::holds_alternative<dnd::ClearRevealed>(*clear_reveal_decoded),
         "clear reveal command survives serialization");

  const dnd::Command hide_command{
      dnd::HideArea{.cell = CellAt(4, 1), .radius = 2}};
  const std::vector<std::uint8_t> hide_bytes = dnd::EncodeCommand(hide_command);
  const std::optional<dnd::Command> hide_decoded =
      dnd::DecodeCommand(hide_bytes.data(), hide_bytes.size());
  Expect(hide_decoded.has_value() &&
             std::holds_alternative<dnd::HideArea>(*hide_decoded) &&
             std::get<dnd::HideArea>(*hide_decoded).cell == CellAt(4, 1) &&
             std::get<dnd::HideArea>(*hide_decoded).radius == 2,
         "hide area command survives serialization");

  const dnd::Command award_command{
      dnd::AwardXp{.id = 4, .amount = 300, .party = true}};
  const std::vector<std::uint8_t> award_bytes =
      dnd::EncodeCommand(award_command);
  const std::optional<dnd::Command> award_decoded =
      dnd::DecodeCommand(award_bytes.data(), award_bytes.size());
  Expect(award_decoded.has_value() &&
             std::holds_alternative<dnd::AwardXp>(*award_decoded) &&
             std::get<dnd::AwardXp>(*award_decoded).id == 4 &&
             std::get<dnd::AwardXp>(*award_decoded).amount == 300 &&
             std::get<dnd::AwardXp>(*award_decoded).party,
         "xp command survives serialization");

  const dnd::Command set_light{
      dnd::SetTokenLight{.id = 4, .bright_cells = 3, .dim_cells = 6}};
  const std::vector<std::uint8_t> set_light_bytes =
      dnd::EncodeCommand(set_light);
  const std::optional<dnd::Command> set_light_decoded =
      dnd::DecodeCommand(set_light_bytes.data(), set_light_bytes.size());
  Expect(
      set_light_decoded.has_value() &&
          std::holds_alternative<dnd::SetTokenLight>(*set_light_decoded) &&
          std::get<dnd::SetTokenLight>(*set_light_decoded).id == 4 &&
          std::get<dnd::SetTokenLight>(*set_light_decoded).bright_cells == 3 &&
          std::get<dnd::SetTokenLight>(*set_light_decoded).dim_cells == 6,
      "token light command survives serialization");

  const dnd::Event fog_changed{
      dnd::FogChanged{.cells = {dnd::FogCell{.cell = CellAt(1, 1),
                                             .visible = true,
                                             .explored = true,
                                             .light = 1}}}};
  const std::vector<std::uint8_t> fog_changed_bytes =
      dnd::EncodeEvent(fog_changed);
  const std::optional<dnd::Event> fog_changed_decoded =
      dnd::DecodeEvent(fog_changed_bytes.data(), fog_changed_bytes.size());
  Expect(
      fog_changed_decoded.has_value() &&
          std::holds_alternative<dnd::FogChanged>(*fog_changed_decoded) &&
          std::get<dnd::FogChanged>(*fog_changed_decoded).cells.size() == 1 &&
          std::get<dnd::FogChanged>(*fog_changed_decoded).cells.front().light ==
              1,
      "a fog delta carries the light of the cell");

  const dnd::Command attack_command{dnd::AttackToken{
      .attacker = 4, .target = 7, .advantage = true, .reaction = true}};
  const std::vector<std::uint8_t> attack_bytes =
      dnd::EncodeCommand(attack_command);
  const std::optional<dnd::Command> attack_decoded =
      dnd::DecodeCommand(attack_bytes.data(), attack_bytes.size());
  Expect(attack_decoded.has_value() &&
             std::holds_alternative<dnd::AttackToken>(*attack_decoded) &&
             std::get<dnd::AttackToken>(*attack_decoded).attacker == 4 &&
             std::get<dnd::AttackToken>(*attack_decoded).target == 7 &&
             std::get<dnd::AttackToken>(*attack_decoded).advantage &&
             !std::get<dnd::AttackToken>(*attack_decoded).disadvantage &&
             std::get<dnd::AttackToken>(*attack_decoded).reaction,
         "attack command survives serialization");
  const std::vector<std::uint8_t> both_modes{32, 1, 0, 0, 0, 2, 0, 0, 0, 3};
  Expect(!dnd::DecodeCommand(both_modes.data(), both_modes.size()).has_value(),
         "advantage and disadvantage together are rejected by the decoder");

  const dnd::Command knockout_command{
      dnd::AttackToken{.attacker = 4, .target = 7, .knockout = true}};
  const std::vector<std::uint8_t> knockout_bytes =
      dnd::EncodeCommand(knockout_command);
  const std::optional<dnd::Command> knockout_decoded =
      dnd::DecodeCommand(knockout_bytes.data(), knockout_bytes.size());
  Expect(knockout_decoded.has_value() &&
             std::holds_alternative<dnd::AttackToken>(*knockout_decoded) &&
             std::get<dnd::AttackToken>(*knockout_decoded).knockout &&
             !std::get<dnd::AttackToken>(*knockout_decoded).reaction,
         "a knockout flag survives serialization");

  const dnd::Command set_inspiration{dnd::SetInspiration{.id = 9, .on = false}};
  const std::vector<std::uint8_t> set_inspiration_bytes =
      dnd::EncodeCommand(set_inspiration);
  const std::optional<dnd::Command> set_inspiration_decoded =
      dnd::DecodeCommand(set_inspiration_bytes.data(),
                         set_inspiration_bytes.size());
  Expect(set_inspiration_decoded.has_value() &&
             std::holds_alternative<dnd::SetInspiration>(
                 *set_inspiration_decoded) &&
             std::get<dnd::SetInspiration>(*set_inspiration_decoded).id == 9 &&
             !std::get<dnd::SetInspiration>(*set_inspiration_decoded).on,
         "the inspiration grant survives serialization");

  const dnd::Command spend_inspiration{dnd::SpendInspiration{.id = 9}};
  const std::vector<std::uint8_t> spend_inspiration_bytes =
      dnd::EncodeCommand(spend_inspiration);
  const std::optional<dnd::Command> spend_inspiration_decoded =
      dnd::DecodeCommand(spend_inspiration_bytes.data(),
                         spend_inspiration_bytes.size());
  Expect(
      spend_inspiration_decoded.has_value() &&
          std::holds_alternative<dnd::SpendInspiration>(
              *spend_inspiration_decoded) &&
          std::get<dnd::SpendInspiration>(*spend_inspiration_decoded).id == 9,
      "the inspiration spend survives serialization");

  const dnd::Command turn_action{
      dnd::UseTurnAction{.id = 5, .kind = dnd::TurnActionKind::kDodge}};
  const std::vector<std::uint8_t> turn_action_bytes =
      dnd::EncodeCommand(turn_action);
  const std::optional<dnd::Command> turn_action_decoded =
      dnd::DecodeCommand(turn_action_bytes.data(), turn_action_bytes.size());
  Expect(turn_action_decoded.has_value() &&
             std::holds_alternative<dnd::UseTurnAction>(*turn_action_decoded) &&
             std::get<dnd::UseTurnAction>(*turn_action_decoded).id == 5 &&
             std::get<dnd::UseTurnAction>(*turn_action_decoded).kind ==
                 dnd::TurnActionKind::kDodge,
         "turn action command survives serialization");
  const std::vector<std::uint8_t> unknown_action{35, 5, 0, 0, 0, 8};
  Expect(!dnd::DecodeCommand(unknown_action.data(), unknown_action.size())
              .has_value(),
         "an unknown turn action is rejected");

  const dnd::Event revealed_event{
      dnd::RevealedUpdated{.cells = {CellAt(1, 1), CellAt(2, 2)}}};
  const std::vector<std::uint8_t> revealed_bytes =
      dnd::EncodeEvent(revealed_event);
  const std::optional<dnd::Event> revealed_decoded =
      dnd::DecodeEvent(revealed_bytes.data(), revealed_bytes.size());
  Expect(
      revealed_decoded.has_value() &&
          std::holds_alternative<dnd::RevealedUpdated>(*revealed_decoded) &&
          std::get<dnd::RevealedUpdated>(*revealed_decoded).cells.size() == 2,
      "revealed event survives serialization");

  const dnd::Event line{dnd::LogLineAdded{
      .line =
          dnd::LogLine{.author = "bob", .text = "oops", .timestamp = 123456},
  }};
  const std::vector<std::uint8_t> line_bytes = dnd::EncodeEvent(line);
  const std::optional<dnd::Event> line_decoded =
      dnd::DecodeEvent(line_bytes.data(), line_bytes.size());
  Expect(
      line_decoded.has_value() &&
          std::holds_alternative<dnd::LogLineAdded>(*line_decoded) &&
          std::get<dnd::LogLineAdded>(*line_decoded).line.author == "bob" &&
          std::get<dnd::LogLineAdded>(*line_decoded).line.timestamp == 123456,
      "log line survives serialization");

  const dnd::Command add{dnd::AddToken{
      .name = "orc",
      .cell = CellAt(5, 6),
      .owner = "dm",
      .kind = dnd::TokenKind::kMonster,
      .max_hp = 13,
      .hit_die = 10,
      .con_modifier = 1,
      .hit_dice_count = 3,
      .auto_hp = true,
      .ac = 14,
      .speed = 12,
      .notes = "Дубина: +4, 1d8+2",
      .attack_bonus = 4,
      .save_bonus = 1,
      .damage = "1d8+2 дробящий",
      .attack_range = 2,
      .resist = dnd::DamageTypeBit(dnd::DamageType::kCold),
      .vulnerable = dnd::DamageTypeBit(dnd::DamageType::kFire),
      .immune = dnd::DamageTypeBit(dnd::DamageType::kPoison),
  }};
  const std::vector<std::uint8_t> add_bytes = dnd::EncodeCommand(add);
  const std::optional<dnd::Command> add_decoded =
      dnd::DecodeCommand(add_bytes.data(), add_bytes.size());
  Expect(
      add_decoded.has_value() &&
          std::holds_alternative<dnd::AddToken>(*add_decoded) &&
          std::get<dnd::AddToken>(*add_decoded).name == "orc" &&
          std::get<dnd::AddToken>(*add_decoded).cell == CellAt(5, 6) &&
          std::get<dnd::AddToken>(*add_decoded).owner == "dm" &&
          std::get<dnd::AddToken>(*add_decoded).kind ==
              dnd::TokenKind::kMonster &&
          std::get<dnd::AddToken>(*add_decoded).max_hp == 13 &&
          std::get<dnd::AddToken>(*add_decoded).ac == 14 &&
          std::get<dnd::AddToken>(*add_decoded).speed == 12 &&
          std::get<dnd::AddToken>(*add_decoded).notes == "Дубина: +4, 1d8+2" &&
          std::get<dnd::AddToken>(*add_decoded).attack_bonus == 4 &&
          std::get<dnd::AddToken>(*add_decoded).save_bonus == 1 &&
          std::get<dnd::AddToken>(*add_decoded).damage == "1d8+2 дробящий" &&
          std::get<dnd::AddToken>(*add_decoded).attack_range == 2 &&
          std::get<dnd::AddToken>(*add_decoded).resist ==
              dnd::DamageTypeBit(dnd::DamageType::kCold) &&
          std::get<dnd::AddToken>(*add_decoded).vulnerable ==
              dnd::DamageTypeBit(dnd::DamageType::kFire) &&
          std::get<dnd::AddToken>(*add_decoded).immune ==
              dnd::DamageTypeBit(dnd::DamageType::kPoison) &&
          std::get<dnd::AddToken>(*add_decoded).hit_die == 10 &&
          std::get<dnd::AddToken>(*add_decoded).con_modifier == 1 &&
          std::get<dnd::AddToken>(*add_decoded).hit_dice_count == 3 &&
          std::get<dnd::AddToken>(*add_decoded).auto_hp,
      "spawn command survives serialization");

  const dnd::Command claim{dnd::ClaimToken{.id = 4}};
  const std::vector<std::uint8_t> claim_bytes = dnd::EncodeCommand(claim);
  const std::optional<dnd::Command> claim_decoded =
      dnd::DecodeCommand(claim_bytes.data(), claim_bytes.size());
  Expect(claim_decoded.has_value() &&
             std::holds_alternative<dnd::ClaimToken>(*claim_decoded) &&
             std::get<dnd::ClaimToken>(*claim_decoded).id == 4,
         "claim command survives serialization");

  const dnd::Command release{dnd::ReleaseToken{.id = 4}};
  const std::vector<std::uint8_t> release_bytes = dnd::EncodeCommand(release);
  const std::optional<dnd::Command> release_decoded =
      dnd::DecodeCommand(release_bytes.data(), release_bytes.size());
  Expect(release_decoded.has_value() &&
             std::holds_alternative<dnd::ReleaseToken>(*release_decoded) &&
             std::get<dnd::ReleaseToken>(*release_decoded).id == 4,
         "release command survives serialization");

  const dnd::Command owner{dnd::SetTokenOwner{.id = 4, .owner = "alice"}};
  const std::vector<std::uint8_t> owner_bytes = dnd::EncodeCommand(owner);
  const std::optional<dnd::Command> owner_decoded =
      dnd::DecodeCommand(owner_bytes.data(), owner_bytes.size());
  Expect(owner_decoded.has_value() &&
             std::holds_alternative<dnd::SetTokenOwner>(*owner_decoded) &&
             std::get<dnd::SetTokenOwner>(*owner_decoded).owner == "alice",
         "owner command survives serialization");

  const dnd::Command rename{dnd::RenameToken{.id = 4, .name = "Алиса"}};
  const std::vector<std::uint8_t> rename_bytes = dnd::EncodeCommand(rename);
  const std::optional<dnd::Command> rename_decoded =
      dnd::DecodeCommand(rename_bytes.data(), rename_bytes.size());
  Expect(rename_decoded.has_value() &&
             std::holds_alternative<dnd::RenameToken>(*rename_decoded) &&
             std::get<dnd::RenameToken>(*rename_decoded).name == "Алиса",
         "rename command survives serialization");

  const dnd::Command max_hp{dnd::SetTokenMaxHp{.id = 4, .max_hp = 22}};
  const std::vector<std::uint8_t> max_hp_bytes = dnd::EncodeCommand(max_hp);
  const std::optional<dnd::Command> max_hp_decoded =
      dnd::DecodeCommand(max_hp_bytes.data(), max_hp_bytes.size());
  Expect(max_hp_decoded.has_value() &&
             std::holds_alternative<dnd::SetTokenMaxHp>(*max_hp_decoded) &&
             std::get<dnd::SetTokenMaxHp>(*max_hp_decoded).max_hp == 22,
         "max hp command survives serialization");

  const dnd::Command color{dnd::SetTokenColor{.id = 4, .color = 0xC85046U}};
  const std::vector<std::uint8_t> color_bytes = dnd::EncodeCommand(color);
  const std::optional<dnd::Command> color_decoded =
      dnd::DecodeCommand(color_bytes.data(), color_bytes.size());
  Expect(color_decoded.has_value() &&
             std::holds_alternative<dnd::SetTokenColor>(*color_decoded) &&
             std::get<dnd::SetTokenColor>(*color_decoded).color == 0xC85046U,
         "colour command survives serialization");

  const dnd::Command sheet_command{dnd::UpdateTokenSheet{
      .id = 4,
      .ac = 15,
      .speed = 9,
      .notes = "Атака: +4, 1d6+2",
      .attack_bonus = 4,
      .save_bonus = 1,
      .initiative_bonus = 3,
      .damage = "1d6+2 огонь",
      .temp_hp = 5,
      .hit_die = 10,
      .con_modifier = 2,
      .max_hp = 23,
      .auto_hp = true,
      .hit_dice_count = 3,
      .attack_range = 6,
      .resist = dnd::DamageTypeBit(dnd::DamageType::kFire),
      .vulnerable = dnd::DamageTypeBit(dnd::DamageType::kCold),
      .immune = dnd::DamageTypeBit(dnd::DamageType::kPoison),
      .skill_bonus = 2,
      .skill_proficiency = dnd::SkillBit(dnd::Skill::kStealth),
      .abilities = dnd::AbilityScores{.strength = 16,
                                      .dexterity = 14,
                                      .constitution = 12,
                                      .intelligence = 10,
                                      .wisdom = 8,
                                      .charisma = 6},
      .ability_mode = true,
      .save_proficiency = dnd::AbilitySaveBit(dnd::Ability::kDexterity)}};
  const std::vector<std::uint8_t> sheet_bytes =
      dnd::EncodeCommand(sheet_command);
  const std::optional<dnd::Command> sheet_decoded =
      dnd::DecodeCommand(sheet_bytes.data(), sheet_bytes.size());
  Expect(
      sheet_decoded.has_value() &&
          std::holds_alternative<dnd::UpdateTokenSheet>(*sheet_decoded) &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).ac == 15 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).speed == 9 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).notes ==
              "Атака: +4, 1d6+2" &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).attack_bonus == 4 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).save_bonus == 1 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).initiative_bonus ==
              3 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).damage ==
              "1d6+2 огонь" &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).temp_hp == 5 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).hit_die == 10 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).con_modifier == 2 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).attack_range == 6 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).resist ==
              dnd::DamageTypeBit(dnd::DamageType::kFire) &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).vulnerable ==
              dnd::DamageTypeBit(dnd::DamageType::kCold) &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).immune ==
              dnd::DamageTypeBit(dnd::DamageType::kPoison) &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).max_hp == 23 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).auto_hp &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).hit_dice_count == 3 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).abilities.strength ==
              16 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).abilities.charisma ==
              6 &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).ability_mode &&
          std::get<dnd::UpdateTokenSheet>(*sheet_decoded).save_proficiency ==
              dnd::AbilitySaveBit(dnd::Ability::kDexterity),
      "sheet command survives serialization");

  const dnd::Command combat_command{dnd::UpdateTokenCombat{
      .id = 4,
      .conditions = {dnd::Condition{"сбит с ног"},
                     dnd::Condition{"испуган", 60, 15, 2}}}};
  const std::vector<std::uint8_t> combat_bytes =
      dnd::EncodeCommand(combat_command);
  const std::optional<dnd::Command> combat_decoded =
      dnd::DecodeCommand(combat_bytes.data(), combat_bytes.size());
  Expect(
      combat_decoded.has_value() &&
          std::holds_alternative<dnd::UpdateTokenCombat>(*combat_decoded) &&
          std::get<dnd::UpdateTokenCombat>(*combat_decoded).conditions.size() ==
              2 &&
          std::get<dnd::UpdateTokenCombat>(*combat_decoded)
                  .conditions.back()
                  .seconds == 60 &&
          std::get<dnd::UpdateTokenCombat>(*combat_decoded)
                  .conditions.back()
                  .save_dc == 15 &&
          std::get<dnd::UpdateTokenCombat>(*combat_decoded)
                  .conditions.back()
                  .source_id == 2,
      "combat command with save DC and source survives serialization");

  const dnd::Command damage{dnd::DamageToken{
      .id = 4, .amount = 7, .damage_type = dnd::DamageType::kFire}};
  const std::vector<std::uint8_t> damage_bytes = dnd::EncodeCommand(damage);
  const std::optional<dnd::Command> damage_decoded =
      dnd::DecodeCommand(damage_bytes.data(), damage_bytes.size());
  Expect(damage_decoded.has_value() &&
             std::holds_alternative<dnd::DamageToken>(*damage_decoded) &&
             std::get<dnd::DamageToken>(*damage_decoded).id == 4 &&
             std::get<dnd::DamageToken>(*damage_decoded).amount == 7 &&
             std::get<dnd::DamageToken>(*damage_decoded).damage_type ==
                 dnd::DamageType::kFire,
         "damage command survives serialization");

  const dnd::Command heal{dnd::HealToken{.id = 5, .amount = 3}};
  const std::vector<std::uint8_t> heal_bytes = dnd::EncodeCommand(heal);
  const std::optional<dnd::Command> heal_decoded =
      dnd::DecodeCommand(heal_bytes.data(), heal_bytes.size());
  Expect(heal_decoded.has_value() &&
             std::holds_alternative<dnd::HealToken>(*heal_decoded) &&
             std::get<dnd::HealToken>(*heal_decoded).id == 5 &&
             std::get<dnd::HealToken>(*heal_decoded).amount == 3,
         "heal command survives serialization");

  const dnd::Command aoe_damage{
      dnd::AoeDamage{.expression = "2d6",
                     .save_dc = 15,
                     .damage_type = dnd::DamageType::kFire}};
  const std::vector<std::uint8_t> aoe_damage_bytes =
      dnd::EncodeCommand(aoe_damage);
  const std::optional<dnd::Command> aoe_damage_decoded =
      dnd::DecodeCommand(aoe_damage_bytes.data(), aoe_damage_bytes.size());
  Expect(
      aoe_damage_decoded.has_value() &&
          std::holds_alternative<dnd::AoeDamage>(*aoe_damage_decoded) &&
          std::get<dnd::AoeDamage>(*aoe_damage_decoded).expression == "2d6" &&
          std::get<dnd::AoeDamage>(*aoe_damage_decoded).save_dc == 15 &&
          std::get<dnd::AoeDamage>(*aoe_damage_decoded).damage_type ==
              dnd::DamageType::kFire,
      "aoe damage command survives serialization");

  const dnd::Command death_save{dnd::DeathSave{.id = 6}};
  const std::vector<std::uint8_t> death_save_bytes =
      dnd::EncodeCommand(death_save);
  const std::optional<dnd::Command> death_save_decoded =
      dnd::DecodeCommand(death_save_bytes.data(), death_save_bytes.size());
  Expect(death_save_decoded.has_value() &&
             std::holds_alternative<dnd::DeathSave>(*death_save_decoded) &&
             std::get<dnd::DeathSave>(*death_save_decoded).id == 6,
         "death save command survives serialization");

  const dnd::Command stabilize{dnd::Stabilize{.id = 7}};
  const std::vector<std::uint8_t> stabilize_bytes =
      dnd::EncodeCommand(stabilize);
  const std::optional<dnd::Command> stabilize_decoded =
      dnd::DecodeCommand(stabilize_bytes.data(), stabilize_bytes.size());
  Expect(stabilize_decoded.has_value() &&
             std::holds_alternative<dnd::Stabilize>(*stabilize_decoded) &&
             std::get<dnd::Stabilize>(*stabilize_decoded).id == 7,
         "stabilize command survives serialization");

  const dnd::Command rest{dnd::RestParty{.long_rest = true}};
  const std::vector<std::uint8_t> rest_bytes = dnd::EncodeCommand(rest);
  const std::optional<dnd::Command> rest_decoded =
      dnd::DecodeCommand(rest_bytes.data(), rest_bytes.size());
  Expect(rest_decoded.has_value() &&
             std::holds_alternative<dnd::RestParty>(*rest_decoded) &&
             std::get<dnd::RestParty>(*rest_decoded).long_rest,
         "rest command survives serialization");

  const dnd::Command diced_rest{
      dnd::RestParty{.long_rest = false, .hit_dice = 2}};
  const std::vector<std::uint8_t> diced_rest_bytes =
      dnd::EncodeCommand(diced_rest);
  const std::optional<dnd::Command> diced_rest_decoded =
      dnd::DecodeCommand(diced_rest_bytes.data(), diced_rest_bytes.size());
  Expect(diced_rest_decoded.has_value() &&
             std::holds_alternative<dnd::RestParty>(*diced_rest_decoded) &&
             std::get<dnd::RestParty>(*diced_rest_decoded).hit_dice == 2,
         "the chosen hit dice survive serialization");

  const dnd::Command fall{dnd::FallToken{.id = 7, .feet = 30}};
  const std::vector<std::uint8_t> fall_bytes = dnd::EncodeCommand(fall);
  const std::optional<dnd::Command> fall_decoded =
      dnd::DecodeCommand(fall_bytes.data(), fall_bytes.size());
  Expect(fall_decoded.has_value() &&
             std::holds_alternative<dnd::FallToken>(*fall_decoded) &&
             std::get<dnd::FallToken>(*fall_decoded).id == 7 &&
             std::get<dnd::FallToken>(*fall_decoded).feet == 30,
         "fall command survives serialization");

  const dnd::Command jump{dnd::MoveToken{
      .id = 3, .target = CellAt(2, 2), .crawl = false, .jump = true}};
  const std::vector<std::uint8_t> jump_bytes = dnd::EncodeCommand(jump);
  const std::optional<dnd::Command> jump_decoded =
      dnd::DecodeCommand(jump_bytes.data(), jump_bytes.size());
  Expect(jump_decoded.has_value() &&
             std::holds_alternative<dnd::MoveToken>(*jump_decoded) &&
             std::get<dnd::MoveToken>(*jump_decoded).jump &&
             !std::get<dnd::MoveToken>(*jump_decoded).crawl,
         "the jump flag survives serialization");

  const dnd::Command time{dnd::AdvanceTime{.seconds = 600}};
  const std::vector<std::uint8_t> time_bytes = dnd::EncodeCommand(time);
  const std::optional<dnd::Command> time_decoded =
      dnd::DecodeCommand(time_bytes.data(), time_bytes.size());
  Expect(time_decoded.has_value() &&
             std::holds_alternative<dnd::AdvanceTime>(*time_decoded) &&
             std::get<dnd::AdvanceTime>(*time_decoded).seconds == 600,
         "advance time command survives serialization");

  const dnd::Event updated{dnd::TokenUpdated{
      .token = dnd::Token{.id = 3,
                          .name = "orc",
                          .owner = "dm",
                          .hp = 2,
                          .max_hp = 9,
                          .temp_hp = 3,
                          .hit_die = 12,
                          .con_modifier = -1,
                          .hit_dice_spent = 2,
                          .initiative = 11,
                          .ac = 14,
                          .speed = 12,
                          .notes = "Дубина: +4, 1d8+2",
                          .attack_bonus = 4,
                          .save_bonus = 1,
                          .damage = "1d8+2",
                          .conditions = {dnd::Condition{"оглушён", 2, 13}},
                          .xp = 1200,
                          .movement_used = 5,
                          .death_save_successes = 1,
                          .death_save_failures = 2,
                          .kind = dnd::TokenKind::kMonster,
                          .color = 0x46A864U,
                          .cell = CellAt(1, 1),
                          .action_used = true,
                          .reaction_used = true,
                          .movement_bonus = 6,
                          .disengaged = true,
                          .dodging = true},
  }};
  const std::vector<std::uint8_t> updated_bytes = dnd::EncodeEvent(updated);
  const std::optional<dnd::Event> updated_decoded =
      dnd::DecodeEvent(updated_bytes.data(), updated_bytes.size());
  Expect(
      updated_decoded.has_value() &&
          std::holds_alternative<dnd::TokenUpdated>(*updated_decoded) &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.hp == 2 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.initiative ==
              11 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.ac == 14 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.speed == 12 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.notes ==
              "Дубина: +4, 1d8+2" &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.attack_bonus ==
              4 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.save_bonus == 1 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.damage ==
              "1d8+2" &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.temp_hp == 3 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.xp == 1200 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.hit_die == 12 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.con_modifier ==
              -1 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.hit_dice_spent ==
              2 &&
          std::get<dnd::TokenUpdated>(*updated_decoded)
                  .token.conditions.size() == 1 &&
          std::get<dnd::TokenUpdated>(*updated_decoded)
                  .token.conditions.front()
                  .seconds == 2 &&
          std::get<dnd::TokenUpdated>(*updated_decoded)
                  .token.conditions.front()
                  .save_dc == 13 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.movement_used ==
              5 &&
          std::get<dnd::TokenUpdated>(*updated_decoded)
                  .token.death_save_successes == 1 &&
          std::get<dnd::TokenUpdated>(*updated_decoded)
                  .token.death_save_failures == 2 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.kind ==
              dnd::TokenKind::kMonster &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.color ==
              0x46A864U &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.action_used &&
          !std::get<dnd::TokenUpdated>(*updated_decoded)
               .token.bonus_action_used &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.reaction_used &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.movement_bonus ==
              6 &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.disengaged &&
          std::get<dnd::TokenUpdated>(*updated_decoded).token.dodging,
      "token update survives serialization");

  const dnd::Command start{dnd::StartEncounter{}};
  const std::vector<std::uint8_t> start_bytes = dnd::EncodeCommand(start);
  const std::optional<dnd::Command> start_decoded =
      dnd::DecodeCommand(start_bytes.data(), start_bytes.size());
  Expect(start_decoded.has_value() &&
             std::holds_alternative<dnd::StartEncounter>(*start_decoded),
         "encounter command survives serialization");

  const dnd::Command composition{
      dnd::SetEncounterComposition{.id = 7, .joined = true}};
  const std::vector<std::uint8_t> composition_bytes =
      dnd::EncodeCommand(composition);
  const std::optional<dnd::Command> composition_decoded =
      dnd::DecodeCommand(composition_bytes.data(), composition_bytes.size());
  Expect(
      composition_decoded.has_value() &&
          std::holds_alternative<dnd::SetEncounterComposition>(
              *composition_decoded) &&
          std::get<dnd::SetEncounterComposition>(*composition_decoded).id ==
              7 &&
          std::get<dnd::SetEncounterComposition>(*composition_decoded).joined,
      "encounter composition command survives serialization");

  const dnd::Event encounter{dnd::EncounterUpdated{
      .encounter =
          dnd::Encounter{
              .active = true,
              .round = 2,
              .order = {1, 2},
              .turn_index = 1,
          },
  }};
  const std::vector<std::uint8_t> encounter_bytes = dnd::EncodeEvent(encounter);
  const std::optional<dnd::Event> encounter_decoded =
      dnd::DecodeEvent(encounter_bytes.data(), encounter_bytes.size());
  Expect(
      encounter_decoded.has_value() &&
          std::holds_alternative<dnd::EncounterUpdated>(*encounter_decoded) &&
          std::get<dnd::EncounterUpdated>(*encounter_decoded).encounter.round ==
              2 &&
          std::get<dnd::EncounterUpdated>(*encounter_decoded)
                  .encounter.turn_index == 1,
      "encounter event survives serialization");

  const dnd::Command place_aoe{dnd::SetAoe{.aoe = dnd::AoeTemplate{
                                               .shape = dnd::AoeShape::kLine,
                                               .origin = CellAt(3, 5),
                                               .direction = 2,
                                               .radius = 6,
                                               .width = 5,
                                           }}};
  const std::vector<std::uint8_t> place_aoe_bytes =
      dnd::EncodeCommand(place_aoe);
  const std::optional<dnd::Command> place_aoe_decoded =
      dnd::DecodeCommand(place_aoe_bytes.data(), place_aoe_bytes.size());
  Expect(place_aoe_decoded.has_value() &&
             std::holds_alternative<dnd::SetAoe>(*place_aoe_decoded) &&
             std::get<dnd::SetAoe>(*place_aoe_decoded).aoe ==
                 std::get<dnd::SetAoe>(place_aoe).aoe,
         "aoe command survives serialization");

  const dnd::Event aoe_event{dnd::AoeUpdated{
      .aoe =
          dnd::AoeTemplate{
              .shape = dnd::AoeShape::kCircle,
              .origin = CellAt(1, 7),
              .direction = 7,
              .radius = 2,
              .width = 1,
          },
  }};
  const std::vector<std::uint8_t> aoe_event_bytes = dnd::EncodeEvent(aoe_event);
  const std::optional<dnd::Event> aoe_event_decoded =
      dnd::DecodeEvent(aoe_event_bytes.data(), aoe_event_bytes.size());
  Expect(aoe_event_decoded.has_value() &&
             std::holds_alternative<dnd::AoeUpdated>(*aoe_event_decoded) &&
             std::get<dnd::AoeUpdated>(*aoe_event_decoded).aoe ==
                 std::get<dnd::AoeUpdated>(aoe_event).aoe,
         "aoe event survives serialization");

  const dnd::Command clear_aoe{dnd::SetAoe{}};
  const std::vector<std::uint8_t> clear_aoe_bytes =
      dnd::EncodeCommand(clear_aoe);
  const std::optional<dnd::Command> clear_aoe_decoded =
      dnd::DecodeCommand(clear_aoe_bytes.data(), clear_aoe_bytes.size());
  Expect(clear_aoe_decoded.has_value() &&
             std::holds_alternative<dnd::SetAoe>(*clear_aoe_decoded) &&
             std::get<dnd::SetAoe>(*clear_aoe_decoded).aoe.shape ==
                 dnd::AoeShape::kNone,
         "clearing the template survives serialization");

  std::vector<std::uint8_t> even_width_bytes = place_aoe_bytes;
  constexpr std::size_t width_offset = 1 + 1 + 4 + 4 + 4 + 4;
  even_width_bytes[width_offset] = 4;
  Expect(!dnd::DecodeCommand(even_width_bytes.data(), even_width_bytes.size())
              .has_value(),
         "decoder rejects an even line width");
}

}  // namespace

auto RunProtocolTests() -> void { TestCommandEventSerialization(); }
