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
auto TestLevels() -> void {
  Expect(dnd::XpForLevel(1) == 0, "level 1 starts at zero xp");
  Expect(dnd::XpForLevel(2) == 300, "level 2 needs 300 xp");
  Expect(dnd::XpForLevel(20) == 355000, "level 20 needs 355000 xp");
  Expect(dnd::LevelForXp(0) == 1 && dnd::LevelForXp(299) == 1,
         "experience below the threshold keeps level 1");
  Expect(dnd::LevelForXp(300) == 2 && dnd::LevelForXp(899) == 2,
         "level 2 holds until the next threshold");
  Expect(dnd::LevelForXp(900) == 3, "the threshold promotes to level 3");
  Expect(dnd::LevelForXp(-10) == 1, "negative experience is treated as zero");
  Expect(dnd::LevelForXp(dnd::kMaxXp) == dnd::kMaxLevel,
         "experience is capped at the last level");

  Expect(dnd::ProficiencyBonus(1) == 2 && dnd::ProficiencyBonus(4) == 2,
         "levels 1-4 have a +2 proficiency bonus");
  Expect(dnd::ProficiencyBonus(5) == 3 && dnd::ProficiencyBonus(8) == 3,
         "levels 5-8 have a +3 proficiency bonus");
  Expect(dnd::ProficiencyBonus(9) == 4 && dnd::ProficiencyBonus(12) == 4,
         "levels 9-12 have a +4 proficiency bonus");
  Expect(dnd::ProficiencyBonus(13) == 5 && dnd::ProficiencyBonus(16) == 5,
         "levels 13-16 have a +5 proficiency bonus");
  Expect(dnd::ProficiencyBonus(17) == 6 && dnd::ProficiencyBonus(20) == 6,
         "levels 17-20 have a +6 proficiency bonus");
  Expect(dnd::ProficiencyBonus(0) == 2 && dnd::ProficiencyBonus(30) == 6,
         "the proficiency bonus is clamped to the level range");

  Expect(dnd::IsValidHitDie(6) && dnd::IsValidHitDie(8) &&
             dnd::IsValidHitDie(10) && dnd::IsValidHitDie(12),
         "player hit dice are d6, d8, d10 and d12");
  Expect(!dnd::IsValidHitDie(4) && !dnd::IsValidHitDie(20),
         "other hit dice are rejected");
  Expect(dnd::ParseHitDie("d8") == std::optional<int>{8},
         "the sheet accepts the rules notation d8");
  Expect(dnd::ParseHitDie("8") == std::optional<int>{8},
         "a bare number still means the die size");
  Expect(dnd::ParseHitDie("D12") == std::optional<int>{12},
         "the d prefix is case-insensitive");
  Expect(dnd::ParseHitDie(" d10 ") == std::optional<int>{10},
         "surrounding spaces are trimmed");
  Expect(!dnd::ParseHitDie("2d6+12").has_value() &&
             !dnd::ParseHitDie("d7").has_value() &&
             !dnd::ParseHitDie("d").has_value() &&
             !dnd::ParseHitDie("dd8").has_value() &&
             !dnd::ParseHitDie("d 8").has_value() &&
             !dnd::ParseHitDie("").has_value(),
         "a hit die is a single d6, d8, d10 or d12, not a dice expression");
  Expect(dnd::IsHitDiePrefix("") && dnd::IsHitDiePrefix("d") &&
             dnd::IsHitDiePrefix("1") && dnd::IsHitDiePrefix("d1") &&
             dnd::IsHitDiePrefix("10") && dnd::IsHitDiePrefix("d12"),
         "typing accepts partial hit die notation");
  Expect(!dnd::IsHitDiePrefix("2") && !dnd::IsHitDiePrefix("9") &&
             !dnd::IsHitDiePrefix("d7") && !dnd::IsHitDiePrefix("d13"),
         "typing rejects digits that cannot form a valid hit die");
  Expect(dnd::HitDieAverage(6) == 4 && dnd::HitDieAverage(8) == 5 &&
             dnd::HitDieAverage(10) == 6 && dnd::HitDieAverage(12) == 7,
         "2024 average hit points per hit die");
  Expect(dnd::HitPointsPerLevel(8, 3) == 8,
         "a level adds the hit die average plus Constitution");
  Expect(dnd::HitPointsPerLevel(6, -10) == 1,
         "a level always adds at least one hit point");
  Expect(dnd::HitDiceMaximum(1) == 1 && dnd::HitDiceMaximum(7) == 7,
         "a character has one hit die per level");
  Expect(dnd::HitDiceMaximum(0) == 1 && dnd::HitDiceMaximum(30) == 20,
         "the hit dice pool is clamped to the level range");
  Expect(dnd::HitDiceAvailable(5, 2) == 3, "spent hit dice reduce the pool");
  Expect(dnd::HitDiceAvailable(5, 9) == 0 && dnd::HitDiceAvailable(5, -3) == 5,
         "the available pool never goes negative");
  Expect(dnd::HitDieHeal(5, 3) == 8 && dnd::HitDieHeal(2, -5) == 1,
         "a spent hit die heals its roll plus Constitution, at least one");
  Expect(dnd::IsAbilityScoreLevel(4) && dnd::IsAbilityScoreLevel(8) &&
             dnd::IsAbilityScoreLevel(12) && dnd::IsAbilityScoreLevel(16),
         "ability score improvements come at levels 4, 8, 12 and 16");
  Expect(!dnd::IsAbilityScoreLevel(3) && !dnd::IsAbilityScoreLevel(20),
         "other levels grant no ability score improvement");
  Expect(dnd::kEpicBoonLevel == 19, "the epic boon comes at level 19");
}

