#include "test_support.h"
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

namespace {
auto TestDamageHealRest() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 20,
                         .max_hp = 20,
                         .temp_hp = 5,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "mage",
                         .owner = "bob",
                         .hp = 0,
                         .max_hp = 10,
                         .conditions = {dnd::Condition{"без сознания"},
                                        dnd::Condition{"отравлен"},
                                        dnd::Condition{"испуган",
                                                       dnd::kSecondsPerHour}},
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 2)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 7);

  dnd::CommandOutcome hit = server.HandleCommand(
      dnd::DamageToken{.id = 1, .amount = 7}, "alice", false);
  Expect(hit.accepted, "the owner can damage their character");
  Expect(TokenOf(server.State(), 1).temp_hp == 0,
         "temporary hp absorbs damage first");
  Expect(TokenOf(server.State(), 1).hp == 18,
         "only the rest of the damage reaches hp");

  hit = server.HandleCommand(dnd::DamageToken{.id = 1, .amount = 30}, "alice",
                             false);
  Expect(hit.accepted, "damage beyond hp is accepted");
  const dnd::Token down = TokenOf(server.State(), 1);
  Expect(down.hp == 0, "hp stops at zero");
  Expect(HasCondition(down, dnd::kUnconscious),
         "zero hp adds the unconscious condition");

  const dnd::CommandOutcome heal = server.HandleCommand(
      dnd::HealToken{.id = 1, .amount = 50}, "alice", false);
  Expect(heal.accepted, "the owner can heal their character");
  const dnd::Token healed = TokenOf(server.State(), 1);
  Expect(healed.hp == 20, "healing stops at max hp");
  Expect(!HasCondition(healed, dnd::kUnconscious),
         "healing removes the unconscious condition");

  Expect(
      !server.HandleCommand(dnd::RestParty{.long_rest = true}, "alice", false)
           .accepted,
      "only the DM declares a rest");

  // Отдых при 0 HP не даёт ничего: лежачий не встаёт и не тратит кости.
  Expect(server.HandleCommand(dnd::RestParty{}, "", true).accepted,
         "the DM declares a short rest");
  const dnd::Token down_rested = TokenOf(server.State(), 2);
  Expect(down_rested.hp == 0 && down_rested.hit_dice_spent == 0,
         "a character at zero hp gains nothing from a short rest");
  Expect(HasCondition(down_rested, dnd::kUnconscious) &&
             HasCondition(down_rested, "отравлен") &&
             !HasCondition(down_rested, "испуган"),
         "time still passes: the timed condition expires, the rest stay");

  const dnd::CommandOutcome wake =
      server.HandleCommand(dnd::HealToken{.id = 2, .amount = 5}, "bob", false);
  Expect(wake.accepted, "healing a downed character is allowed");
  const dnd::Token woken = TokenOf(server.State(), 2);
  Expect(woken.hp == 5 && !HasCondition(woken, dnd::kUnconscious),
         "healing wakes the character");

  Expect(server.HandleCommand(dnd::RestParty{}, "", true).accepted,
         "the DM declares a short rest");
  const dnd::Token rested = TokenOf(server.State(), 2);
  Expect(rested.hp > woken.hp && rested.hp <= rested.max_hp,
         "short rest spends a hit die instead of restoring half of max hp");
  Expect(rested.hit_dice_spent == 1,
         "short rest consumes one hit die at level 1");
  Expect(HasCondition(rested, "отравлен"),
         "short rest keeps conditions that are not timed");

  Expect(server.HandleCommand(dnd::RestParty{}, "", true).accepted,
         "a second short rest is allowed");
  const dnd::Token drained = TokenOf(server.State(), 2);
  Expect(drained.hp == rested.hp && drained.hit_dice_spent == 1,
         "a spent hit die cannot be reused before a long rest");

  // Два уровня истощения: длинный отдых снимает ровно один.
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 2,
                     .conditions = {dnd::Condition{"отравлен"},
                                    dnd::Condition{"истощение"},
                                    dnd::Condition{"истощение"}}},
                 "", true)
             .accepted,
         "the DM sets conditions on the character");
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "the DM declares a long rest");
  const dnd::Token restored = TokenOf(server.State(), 2);
  Expect(restored.hp == restored.max_hp && restored.temp_hp == 0,
         "long rest restores hp");
  Expect(restored.hit_dice_spent == 0, "long rest returns every spent hit die");
  Expect(
      HasCondition(restored, "отравлен") && HasCondition(restored, "истощение"),
      "long rest keeps conditions other than one exhaustion level");
  const int exhaustion_levels = static_cast<int>(std::ranges::count_if(
      restored.conditions, [](const dnd::Condition& condition) -> bool {
        return condition.name == "истощение";
      }));
  Expect(exhaustion_levels == 1,
         "long rest removes exactly one exhaustion level");

  // Длинный отдых не поднимает лежачего и не воскрешает мёртвого.
  Expect(server.HandleCommand(dnd::DamageToken{.id = 2, .amount = 10}, "", true)
             .accepted,
         "the DM can drop the character to zero");
  // Следующий длинный отдых — не раньше чем через 16 часов.
  Expect(!server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
              .accepted,
         "a long rest cannot repeat before 16 hours");
  Expect(
      server.HandleCommand(dnd::AdvanceTime{.seconds = 16 * 60 * 60}, "", true)
          .accepted,
      "the DM advances the clock between long rests");
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "a long rest over a downed party is allowed");
  const dnd::Token still_down = TokenOf(server.State(), 2);
  Expect(still_down.hp == 0 && HasCondition(still_down, dnd::kUnconscious),
         "long rest does not wake a character at zero hp");

  Expect(server.HandleCommand(dnd::DamageToken{.id = 2, .amount = 10}, "", true)
             .accepted,
         "massive damage on a downed character is applied");
  Expect(HasCondition(TokenOf(server.State(), 2), dnd::kDead),
         "damage equal to max hp kills a downed character");
  Expect(
      server.HandleCommand(dnd::AdvanceTime{.seconds = 16 * 60 * 60}, "", true)
          .accepted,
      "the clock advances before the last long rest");
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "the DM can still call a long rest");
  const dnd::Token dead = TokenOf(server.State(), 2);
  Expect(dead.hp == 0 && HasCondition(dead, dnd::kDead),
         "long rest does not revive the dead");
}