auto TestExperience() -> void {
  const dnd::GridMap map(12, 1);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "ally",
                  .owner = "bob",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 0),
              },
              dnd::Token{
                  .id = 3,
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 0),
              },
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 8, 3);

  Expect(
      !server
           .HandleCommand(dnd::AwardXp{.id = 1, .amount = 300}, "alice", false)
           .accepted,
      "players cannot award experience");
  Expect(!server.HandleCommand(dnd::AwardXp{.id = 3, .amount = 100}, "", true)
              .accepted,
         "monsters do not gain experience");
  Expect(!server.HandleCommand(dnd::AwardXp{.id = 1, .amount = 0}, "", true)
              .accepted,
         "zero experience is rejected");
  Expect(
      !server
           .HandleCommand(dnd::AwardXp{.id = 1, .amount = dnd::kMaxXpAward + 1},
                          "", true)
           .accepted,
      "a single award above the limit is rejected");

  const dnd::CommandOutcome single =
      server.HandleCommand(dnd::AwardXp{.id = 1, .amount = 300}, "dm", true);
  Expect(single.accepted, "the DM awards experience");
  bool updated = false;
  bool promotion = false;
  bool hp_gain = false;
  for (const dnd::Event& event : single.events) {
    if (const auto* token = std::get_if<dnd::TokenUpdated>(&event)) {
      updated = token->token.id == 1 && token->token.xp == 300;
    }
    if (const auto* line = std::get_if<dnd::LogLineAdded>(&event)) {
      promotion = promotion || line->line.text.find("получает 2 уровень") !=
                                   std::string::npos;
      hp_gain = hp_gain ||
                line->line.text.find("+5 к максимуму HP") != std::string::npos;
    }
  }
  Expect(updated, "the award broadcasts the updated character");
  Expect(promotion, "a level-up is written to the log");
  Expect(hp_gain, "the log tells how many hit points the level gave");
  Expect(TokenOf(server.State(), 1).xp == 300 &&
             dnd::LevelForXp(TokenOf(server.State(), 1).xp) == 2,
         "experience and the derived level are stored");
  Expect(TokenOf(server.State(), 1).max_hp == 15 &&
             TokenOf(server.State(), 1).hp == 15,
         "a d8 character with no Constitution gains 5 hit points");

  const dnd::CommandOutcome party =
      server.HandleCommand(dnd::AwardXp{.amount = 50, .party = true}, "", true);
  Expect(party.accepted, "the DM awards experience to the whole party");
  Expect(TokenOf(server.State(), 1).xp == 350 &&
             TokenOf(server.State(), 2).xp == 50,
         "every character receives the party award");
  Expect(TokenOf(server.State(), 3).xp == 0, "monsters get nothing");

  for (int i = 0; i < 11; ++i) {
    Expect(
        server.HandleCommand(dnd::AwardXp{.id = 1, .amount = 100000}, "", true)
            .accepted,
        "large single awards are accepted");
  }
  Expect(TokenOf(server.State(), 1).xp == dnd::kMaxXp,
         "stored experience is capped");
  Expect(dnd::LevelForXp(TokenOf(server.State(), 1).xp) == dnd::kMaxLevel,
         "a capped character is level 20");
  Expect(TokenOf(server.State(), 1).max_hp == 15 + (18 * 5),
         "every level from 2 to 20 adds hit points");
  Expect(TokenOf(server.State(), 1).attack_bonus == 4 &&
             TokenOf(server.State(), 1).save_bonus == 4,
         "proficiency tiers from 2 to 20 raise attack and saves by four");

  // Кость хитов и Телосложение: d12 даёт в среднем 7 HP, модификатор +2 —
  // ещё два. С 1 по 5 уровень это четыре прироста и рубеж мастерства.
  const dnd::GameSnapshot gaining{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "tank",
                  .owner = "alice",
                  .hp = 12,
                  .max_hp = 20,
                  .hit_die = 12,
                  .con_modifier = 2,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "downed",
                  .owner = "bob",
                  .hp = 0,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer gaining_server(gaining, 8, 3);
  const dnd::CommandOutcome jump = gaining_server.HandleCommand(
      dnd::AwardXp{.id = 1, .amount = 6500}, "", true);
  Expect(jump.accepted, "a jump to level 5 is accepted");
  bool mastery_line = false;
  bool ability_line = false;
  for (const dnd::Event& event : jump.events) {
    if (const auto* line = std::get_if<dnd::LogLineAdded>(&event)) {
      mastery_line =
          mastery_line ||
          line->line.text.find("бонус мастерства +3") != std::string::npos;
      ability_line =
          ability_line ||
          line->line.text.find("повышение характеристик") != std::string::npos;
    }
  }
  Expect(mastery_line, "the log names the new proficiency bonus");
  Expect(ability_line, "the log reminds about the ability score improvement");
  const dnd::Token& tank = TokenOf(gaining_server.State(), 1);
  Expect(tank.max_hp == 20 + (4 * 9) && tank.hp == 12 + (4 * 9),
         "hit die average and Constitution raise both hit point pools");
  Expect(tank.attack_bonus == 1 && tank.save_bonus == 1,
         "the new proficiency tier raises attack and saves");
  Expect(TokenOf(gaining_server.State(), 2).hp == 0 &&
             TokenOf(gaining_server.State(), 2).max_hp == 10,
         "experience alone does not touch other characters");

  const dnd::CommandOutcome downed = gaining_server.HandleCommand(
      dnd::AwardXp{.id = 2, .amount = 300}, "", true);
  Expect(downed.accepted, "a downed character still gains experience");
  Expect(TokenOf(gaining_server.State(), 2).max_hp == 15 &&
             TokenOf(gaining_server.State(), 2).hp == 0,
         "a downed character keeps zero current hit points");
}

auto TestFeatHpOnLevelUp() -> void {
  dnd::GameSnapshot snapshot;
  snapshot.map = dnd::GridMap(3, 3);
  snapshot.tokens.push_back(dnd::Token{
      .id = 1,
      .name = "Волшебник",
      .hp = 26,
      .max_hp = 26,
      .hit_die = 6,
      .auto_hp = true,
      .xp = dnd::XpForLevel(4),
      .kind = dnd::TokenKind::kPlayer,
      .feats = {{.name = "Крепкий", .hp_per_level = 2}},
  });
  snapshot.next_token_id = 2;
  dnd::GameServer server(snapshot, 8, 3);
  const auto outcome = server.HandleCommand(
      dnd::AwardXp{.id = 1, .amount = dnd::XpForLevel(5) - dnd::XpForLevel(4)},
      "DM", true);
  const auto& token = TokenOf(server.State(), 1);
  Expect(outcome.accepted && token.max_hp == 32 && token.hp == 32,
         "Черта добавляет 2 HP при переходе на 5-й уровень");
  Expect(dnd::CharacterHpPerLevel(token) == 6,
         "Справка листа учитывает черту в приросте HP");
  Expect(std::ranges::any_of(
             outcome.events,
             [](const dnd::Event& event) -> bool {
               const auto* line = std::get_if<dnd::LogLineAdded>(&event);
               return line != nullptr &&
                      line->line.text.find("+6 к максимуму HP") !=
                          std::string::npos;
             }),
         "Журнал показывает фактический прирост HP с чертой");
}