auto TestShortRestHitDice() -> void {
  const dnd::GridMap map(6, 6);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 3,
                         .max_hp = 200,
                         .hit_die = 12,
                         .con_modifier = 4,
                         .xp = 900,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              // Слабый модификатор Телосложения: кость не может вылечить
              // меньше 1 HP, даже когда бросок ниже нуля.
              dnd::Token{.id = 2,
                         .name = "frail",
                         .owner = "bob",
                         .hp = 1,
                         .max_hp = 100,
                         .hit_die = 6,
                         .con_modifier = -5,
                         .xp = 900,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 2)},
          },
      .next_token_id = 3,
  };
  dnd::GameState state(snapshot);
  // Фиксированное зерно: тест проверяет границы лечения и учёт костей, а не
  // случайность как таковую.
  // NOLINTNEXTLINE(bugprone-random-generator-seed)
  std::mt19937 rng(2024);

  const std::vector<dnd::RestChange> changes = state.RestParty(false, rng);
  Expect(changes.size() == 2, "both wounded heroes are reported");
  const dnd::RestChange& hero = changes[0];
  Expect(hero.token.hit_dice_spent == 3,
         "a short rest spends a hit die per level while hp is missing");
  Expect(hero.dice_spent == 3 && hero.hp_restored == hero.token.hp - 3,
         "the rest report counts dice and restored hp");
  Expect(hero.token.hp >= 3 + (3 * 5),
         "each spent hit die heals d12 plus Constitution, at least one");
  const dnd::RestChange& frail = changes[1];
  Expect(frail.dice_spent == 3 && frail.hp_restored >= frail.dice_spent,
         "a hit die heals at least 1 HP even with a negative modifier");

  Expect(state.RestParty(false, rng).empty(),
         "a short rest without dice left changes nothing");

  const std::vector<dnd::RestChange> long_rest = state.RestParty(true, rng);
  Expect(long_rest.size() == 2, "a long rest reports both heroes");
  Expect(long_rest[0].token.hp == 200 && long_rest[0].token.hit_dice_spent == 0,
         "a long rest restores hp and every hit die");
  Expect(long_rest[1].token.hp == 100 && long_rest[1].token.hit_dice_spent == 0,
         "a long rest restores the frail hero too");
}


auto TestRestChoicesAndClock() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 1,
                         .max_hp = 100,
                         .hit_die = 8,
                         .con_modifier = 2,
                         .xp = 6500,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "downed",
                         .owner = "bob",
                         .hp = 1,
                         .max_hp = 10,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 2)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 2024);

  // В бою отдых прерывает инициатива.
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the encounter starts");
  const dnd::CommandOutcome in_combat =
      server.HandleCommand(dnd::RestParty{}, "", true);
  Expect(!in_combat.accepted &&
             in_combat.reject_reason.find("инициатива") != std::string::npos,
         "combat rejects a rest");
  Expect(server.HandleCommand(dnd::EndEncounter{}, "", true).accepted,
         "the encounter ends");

  // Игрок сам выбирает, сколько костей потратить.
  const dnd::CommandOutcome one_die =
      server.HandleCommand(dnd::RestParty{.hit_dice = 1}, "", true);
  Expect(one_die.accepted, "a short rest with one hit die is accepted");
  Expect(TokenOf(server.State(), 1).hit_dice_spent == 1,
         "exactly the chosen number of hit dice is spent");
  const int hp_after_one = TokenOf(server.State(), 1).hp;
  Expect(hp_after_one > 1 && hp_after_one < 100,
         "one hit die heals but does not fill the character");

  const dnd::CommandOutcome auto_dice =
      server.HandleCommand(dnd::RestParty{}, "", true);
  Expect(auto_dice.accepted, "a short rest without a limit is accepted");
  Expect(TokenOf(server.State(), 1).hit_dice_spent > 1,
         "the automatic rest spends more dice until full");

  // Длинный отдых — не чаще чем раз в 16 часов.
  const int before_long = server.State().GameTimeSeconds();
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "the first long rest is allowed");
  Expect(server.State().LongRestReadyInSeconds() ==
             dnd::kLongRestCooldownSeconds - 8 * dnd::kSecondsPerHour,
         "a long rest leaves eight more hours of cooldown");
  const dnd::CommandOutcome too_soon =
      server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true);
  Expect(!too_soon.accepted &&
             too_soon.reject_reason.find("не раньше") != std::string::npos,
         "the second long rest is rejected with a clear reason");
  Expect(server.State().GameTimeSeconds() ==
             before_long + 8 * dnd::kSecondsPerHour,
         "a long rest advances the clock by eight hours");
  Expect(
      server.HandleCommand(dnd::AdvanceTime{.seconds = 8 * 60 * 60}, "", true)
          .accepted,
      "the clock advances after the long rest");
  Expect(server.State().LongRestReadyInSeconds() == 0,
         "sixteen hours after the start the next long rest is ready");
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "the next long rest is allowed after the cooldown");

  // Лежачему отдых не помогает: при нуле HP у всех персонажей команда
  // отклоняется с понятной причиной.
  Expect(
      server.HandleCommand(dnd::DamageToken{.id = 1, .amount = 200}, "", true)
          .accepted,
      "the DM drops the hero");
  Expect(
      server.HandleCommand(dnd::DamageToken{.id = 2, .amount = 200}, "", true)
          .accepted,
      "the DM drops the second hero");
  const dnd::CommandOutcome downed =
      server.HandleCommand(dnd::RestParty{}, "", true);
  Expect(!downed.accepted &&
             downed.reject_reason.find("0 HP") != std::string::npos,
         "a party lying at zero hp cannot rest");
}


auto TestConcentration() -> void {
  Expect(dnd::ConcentrationDc(5) == 10 && dnd::ConcentrationDc(20) == 10 &&
             dnd::ConcentrationDc(21) == 10 && dnd::ConcentrationDc(100) == 30,
         "concentration DC is 10 or half damage, capped at 30");

  const dnd::GridMap map(8, 8);
  const auto concentrator = [](dnd::TokenId id, const char* name, int hp,
                               int save_bonus, int x, int y) -> dnd::Token {
    return dnd::Token{.id = id,
                      .name = name,
                      .owner = name,
                      .hp = hp,
                      .max_hp = 10,
                      .save_bonus = save_bonus,
                      .conditions = {dnd::Condition{"концентрация"}},
                      .kind = dnd::TokenKind::kPlayer,
                      .cell = CellAt(x, y)};
  };
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              concentrator(1, "calm", 10, 100, 1, 1),
              concentrator(2, "shaken", 10, -100, 2, 2),
              concentrator(3, "dying", 1, 100, 3, 3),
              concentrator(4, "slain", 1, 100, 4, 4),
              concentrator(5, "stunned", 10, 100, 5, 5),
          },
      .next_token_id = 6,
  };
  dnd::GameServer server(snapshot, 6, 9);
  std::vector<dnd::SpellTemplate> catalog(dnd::DefaultSpells().begin(),
                                          dnd::DefaultSpells().end());
  server.SetSpellCatalog(std::move(catalog));

  Expect(
      server
          .HandleCommand(dnd::DamageToken{.id = 1, .amount = 7}, "calm", false)
          .accepted,
      "damage with concentration is accepted");
  Expect(TokenOf(server.State(), 1).conditions.size() == 1,
         "a successful save keeps concentration");

  Expect(server
             .HandleCommand(dnd::DamageToken{.id = 2, .amount = 7}, "shaken",
                            false)
             .accepted,
         "damage with concentration is accepted");
  Expect(TokenOf(server.State(), 2).conditions.empty(),
         "a failed concentration save removes the condition");

  // 0 HP, смерть и недееспособность рвут концентрацию без спасброска.
  Expect(
      server
          .HandleCommand(dnd::DamageToken{.id = 3, .amount = 5}, "dying", false)
          .accepted,
      "damage dropping the character to zero is accepted");
  Expect(!HasCondition(TokenOf(server.State(), 3), dnd::kConcentration),
         "zero hp breaks concentration");

  Expect(server
             .HandleCommand(dnd::DamageToken{.id = 4, .amount = 20}, "slain",
                            false)
             .accepted,
         "massive damage is accepted");
  const dnd::Token slain = TokenOf(server.State(), 4);
  Expect(HasCondition(slain, dnd::kDead) &&
             !HasCondition(slain, dnd::kConcentration),
         "death breaks concentration");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 5,
                     .conditions = {dnd::Condition{"концентрация"},
                                    dnd::Condition{"оглушён"}}},
                 "", true)
             .accepted,
         "the DM can apply an incapacitating condition");
  const dnd::Token stunned = TokenOf(server.State(), 5);
  Expect(HasCondition(stunned, "оглушён") &&
             !HasCondition(stunned, dnd::kConcentration),
         "incapacitation breaks concentration");
}