auto TestAutoHitPoints() -> void {
  // Формулы: персонаж на первом уровне берёт максимум кости, дальше —
  // среднее с округлением вверх; монстр — среднее вниз, как в SRD.
  Expect(dnd::CharacterMaxHp(1, 8, 0) == 8,
         "a level 1 d8 character has 8 hit points");
  Expect(dnd::CharacterMaxHp(1, 12, 2) == 14,
         "the first level takes the whole hit die plus Constitution");
  Expect(dnd::CharacterMaxHp(5, 12, 2) == 14 + (4 * 9),
         "later levels add the average hit die plus Constitution");
  Expect(dnd::CharacterMaxHp(1, 6, -10) == 1,
         "the maximum never drops below one hit point");
  Expect(dnd::MonsterMaxHp(2, 6, 0) == 7 && dnd::MonsterMaxHp(7, 10, 3) == 59,
         "monster hit points average the dice downwards");
  Expect(dnd::MonsterMaxHp(2, 6, -1) == 5 && dnd::MonsterMaxHp(0, 8, 0) >= 1,
         "Constitution applies per die and at least one die is used");

  // «Окровавлен» — половина максимума и меньше, но только в сознании.
  dnd::Token bloodied;
  bloodied.hp = 5;
  bloodied.max_hp = 10;
  Expect(dnd::IsBloodied(bloodied), "half hit points is bloodied");
  bloodied.hp = 6;
  Expect(!dnd::IsBloodied(bloodied), "above half is not bloodied");
  bloodied.hp = 0;
  Expect(!dnd::IsBloodied(bloodied),
         "a character at zero hit points is unconscious, not bloodied");

  // Новый персонаж создаётся в авто-режиме: d8 без Телосложения — 8 HP.
  const dnd::GridMap map(8, 1);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .next_token_id = 1,
  };
  dnd::GameServer server(snapshot, 8, 2);
  const dnd::CommandOutcome added = server.HandleCommand(
      dnd::AddToken{
          .name = "hero",
          .cell = CellAt(0, 0),
          .owner = "alice",
          .kind = dnd::TokenKind::kPlayer,
          .max_hp = 10,
          .hit_die = 8,
          .con_modifier = 0,
          .auto_hp = true,
      },
      "", true);
  Expect(added.accepted, "the DM spawns an auto-hit-point character");
  const dnd::TokenId hero = 1;
  Expect(TokenOf(server.State(), hero).auto_hp &&
             TokenOf(server.State(), hero).max_hp == 8 &&
             TokenOf(server.State(), hero).hp == 8,
         "a new d8 character starts with 8 hit points");
  Expect(!server
              .HandleCommand(dnd::SetTokenMaxHp{.id = hero, .max_hp = 20},
                             "alice", false)
              .accepted,
         "/maxhp is refused while the maximum comes from the dice");

  // Опыт до 2 уровня: максимум и текущие HP растут на прирост уровня.
  Expect(server.HandleCommand(dnd::AwardXp{.id = hero, .amount = 300}, "", true)
             .accepted,
         "experience reaches level 2");
  Expect(TokenOf(server.State(), hero).max_hp == 13 &&
             TokenOf(server.State(), hero).hp == 13,
         "level 2 raises the auto maximum and current hit points");

  Expect(
      server.HandleCommand(dnd::DamageToken{.id = hero, .amount = 3}, "", true)
          .accepted,
      "the character takes damage");
  Expect(TokenOf(server.State(), hero).hp == 10, "damage is applied");
  Expect(server.HandleCommand(dnd::AwardXp{.id = hero, .amount = 600}, "", true)
             .accepted,
         "experience reaches level 3");
  Expect(TokenOf(server.State(), hero).max_hp == 18 &&
             TokenOf(server.State(), hero).hp == 15,
         "a level-up shifts current HP by the same delta");

  // Лежачий на нуле не поднимается сам: он получает новый максимум, но
  // остаётся на нуле.
  Expect(server.HandleCommand(dnd::SetTokenHp{.id = hero, .hp = 0}, "", true)
             .accepted,
         "the DM can drop the character to zero");
  Expect(
      server.HandleCommand(dnd::AwardXp{.id = hero, .amount = 1800}, "", true)
          .accepted,
      "a downed character still gains experience");
  Expect(TokenOf(server.State(), hero).max_hp == 23 &&
             TokenOf(server.State(), hero).hp == 0,
         "a downed character stays at zero hit points");

  // Лист пересчитывает максимум при правке кости или числа костей.
  Expect(server
             .HandleCommand(
                 dnd::AddToken{
                     .name = "troll",
                     .cell = CellAt(1, 0),
                     .kind = dnd::TokenKind::kMonster,
                     .hit_die = 8,
                     .hit_dice_count = 2,
                     .auto_hp = true,
                 },
                 "", true)
             .accepted,
         "the DM spawns an auto-hit-point monster");
  const dnd::TokenId troll = 2;
  Expect(TokenOf(server.State(), troll).max_hp == 9 &&
             TokenOf(server.State(), troll).hp == 9,
         "two d8 hit dice give the monster 9 hit points");
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenSheet{
                     .id = troll,
                     .ac = 10,
                     .speed = 9,
                     .hit_die = 8,
                     .con_modifier = 0,
                     .max_hp = 9,
                     .auto_hp = true,
                     .hit_dice_count = 4,
                 },
                 "", true)
             .accepted,
         "the sheet edits the number of monster hit dice");
  Expect(TokenOf(server.State(), troll).max_hp == 18 &&
             TokenOf(server.State(), troll).hp == 18,
         "more hit dice raise the auto maximum");

  // Выключение авто переводит лист в ручной максимум, и /maxhp снова работает.
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenSheet{
                     .id = troll,
                     .ac = 10,
                     .speed = 9,
                     .hit_die = 8,
                     .con_modifier = 0,
                     .max_hp = 30,
                     .auto_hp = false,
                     .hit_dice_count = 4,
                 },
                 "", true)
             .accepted,
         "the sheet switches the token to a manual maximum");
  Expect(!TokenOf(server.State(), troll).auto_hp &&
             TokenOf(server.State(), troll).max_hp == 30,
         "the manual maximum is taken from the sheet");
  Expect(server
             .HandleCommand(dnd::SetTokenMaxHp{.id = troll, .max_hp = 35}, "",
                            true)
             .accepted,
         "/maxhp works again in manual mode");
  Expect(TokenOf(server.State(), troll).max_hp == 35,
         "the manual maximum follows /maxhp");

  // Загрузка сцены восстанавливает инвариант «авто = по кости».
  dnd::GameSnapshot loaded;
  loaded.map = map;
  loaded.tokens.push_back(dnd::Token{
      .id = 1,
      .name = "saved",
      .owner = "alice",
      .hp = 7,
      .max_hp = 99,
      .hit_die = 8,
      .con_modifier = 0,
      .auto_hp = true,
      .kind = dnd::TokenKind::kPlayer,
      .cell = CellAt(2, 0),
  });
  loaded.next_token_id = 2;
  const dnd::GameState reopened(std::move(loaded));
  Expect(TokenOf(reopened, 1).max_hp == 8 && TokenOf(reopened, 1).hp == 1,
         "loading a scene recomputes the auto maximum and keeps a wounded "
         "character conscious");
}

}  // namespace

auto RunLevelTests() -> void {
  TestLevels();
  TestExperience();
  TestFeatHpOnLevelUp();
  TestAutoHitPoints();
}