auto TestAttack() -> void {
  const dnd::AttackCheck critical = dnd::CheckAttack(20, -100, 1000);
  Expect(critical.hit && critical.critical,
         "natural 20 hits and crits even against a huge AC");
  const dnd::AttackCheck fumble = dnd::CheckAttack(1, 100, 1);
  Expect(!fumble.hit && !fumble.critical, "natural 1 always misses");
  Expect(dnd::CheckAttack(10, 5, 15).hit, "a total equal to AC hits");
  Expect(!dnd::CheckAttack(9, 5, 15).hit, "a total below AC misses");

  const dnd::DiceExpression damage{.count = 2, .sides = 6, .modifier = 3};
  std::mt19937 rng(std::random_device{}());
  for (int i = 0; i < 50; ++i) {
    const dnd::DiceRollResult normal =
        dnd::RollAttackDamage(damage, false, rng);
    Expect(normal.total >= 5 && normal.total <= 15,
           "normal damage adds the modifier once");
    const dnd::DiceRollResult crit = dnd::RollAttackDamage(damage, true, rng);
    Expect(crit.total >= 7 && crit.total <= 27 && crit.rolls.size() == 4,
           "a crit doubles the dice and adds the modifier once");
  }

  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 30,
                         .max_hp = 30,
                         .ac = 10,
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "goblin",
                         .owner = "dm",
                         .hp = 100000,
                         .max_hp = 100000,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(1, 2)},
              dnd::Token{.id = 3,
                         .name = "hidden",
                         .owner = "dm",
                         .hp = 10,
                         .max_hp = 10,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(6, 6)},
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 1, 23);

  Expect(!server
              .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 1},
                             "alice", false)
              .accepted,
         "a token cannot attack itself");
  Expect(!server
              .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 2},
                             "bob", false)
              .accepted,
         "a stranger does not control the attacker");
  Expect(!server
              .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 3},
                             "alice", false)
              .accepted,
         "a target outside the player's sight is rejected");

  dnd::GridMap water_map(4, 1);
  water_map.SetTerrain(CellAt(1, 0), dnd::Terrain::kLava);
  water_map.SetTerrain(CellAt(2, 0), dnd::Terrain::kWater);
  const dnd::GameSnapshot water_snapshot{
      .map = water_map,
      .tokens = {dnd::Token{.id = 1,
                            .name = "archer",
                            .owner = "alice",
                            .hp = 10,
                            .max_hp = 10,
                            .ac = 12,
                            .attack_range = 2,
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(0, 0)},
                 dnd::Token{.id = 2,
                            .name = "goblin",
                            .owner = "dm",
                            .hp = 10,
                            .max_hp = 10,
                            .ac = 10,
                            .kind = dnd::TokenKind::kMonster,
                            .cell = CellAt(3, 0)}},
      .next_token_id = 3,
  };
  dnd::GameServer water_server(water_snapshot, 6, 29);
  Expect(water_server
             .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 2},
                            "alice", false)
             .accepted,
         "lava and water block movement but not attacks across them");
  Expect(!server
              .HandleCommand(dnd::AttackToken{.attacker = 1,
                                              .target = 2,
                                              .advantage = true,
                                              .disadvantage = true},
                             "alice", false)
              .accepted,
         "advantage and disadvantage together are rejected");

  // Проверяем не конкретный бросок, а правило: HP падает ровно тогда, когда
  // в логе записано попадание. 200 атак делают хотя бы одно попадание
  // практически неизбежным (бонус 100 против КД 10).
  const auto run_attack = [&server](bool advantage, bool disadvantage,
                                    std::string_view mode_word) -> bool {
    const int hp_before = TokenOf(server.State(), 2).hp;
    const dnd::CommandOutcome outcome =
        server.HandleCommand(dnd::AttackToken{.attacker = 1,
                                              .target = 2,
                                              .advantage = advantage,
                                              .disadvantage = disadvantage},
                             "alice", false);
    if (!outcome.accepted) {
      return false;
    }
    bool hit = false;
    bool mode = mode_word.empty();
    bool ac = false;
    for (const dnd::Event& event : outcome.events) {
      const auto* line = std::get_if<dnd::LogLineAdded>(&event);
      if (line == nullptr) {
        continue;
      }
      const std::string& text = line->line.text;
      hit = hit || text.find("попадание") != std::string::npos;
      mode = mode || text.find(mode_word) != std::string::npos;
      ac = ac || text.find("против КД 10") != std::string::npos;
    }
    const bool damaged = TokenOf(server.State(), 2).hp < hp_before;
    return mode && ac && hit == damaged;
  };

  Expect(run_attack(false, false, ""),
         "a plain attack applies damage on a hit");
  Expect(run_attack(true, false, "с преимуществом"),
         "an advantaged attack is logged and resolved");
  Expect(run_attack(false, true, "с помехой"),
         "a disadvantaged attack is logged and resolved");
  bool saw_hit = false;
  for (int i = 0; i < 200; ++i) {
    const int hp_before = TokenOf(server.State(), 2).hp;
    Expect(run_attack(false, false, ""),
           "every attack applies damage only on a hit");
    saw_hit = saw_hit || TokenOf(server.State(), 2).hp < hp_before;
  }
  Expect(saw_hit, "a long series of attacks lands at least once");
}


auto TestMeleeReach() -> void {
  Expect(dnd::AttackReachCells(0) == 1, "melee reaches one cell");
  Expect(dnd::AttackReachCells(2) == 4,
         "ranged reach is twice the normal distance");
  Expect(dnd::IsAttackInReach(0, 1), "an adjacent target is in melee reach");
  Expect(dnd::IsAttackInReach(0, 0), "a token can target its own cell");
  Expect(!dnd::IsAttackInReach(0, 2),
         "a target two cells away is out of melee reach");
  Expect(dnd::IsAttackInReach(2, 4), "a shot up to twice the range is allowed");
  Expect(!dnd::IsAttackInReach(2, 5), "a shot beyond twice the range is out");

  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(12, 12),
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "ogre",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(0, 0)},
              dnd::Token{.id = 2,
                         .name = "far",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(0, 2)},
              dnd::Token{.id = 3,
                         .name = "near",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 4,
                         .name = "archer",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .attack_range = 2,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(4, 4)},
              dnd::Token{.id = 5,
                         .name = "long shot",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(8, 4)},
              dnd::Token{.id = 6,
                         .name = "too far",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(9, 4)},
          },
      .next_token_id = 7,
  };
  dnd::GameServer server(snapshot, 6, 44);
  const dnd::CommandOutcome melee_far = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(
      !melee_far.accepted && melee_far.reject_reason == "цель дальше 1 клетки",
      "the server rejects a melee attack two cells away");
  Expect(
      server
          .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 3}, "", true)
          .accepted,
      "a diagonal neighbour is within melee reach");
  Expect(
      server
          .HandleCommand(dnd::AttackToken{.attacker = 4, .target = 5}, "", true)
          .accepted,
      "a ranged attack up to twice the normal range is allowed");
  const dnd::CommandOutcome beyond = server.HandleCommand(
      dnd::AttackToken{.attacker = 4, .target = 6}, "", true);
  Expect(
      !beyond.accepted && beyond.reject_reason == "цель за пределами дистанции",
      "the server rejects a ranged attack beyond twice the range");
}

}  // namespace

auto RunDamageRestTests() -> void {
  TestDamageHealRest();
  TestShortRestHitDice();
  TestRestChoicesAndClock();
  TestConcentration();
  TestAttack();
  TestMeleeReach();
}
