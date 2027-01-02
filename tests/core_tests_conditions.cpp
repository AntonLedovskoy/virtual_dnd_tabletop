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
auto TestStableRecovery() -> void {
  const auto downed = [](dnd::TokenId id, const char* name, int x,
                         int y) -> dnd::Token {
    return dnd::Token{
        .id = id,
        .name = name,
        .owner = "party",
        .hp = 0,
        .max_hp = 12,
        .conditions = {dnd::Condition{"без сознания"}},
        .kind = dnd::TokenKind::kPlayer,
        .cell = CellAt(x, y),
    };
  };
  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(6, 6),
      .tokens =
          {
              downed(1, "timed", 1, 1),
              downed(2, "medic", 2, 2),
              downed(3, "hurt", 3, 3),
          },
      .next_token_id = 4,
  };
  dnd::GameState state(snapshot);
  const int two_hours = 2 * dnd::kSecondsPerHour;
  (void)state.DeathSave(1, 10, 0, two_hours);
  (void)state.DeathSave(1, 11, 0, two_hours);
  const std::optional<dnd::Token> stable = state.DeathSave(1, 12, 0, two_hours);
  Expect(stable.has_value() && HasCondition(*stable, dnd::kStable) &&
             HasCondition(*stable, dnd::kUnconscious) && stable->hp == 0,
         "three successes give the stable condition at zero hp");
  Expect(!state.DeathSave(1, 10, 0, two_hours).has_value(),
         "a stable character makes no death saves");
  (void)state.AdvanceTime(two_hours - 1);
  const std::optional<dnd::Token> waiting = state.TokenCopy(1);
  Expect(waiting.has_value() && waiting->hp == 0 &&
             HasCondition(*waiting, dnd::kStable),
         "stability lasts 1d4 hours");
  (void)state.AdvanceTime(1);
  const std::optional<dnd::Token> awake = state.TokenCopy(1);
  Expect(awake.has_value() && awake->hp == 1 &&
             !HasCondition(*awake, dnd::kStable) &&
             !HasCondition(*awake, dnd::kUnconscious),
         "an expired stable condition wakes the character with 1 hp");

  // Медицина ставит стабильность сразу; лечение снимает её.
  const std::optional<dnd::Token> medicated =
      state.StabilizeToken(2, dnd::kSecondsPerHour);
  Expect(medicated.has_value() && HasCondition(*medicated, dnd::kStable) &&
             medicated->death_save_successes == 3,
         "medicine stabilizes a dying character");
  const std::optional<dnd::Token> healed = state.HealToken(2, 4);
  Expect(healed.has_value() && healed->hp == 4 &&
             !HasCondition(*healed, dnd::kStable) &&
             !HasCondition(*healed, dnd::kUnconscious),
         "healing clears stability and wakes the character");

  // Урон по стабильному снимает стабильность и даёт провал.
  Expect(state.StabilizeToken(3, dnd::kSecondsPerHour).has_value(),
         "the third character is stabilized");
  const std::optional<dnd::Token> hit = state.DamageToken(3, 1);
  Expect(hit.has_value() && !HasCondition(*hit, dnd::kStable) &&
             hit->death_save_failures == 1,
         "damage ends stability and adds a death save failure");
}

auto TestAutoDeathSave() -> void {
  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(6, 6),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "dying",
                  .owner = "alice",
                  .hp = 0,
                  .max_hp = 10,
                  .conditions = {dnd::Condition{"без сознания"}},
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
  const dnd::CommandOutcome start =
      server.HandleCommand(dnd::StartEncounter{}, "", true);
  Expect(start.accepted, "an encounter with a dying character starts");
  const dnd::Token after_start = TokenOf(server.State(), 1);
  const bool rolled = after_start.hp == 1 ||
                      after_start.death_save_successes > 0 ||
                      after_start.death_save_failures > 0 ||
                      HasCondition(after_start, dnd::kDead);
  Expect(rolled, "a dying character rolls a death save at turn start");

  // Игрок стабилизировать не может, DM — может (проверка Медицины КС 10).
  dnd::GameServer stabilizer(snapshot, 6, 4);
  Expect(!stabilizer.HandleCommand(dnd::Stabilize{.id = 1}, "alice", false)
              .accepted,
         "only the DM stabilizes by command");
  Expect(stabilizer.HandleCommand(dnd::Stabilize{.id = 1}, "", true).accepted,
         "the DM stabilization command is accepted");
}

auto TestUnconsciousProne() -> void {
  const dnd::GridMap map(5, 5);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 5,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 3);
  (void)server.HandleCommand(dnd::DamageToken{.id = 1, .amount = 5}, "alice",
                             false);
  const dnd::Token down = TokenOf(server.State(), 1);
  Expect(down.hp == 0 && HasCondition(down, dnd::kUnconscious) &&
             HasCondition(down, dnd::kProne),
         "zero hp adds both unconscious and prone");

  (void)server.HandleCommand(dnd::HealToken{.id = 1, .amount = 5}, "alice",
                             false);
  const dnd::Token woken = TokenOf(server.State(), 1);
  Expect(!HasCondition(woken, dnd::kUnconscious) &&
             HasCondition(woken, dnd::kProne),
         "healing removes unconsciousness but keeps the character prone");

  // Панель K не может оставить бессознательного персонажа стоящим.
  (void)server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions = {dnd::Condition{"без сознания"}},
      },
      "", true);
  const dnd::Token panel = TokenOf(server.State(), 1);
  Expect(HasCondition(panel, dnd::kUnconscious) &&
             HasCondition(panel, dnd::kProne),
         "the condition panel adds prone with unconsciousness");

  // Старый файл мог сохранить только «без сознания»: загрузка добавляет
  // «сбит с ног».
  dnd::GameSnapshot old = snapshot;
  old.tokens = {
      dnd::Token{
          .id = 1,
          .name = "old",
          .owner = "alice",
          .hp = 0,
          .max_hp = 10,
          .conditions = {dnd::Condition{"без сознания"}},
          .kind = dnd::TokenKind::kPlayer,
          .cell = CellAt(1, 1),
      },
  };
  const dnd::GameState loaded(old);
  const std::optional<dnd::Token> old_token = loaded.TokenCopy(1);
  Expect(old_token.has_value() && HasCondition(*old_token, dnd::kProne),
         "loading an old save adds prone to an unconscious character");
}

auto TestAoeDamage() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "brute",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .save_bonus = -100,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "rogue",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .save_bonus = 100,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 2),
              },
              dnd::Token{
                  .id = 3,
                  .name = "far",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(6, 6),
              },
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 6, 5);
  Expect(server
             .HandleCommand(
                 dnd::SetAoe{
                     .aoe =
                         dnd::AoeTemplate{
                             .shape = dnd::AoeShape::kCircle,
                             .origin = CellAt(1, 1),
                             .radius = 2,
                         },
                 },
                 "", true)
             .accepted,
         "the DM places an area template");
  Expect(server
             .HandleCommand(dnd::AoeDamage{.expression = "2d2", .save_dc = 15},
                            "", true)
             .accepted,
         "the DM damages tokens inside the template");
  const dnd::Token brute = TokenOf(server.State(), 1);
  const dnd::Token rogue = TokenOf(server.State(), 2);
  Expect(brute.hp < rogue.hp, "a failed save takes full damage");
  Expect(rogue.hp < 50, "a successful save still takes half damage");
  Expect(TokenOf(server.State(), 3).hp == 50,
         "tokens outside the template are untouched");
}

auto TestDeathSaves() -> void {
  const dnd::GridMap map(8, 8);
  const auto downed = [](dnd::TokenId id, const char* name, int x,
                         int y) -> dnd::Token {
    return dnd::Token{
        .id = id,
        .name = name,
        .owner = "party",
        .hp = 0,
        .max_hp = 10,
        .conditions = {dnd::Condition{"без сознания"}},
        .kind = dnd::TokenKind::kPlayer,
        .cell = CellAt(x, y),
    };
  };
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              downed(1, "doomed", 1, 1),
              downed(2, "stable", 2, 2),
              downed(3, "lucky", 3, 3),
              downed(4, "hurt", 4, 4),
              downed(5, "smashed", 5, 5),
              downed(6, "critical", 6, 6),
              dnd::Token{
                  .id = 7,
                  .name = "standing",
                  .owner = "party",
                  .hp = 10,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(7, 1),
              },
              dnd::Token{
                  .id = 8,
                  .name = "bruised",
                  .owner = "party",
                  .hp = 5,
                  .max_hp = 20,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(7, 2),
              },
          },
      .next_token_id = 9,
  };
  dnd::GameState state(snapshot);

  // Натуральная 1 — два провала, а не один.
  (void)state.DeathSave(1, 5);
  const std::optional<dnd::Token> doomed = state.DeathSave(1, 1);
  Expect(doomed.has_value() && doomed->death_save_failures == 3,
         "a natural 1 adds two death save failures");
  if (doomed.has_value()) {
    Expect(HasCondition(*doomed, dnd::kDead) &&
               !HasCondition(*doomed, dnd::kUnconscious),
           "three failures kill the character");
  }
  Expect(!state.DeathSave(1, 10).has_value(),
         "a dead character makes no death saves");

  // Стабильность оставляет «без сознания» до первого лечения.
  (void)state.DeathSave(2, 10);
  (void)state.DeathSave(2, 11);
  const std::optional<dnd::Token> stable = state.DeathSave(2, 12);
  Expect(stable.has_value() && stable->death_save_successes == 3,
         "three successes stabilize the character");
  if (stable.has_value()) {
    Expect(HasCondition(*stable, dnd::kUnconscious),
           "a stable character stays unconscious at zero hp");
  }
  Expect(!state.DeathSave(2, 1).has_value(),
         "a stable character makes no more death saves");
  const std::optional<dnd::Token> healed = state.HealToken(2, 5);
  Expect(healed.has_value() && healed->hp == 5 &&
             !HasCondition(*healed, dnd::kUnconscious),
         "healing wakes a stable character");

  const std::optional<dnd::Token> revived = state.DeathSave(3, 20);
  Expect(revived.has_value() && revived->hp == 1 &&
             !HasCondition(*revived, dnd::kUnconscious),
         "a natural twenty brings the character back with 1 HP");

  // Удар по лежачему: один провал, критический — два.
  const std::optional<dnd::Token> hit = state.DamageToken(4, 4);
  Expect(hit.has_value() && hit->death_save_failures == 1,
         "damage at zero hp adds one death save failure");
  const std::optional<dnd::Token> critical = state.DamageToken(6, 4, true);
  Expect(critical.has_value() && critical->death_save_failures == 2,
         "a critical hit at zero hp adds two death save failures");

  const std::optional<dnd::Token> smashed = state.DamageToken(5, 10);
  Expect(smashed.has_value() && HasCondition(*smashed, dnd::kDead),
         "damage equal to max hp kills a downed character outright");

  const std::optional<dnd::Token> burst = state.DamageToken(7, 20);
  Expect(burst.has_value() && HasCondition(*burst, dnd::kDead),
         "massive damage kills even a standing character");
  const std::optional<dnd::Token> survived = state.DamageToken(8, 20);
  Expect(survived.has_value() && survived->hp == 0 &&
             !HasCondition(*survived, dnd::kDead),
         "damage below max hp only drops a standing character");
}

auto TestConditionDurationAndInitiative() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .initiative = 20,
                  .initiative_bonus = 5,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .owner = "dm",
                  .initiative = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 2),
              },
          },
      .next_token_id = 3,
  };

  dnd::GameServer server(snapshot, 6, 1234);
  const dnd::CommandOutcome start =
      server.HandleCommand(dnd::StartEncounter{}, "", true);
  Expect(start.accepted, "the DM starts the encounter");
  for (const dnd::Token& token : server.State().Tokens()) {
    Expect(token.initiative >= 1 + token.initiative_bonus &&
               token.initiative <= 20 + token.initiative_bonus,
           "initiative is rolled with the sheet bonus");
  }
  Expect(std::ranges::any_of(start.events,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::LogLineAdded>(
                                   event);
                             }),
         "initiative rolls are written to the log");

  const dnd::CommandOutcome timed = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions =
              {
                  dnd::Condition{"отравлен", dnd::kSecondsPerRound},
                  dnd::Condition{"без сознания"},
              },
      },
      "", true);
  Expect(timed.accepted, "the DM sets a timed condition");
  const dnd::Token timed_token = TokenOf(server.State(), 1);
  Expect(timed_token.conditions.size() == 3 &&
             HasCondition(timed_token, "отравлен") &&
             HasCondition(timed_token, dnd::kUnconscious) &&
             HasCondition(timed_token, dnd::kProne),
         "timed and permanent conditions coexist, unconscious adds prone");

  // Полный круг: ход гоблина, затем снова ход героя — у состояния кончается
  // срок, а бессрочные «без сознания» и «сбит с ног» остаются.
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the DM advances the turn");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the DM advances the turn again");
  const dnd::Token ticked = TokenOf(server.State(), 1);
  Expect(ticked.conditions.size() == 2 &&
             HasCondition(ticked, dnd::kUnconscious) &&
             HasCondition(ticked, dnd::kProne),
         "timed condition expires at the start of the token turn");

  // Вне боя время двигает только DM, и только когда бой не идёт.
  Expect(!server.HandleCommand(dnd::AdvanceTime{.seconds = 60}, "alice", false)
              .accepted,
         "players cannot advance time");
  Expect(
      !server.HandleCommand(dnd::AdvanceTime{.seconds = 60}, "", true).accepted,
      "time does not advance by hand during combat");
  Expect(server.HandleCommand(dnd::EndEncounter{}, "", true).accepted,
         "the DM ends the encounter");
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1,
                     .conditions =
                         {
                             dnd::Condition{"отравлен", 120},
                             dnd::Condition{"без сознания"},
                         },
                 },
                 "", true)
             .accepted,
         "the DM sets long and permanent conditions");
  const dnd::CommandOutcome step =
      server.HandleCommand(dnd::AdvanceTime{.seconds = 60}, "", true);
  Expect(step.accepted, "the DM advances time out of combat");
  const dnd::Token walked = TokenOf(server.State(), 1);
  Expect(walked.conditions.size() == 3 && HasCondition(walked, "отравлен") &&
             HasCondition(walked, dnd::kUnconscious) &&
             HasCondition(walked, dnd::kProne) &&
             walked.conditions.front().seconds == 60,
         "time advances timed conditions outside combat");
  Expect(std::ranges::any_of(step.events,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::LogLineAdded>(
                                   event);
                             }),
         "advancing time is written to the log");
  Expect(
      !server.HandleCommand(dnd::AdvanceTime{.seconds = 0}, "", true).accepted,
      "zero time is rejected");
  Expect(
      server.HandleCommand(dnd::AdvanceTime{.seconds = 60}, "", true).accepted,
      "the DM advances time again");
  const dnd::Token expired = TokenOf(server.State(), 1);
  Expect(expired.conditions.size() == 2 &&
             HasCondition(expired, dnd::kUnconscious) &&
             HasCondition(expired, dnd::kProne),
         "expired conditions are removed after enough time");

  Expect(dnd::FormatConditionDuration(0) == "до снятия",
         "zero duration means until removed");
  Expect(dnd::FormatConditionDuration(6) == "1 ход", "one round is one turn");
  Expect(dnd::FormatConditionDuration(60) == "1 минута",
         "a minute is formatted as a minute");
  Expect(dnd::FormatConditionDuration(600) == "10 минут",
         "long durations use minutes");
  Expect(dnd::FormatConditionDuration(7200) == "2 часа",
         "hours are used for long durations");
}

auto TestConditionSaves() -> void {
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .initiative = 20,
                  .save_bonus = 100,
                  .initiative_bonus = 100,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "weak",
                  .initiative = 10,
                  .save_bonus = -100,
                  .initiative_bonus = -100,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(2, 2),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 1234);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the DM starts the encounter for condition saves");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1,
                     .conditions =
                         {
                             dnd::Condition{"отравлен", 0, 15},
                             dnd::Condition{"испуган"},
                         },
                 },
                 "", true)
             .accepted,
         "the DM sets a condition with a save DC");
  const dnd::CommandOutcome saved =
      server.HandleCommand(dnd::NextTurn{}, "", true);
  Expect(saved.accepted, "the turn ends and saves are rolled");
  const dnd::Token after_success = TokenOf(server.State(), 1);
  Expect(after_success.conditions.size() == 1 &&
             after_success.conditions.front().name == "испуган",
         "a successful save removes the condition, permanent stays");
  Expect(std::ranges::any_of(
             saved.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               const dnd::LogLine& line =
                   std::get<dnd::LogLineAdded>(event).line;
               return line.text.find("против КС 15") != std::string::npos;
             }),
         "the save roll is written to the log with КС");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 2,
                     .conditions = {dnd::Condition{"захвачен", 0, 15}},
                 },
                 "", true)
             .accepted,
         "the DM sets a condition on the failed saver");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the turn ends again");
  const dnd::Token after_failure = TokenOf(server.State(), 2);
  Expect(after_failure.conditions.size() == 1 &&
             after_failure.conditions.front().name == "захвачен",
         "a failed save keeps the condition");

  const dnd::CommandOutcome dc_changed = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 2,
          .conditions = {dnd::Condition{"захвачен", 0, 18}},
      },
      "", true);
  Expect(dc_changed.accepted &&
             std::ranges::any_of(
                 dc_changed.events,
                 [](const dnd::Event& event) -> bool {
                   if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                     return false;
                   }
                   return std::get<dnd::LogLineAdded>(event).line.text.find(
                              "КС 15→18") != std::string::npos;
                 }),
         "changing the save DC is written to the log");

  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenCombat{
                      .id = 1,
                      .conditions = {dnd::Condition{"отравлен", 0, 31}},
                  },
                  "", true)
              .accepted,
         "a save DC above 30 is rejected");
}

auto TestConditionPaletteAndExhaustion() -> void {
  const auto& palette = dnd::DefaultConditions();
  bool all_listed = true;
  for (const char* name : {
           "ослеплён",
           "очарован",
           "оглох",
           "испуган",
           "захвачен",
           "выведен из строя",
           "невидим",
           "парализован",
           "окаменел",
           "отравлен",
           "сбит с ног",
           "опутан",
           "оглушён",
           "без сознания",
           "истощение",
           "застигнут врасплох",
       }) {
    all_listed =
        all_listed && std::ranges::find(palette, name) != palette.end();
  }
  Expect(all_listed, "palette lists all 2024 conditions");

  dnd::Token token;
  token.speed = 9;
  token.conditions = {dnd::Condition{"истощение"}, dnd::Condition{"истощение"}};
  Expect(dnd::ExhaustionLevel(token) == 2, "two entries are level two");
  Expect(dnd::ExhaustionPenalty(token) == 4, "each level gives -2 to d20");
  Expect(dnd::ExhaustionSpeedPenaltyCells(token) == 2,
         "each level costs 5 feet of speed");
  Expect(dnd::EffectiveSpeedCells(token) == 4,
         "speed in cells drops by the exhaustion level");
  token.conditions.emplace_back("захвачен");
  Expect(dnd::IsSpeedZeroed(token), "grappled speed is zero");
  Expect(dnd::EffectiveSpeedCells(token) == 0,
         "grappled speed has no movement budget");
  token.conditions.clear();
  token.conditions.resize(dnd::kMaxExhaustionLevel,
                          dnd::Condition{"истощение"});
  Expect(dnd::ExhaustionLevel(token) == dnd::kMaxExhaustionLevel,
         "exhaustion is capped at six levels");

  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 10,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "double",
                  .owner = "dm",
                  .hp = 10,
                  .max_hp = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(4, 4),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 99);
  const std::vector<dnd::Condition> maximum(dnd::kMaxExhaustionLevel,
                                            dnd::Condition{"истощение"});
  const dnd::CommandOutcome killed = server.HandleCommand(
      dnd::UpdateTokenCombat{.id = 2, .conditions = maximum}, "", true);
  Expect(killed.accepted, "the DM sets six exhaustion levels");
  const dnd::Token dead = TokenOf(server.State(), 2);
  Expect(dead.hp == 0 && HasCondition(dead, dnd::kDead),
         "six exhaustion levels kill the character");
  Expect(std::ranges::any_of(
             killed.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "истощение 6") != std::string::npos;
             }),
         "exhaustion death is written to the log");
  std::vector<dnd::Condition> too_many = maximum;
  too_many.emplace_back("истощение");
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenCombat{.id = 1, .conditions = too_many}, "",
                  true)
              .accepted,
         "seven exhaustion levels are rejected");

  // Длинный отдых снимает ровно один уровень. Каждый шаг уровня истощения
  // пишется в лог, хотя записи состояния различаются только количеством.
  const auto log_has = [](const dnd::CommandOutcome& outcome,
                          std::string_view text) -> bool {
    return std::ranges::any_of(
        outcome.events, [text](const dnd::Event& event) -> bool {
          if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
            return false;
          }
          return std::get<dnd::LogLineAdded>(event).line.text.find(text) !=
                 std::string::npos;
        });
  };
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1,
                     .conditions = {dnd::Condition{"истощение"}},
                 },
                 "", true)
             .accepted,
         "the DM applies one exhaustion level");
  const dnd::CommandOutcome raised = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions =
              {
                  dnd::Condition{"истощение"},
                  dnd::Condition{"истощение"},
              },
      },
      "", true);
  Expect(raised.accepted, "the DM raises exhaustion to two levels");
  Expect(log_has(raised, "истощение 2/6"),
         "raising exhaustion is written to the log");
  const dnd::CommandOutcome lowered = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions = {dnd::Condition{"истощение"}},
      },
      "", true);
  Expect(lowered.accepted, "the DM lowers exhaustion to one level");
  Expect(log_has(lowered, "истощение 1/6"),
         "lowering exhaustion is written to the log");
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1,
                     .conditions =
                         {
                             dnd::Condition{"истощение"},
                             dnd::Condition{"истощение"},
                         },
                 },
                 "", true)
             .accepted,
         "the DM applies two exhaustion levels");
  Expect(server.HandleCommand(dnd::RestParty{.long_rest = true}, "", true)
             .accepted,
         "the party rests");
  Expect(dnd::ExhaustionLevel(TokenOf(server.State(), 1)) == 1,
         "a long rest removes one exhaustion level");

  // Истощение вычитается и из спасброска от смерти: 10 при −2 — провал.
  const dnd::GameSnapshot dying{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "dying",
                  .hp = 0,
                  .max_hp = 10,
                  .conditions =
                      {
                          dnd::Condition{"без сознания"},
                          dnd::Condition{"истощение"},
                      },
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameState dying_state(dying);
  const std::optional<dnd::Token> failed = dying_state.DeathSave(1, 10, 2);
  Expect(failed.has_value() && failed->death_save_failures == 1,
         "exhaustion lowers a death save result");
  const std::optional<dnd::Token> natural = dying_state.DeathSave(1, 20, 2);
  Expect(natural.has_value() && natural->hp == 1,
         "a natural 20 on a death save still revives");
}

auto TestConditionAttackModifiers() -> void {
  dnd::Token attacker;
  dnd::Token target;
  const auto modes = [&attacker, &target](
                         int distance, int range = 0,
                         bool threatened = false) -> dnd::AttackRollModes {
    return dnd::AttackRollModesFor(attacker, target, distance, range,
                                   threatened, true, true);
  };
  Expect(modes(1).Net() == 0, "plain conditions give a plain attack");

  target.conditions = {dnd::Condition{"сбит с ног"}};
  Expect(modes(1).Net() == 1, "a prone target is easier to hit within 5 ft");
  Expect(modes(3).Net() == -1, "a prone target is harder to hit at range");

  const dnd::Token plain_attacker;
  dnd::Token unconscious_target;
  unconscious_target.conditions = {
      dnd::Condition{"без сознания"},
      dnd::Condition{"сбит с ног"},
  };
  Expect(dnd::AttackRollModesFor(plain_attacker, unconscious_target, 1, 0,
                                 false, true, true)
                 .Net() == 1,
         "an unconscious prone target is easier to hit within 5 ft");
  Expect(dnd::AttackRollModesFor(plain_attacker, unconscious_target, 3, 0,
                                 false, true, true)
                 .Net() == 0,
         "at range the prone disadvantage cancels unconscious advantage");

  target.conditions = {dnd::Condition{"невидим"}};
  Expect(modes(1).Net() == -1, "an invisible target is harder to hit");
  attacker.conditions = {dnd::Condition{"ослеплён"}};
  Expect(modes(1).Net() == -1, "a blinded attacker has disadvantage");

  target.conditions = {};
  attacker.conditions = {dnd::Condition{"захвачен"}};
  Expect(modes(1).Net() == 0, "a grappled attacker can hit the grappler");
  Expect(modes(2).Net() == -1,
         "a grappled attacker has disadvantage on other targets");

  target.conditions = {dnd::Condition{"невидим"}};
  attacker.conditions = {dnd::Condition{"невидим"}};
  Expect(modes(1).advantage && modes(1).disadvantage,
         "an invisible attacker against an invisible target has both");

  dnd::Token prone_target;
  prone_target.conditions = {dnd::Condition{"парализован"}};
  Expect(dnd::IsAutoCriticalOnHit(prone_target, 1),
         "a hit on a paralyzed target within five feet is critical");
  Expect(!dnd::IsAutoCriticalOnHit(prone_target, 2),
         "a paralyzed target at range is not automatically critical");

  dnd::Token archer;
  archer.attack_range = 2;
  const dnd::Token nearby;
  Expect(
      dnd::AttackRollModesFor(archer, nearby, 2, 2, false, true, true).Net() ==
          0,
      "a ranged attack inside normal range is plain");
  Expect(
      dnd::AttackRollModesFor(archer, nearby, 3, 2, false, true, true).Net() ==
          -1,
      "a ranged attack beyond normal range has disadvantage");
  Expect(
      dnd::AttackRollModesFor(archer, nearby, 2, 2, true, true, true).Net() ==
          -1,
      "a ranged attack next to another enemy has disadvantage");

  // Взгляд через затемнение и тьму: не видно цель — помеха, цель не видит
  // атакующего — преимущество, вместе гасятся.
  const dnd::Token plain;
  Expect(
      dnd::AttackRollModesFor(plain, plain, 1, 0, false, false, true).Net() ==
          -1,
      "a target that cannot be seen gives disadvantage");
  Expect(
      dnd::AttackRollModesFor(plain, plain, 1, 0, false, true, false).Net() ==
          1,
      "an unseen attacker has advantage");
  Expect(
      dnd::AttackRollModesFor(plain, plain, 1, 0, false, false, false).Net() ==
          0,
      "mutual concealment cancels out");

  const dnd::GridMap map(8, 1);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 30,
                  .max_hp = 30,
                  .ac = 10,
                  .attack_bonus = 100,
                  .damage = "1d4",
                  .conditions = {dnd::Condition{"ослеплён"}},
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .owner = "dm",
                  .hp = 1000,
                  .max_hp = 1000,
                  .ac = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 5);
  const dnd::CommandOutcome blinded = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "alice", false);
  Expect(blinded.accepted, "a blinded character still attacks");
  Expect(std::ranges::any_of(
             blinded.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "с помехой") != std::string::npos;
             }),
         "condition disadvantage is written to the log");

  // Встать из «сбит с ног» стоит половину скорости, двигаться нельзя
  // захваченному.
  const dnd::GameSnapshot prone_snapshot{
      .map = dnd::GridMap(10, 1),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 10,
                  .max_hp = 10,
                  .speed = 9,
                  .conditions = {dnd::Condition{"сбит с ног"}},
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
          },
      .next_token_id = 2,
      .encounter = dnd::Encounter{.active = true, .order = {1}},
  };
  dnd::GameServer prone_server(prone_snapshot, 6, 3);
  dnd::ClientView prone_view;
  prone_view.Reset(prone_server.Snapshot(), prone_server.FullFogState());
  Expect(!prone_server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(4, 0)},
                             "alice", false)
              .accepted,
         "standing up spends half of the movement budget");
  Expect(prone_server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 0)},
                            "alice", false)
             .accepted,
         "a prone character stands up and moves");
  const dnd::Token stood = TokenOf(prone_server.State(), 1);
  Expect(!HasCondition(stood, "сбит с ног"),
         "standing up removes the prone condition");
  Expect(stood.movement_used == 5,
         "the move charged the standing cost plus the path");

  const dnd::GameSnapshot grappled_snapshot{
      .map = dnd::GridMap(10, 1),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 10,
                  .max_hp = 10,
                  .conditions = {dnd::Condition{"захвачен"}},
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
          },
      .next_token_id = 2,
      .encounter = dnd::Encounter{.active = true, .order = {1}},
  };
  dnd::GameServer grappled_server(grappled_snapshot, 6, 3);
  Expect(!grappled_server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                             "alice", false)
              .accepted,
         "a grappled character cannot move");
}

auto TestCharmAndFear() -> void {
  // 2024: очарованный не атакует очаровавшего, испуганный не приближается к
  // источнику страха. Источник живёт в Condition::source_id.
  dnd::Token charmed;
  charmed.conditions = {dnd::Condition{"очарован", 0, 0, 7}};
  Expect(
      dnd::IsCharmedAgainst(charmed, 7) && !dnd::IsCharmedAgainst(charmed, 8),
      "the charmed creature refuses its charmer only");
  Expect(dnd::ConditionSource(charmed, dnd::kCharmed) == 7,
         "the condition keeps its source");

  dnd::Token afraid;
  afraid.conditions = {dnd::Condition{"испуган", 0, 0, 7}};
  Expect(dnd::FrightenedSource(afraid) == 7,
         "the frightened condition keeps its source");
  Expect(dnd::IsApproaching(CellAt(3, 0), CellAt(2, 0), CellAt(0, 0)),
         "a step toward the source is an approach");
  Expect(!dnd::IsApproaching(CellAt(3, 0), CellAt(4, 0), CellAt(0, 0)),
         "a step away is not an approach");

  // Помеха от испуга действует, только пока источник в поле зрения.
  const dnd::Token target;
  Expect(dnd::AttackRollModesFor(afraid, target, 1, 0, false, true, true, false)
                 .Net() == 0,
         "an unseen fear source stops the frightened disadvantage");
  Expect(dnd::AttackRollModesFor(afraid, target, 1, 0, false, true, true, true)
                 .Net() == -1,
         "a visible fear source keeps the frightened disadvantage");
  afraid.conditions = {dnd::Condition{"испуган"}};
  Expect(dnd::AttackRollModesFor(afraid, target, 1, 0, false, true, true, true)
                 .Net() == -1,
         "fear without a recorded source still gives disadvantage");

  // Стена закрывает источник страха, открытая клетка — нет.
  dnd::GridMap walled(3, 1);
  walled.SetBlocked(CellAt(1, 0), true);
  dnd::Token watcher;
  watcher.cell = CellAt(0, 0);
  const dnd::LightField walled_light = dnd::ComputeLightField(walled, {});
  Expect(!dnd::CanSeeCell(walled, walled_light, watcher, CellAt(2, 0)),
         "a wall hides the fear source");
  const dnd::GridMap open(3, 1);
  const dnd::LightField open_light = dnd::ComputeLightField(open, {});
  Expect(dnd::CanSeeCell(open, open_light, watcher, CellAt(2, 0)),
         "an open cell keeps the fear source in sight");

  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(8, 3),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 30,
                  .max_hp = 30,
                  .ac = 10,
                  .attack_bonus = 0,
                  .damage = "1d4",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(3, 2),
              },
              dnd::Token{
                  .id = 2,
                  .name = "mage",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 3,
                  .name = "goblin",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(4, 2),
              },
              dnd::Token{
                  .id = 4,
                  .name = "wolf",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(3, 1),
              },
          },
      .next_token_id = 5,
  };
  dnd::GameServer server(snapshot, 12, 11);
  const dnd::CommandOutcome self_source = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 3,
          .conditions = {dnd::Condition{"испуган", 0, 0, 3}},
      },
      "dm", true);
  Expect(!self_source.accepted && !self_source.reject_reason.empty(),
         "a condition cannot name its own token as the source");
  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1,
                     .conditions = {dnd::Condition{"очарован", 0, 0, 2}},
                 },
                 "dm", true)
             .accepted,
         "the charmed condition is applied to the hero");
  const dnd::CommandOutcome charmed_attack = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "alice", false);
  Expect(!charmed_attack.accepted &&
             charmed_attack.reject_reason.find("очарован") != std::string::npos,
         "the charmed hero cannot attack the charmer");
  Expect(server
             .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 4},
                            "alice", false)
             .accepted,
         "the charmed hero still attacks another creature");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 3,
                     .conditions = {dnd::Condition{"испуган", 0, 0, 2}},
                 },
                 "dm", true)
             .accepted,
         "the frightened condition is applied to the goblin");
  const dnd::CommandOutcome toward = server.HandleCommand(
      dnd::MoveToken{.id = 3, .target = CellAt(2, 2)}, "dm", true);
  Expect(!toward.accepted &&
             toward.reject_reason.find("источнику страха") != std::string::npos,
         "a frightened creature cannot move closer to the source");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 3, .target = CellAt(5, 2)},
                            "dm", true)
             .accepted,
         "a frightened creature may move away from the source");
}

auto TestConcealmentAttacks() -> void {
  dnd::GridMap map(6, 1);
  map.SetProps(CellAt(1, 0),
               dnd::CellProps{.obscurement = dnd::Obscurement::kHeavy});
  map.SetProps(CellAt(3, 0),
               dnd::CellProps{
                   .light = static_cast<std::uint8_t>(dnd::LightLevel::kDark),
               });
  map.SetProps(CellAt(4, 0),
               dnd::CellProps{
                   .light = static_cast<std::uint8_t>(dnd::LightLevel::kDark),
               });
  const dnd::LightField light = dnd::ComputeLightField(map, {});

  dnd::Token observer;
  observer.cell = CellAt(0, 0);
  Expect(dnd::CanSeeForAttack(map, light, observer, CellAt(0, 0)),
         "a clear cell is seen");
  Expect(!dnd::CanSeeForAttack(map, light, observer, CellAt(1, 0)),
         "heavy obscurement blocks sight into the cell");
  observer.cell = CellAt(1, 0);
  Expect(!dnd::CanSeeForAttack(map, light, observer, CellAt(2, 0)),
         "a creature in heavy obscurement sees nothing");

  observer.cell = CellAt(2, 0);
  Expect(!dnd::CanSeeForAttack(map, light, observer, CellAt(3, 0)),
         "darkness beyond darkvision is not seen");
  observer.darkvision_cells = 2;
  Expect(dnd::CanSeeForAttack(map, light, observer, CellAt(3, 0)),
         "darkvision reaches into darkness");
  observer.darkvision_cells = 0;
  observer.conditions = {dnd::Condition{std::string(dnd::kBlinded)}};
  Expect(!dnd::CanSeeForAttack(map, light, observer, CellAt(2, 0)),
         "a blinded observer sees nothing");

  // Тьма: видящий в темноте бьёт невидящего с преимуществом, обратно — с
  // помехой. Общее затемнение гасится (см. AttackRollModesFor).
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "drow",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .darkvision_cells = 6,
                  .attack_bonus = 100,
                  .damage = "1d4",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(3, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "human",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .attack_bonus = 100,
                  .damage = "1d4",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(4, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 0, 9);
  const auto saw_text = [](const dnd::CommandOutcome& outcome,
                           std::string_view needle) -> bool {
    return std::ranges::any_of(
        outcome.events, [needle](const dnd::Event& event) -> bool {
          if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
            return false;
          }
          return std::get<dnd::LogLineAdded>(event).line.text.find(needle) !=
                 std::string::npos;
        });
  };
  const dnd::CommandOutcome dark_advantage = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(dark_advantage.accepted, "an attack in the dark is accepted");
  Expect(saw_text(dark_advantage, "с преимуществом"),
         "darkvision gives advantage against a blind target");
  const dnd::CommandOutcome dark_disadvantage = server.HandleCommand(
      dnd::AttackToken{.attacker = 2, .target = 1}, "", true);
  Expect(dark_disadvantage.accepted, "the blind target answers");
  Expect(saw_text(dark_disadvantage, "с помехой"),
         "a target it cannot see gives disadvantage");

  // Оба в одном облаке дыма: взаимная слепота гасится — обычный бросок.
  dnd::GridMap smoke(4, 1);
  smoke.SetProps(CellAt(0, 0),
                 dnd::CellProps{.obscurement = dnd::Obscurement::kHeavy});
  smoke.SetProps(CellAt(1, 0),
                 dnd::CellProps{.obscurement = dnd::Obscurement::kHeavy});
  const dnd::GameSnapshot smoke_snapshot{
      .map = smoke,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "a",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .attack_bonus = 100,
                  .damage = "1d4",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "b",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .attack_bonus = 100,
                  .damage = "1d4",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer smoke_server(smoke_snapshot, 0, 11);
  const dnd::CommandOutcome smoke_attack = smoke_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(smoke_attack.accepted, "an attack inside the smoke is accepted");
  Expect(!saw_text(smoke_attack, "с преимуществом") &&
             !saw_text(smoke_attack, "с помехой"),
         "mutual blindness in the smoke cancels out");
}

auto TestHeroicInspiration() -> void {
  const dnd::GridMap map(6, 4);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 20,
                  .max_hp = 20,
                  .ac = 10,
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
              dnd::Token{
                  .id = 2,
                  .name = "target",
                  .owner = "dm",
                  .hp = 100,
                  .max_hp = 100,
                  .ac = 10,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 0),
              },
          },
      .next_token_id = 3,
  };

  // Состояние: одно вдохновение на персонажа, снятие гасит и флаг броска.
  dnd::GameState state(snapshot);
  Expect(state.SetTokenInspiration(1, true).has_value() &&
             TokenOf(state, 1).heroic_inspiration,
         "the DM grants heroic inspiration");
  const std::optional<dnd::Token> spent = state.SpendTokenInspiration(1);
  Expect(spent.has_value() && !spent->heroic_inspiration &&
             spent->inspiration_armed,
         "spending arms the next d20 roll");
  Expect(!state.SpendTokenInspiration(1).has_value(),
         "an armed inspiration cannot be spent twice");
  (void)state.SetTokenInspiration(1, false);
  Expect(!TokenOf(state, 1).heroic_inspiration &&
             !TokenOf(state, 1).inspiration_armed,
         "removing inspiration clears the armed flag too");
  Expect(!state.SpendTokenInspiration(1).has_value(),
         "there is nothing to spend without inspiration");

  // Команды: выдаёт только DM, тратит владелец или DM.
  dnd::GameServer server(snapshot, 6, 17);
  Expect(!server
              .HandleCommand(dnd::SetInspiration{.id = 1, .on = true}, "alice",
                             false)
              .accepted,
         "only the DM grants heroic inspiration");
  Expect(
      server.HandleCommand(dnd::SetInspiration{.id = 1, .on = true}, "", true)
          .accepted,
      "the DM grants heroic inspiration by command");
  Expect(!server.HandleCommand(dnd::SpendInspiration{.id = 1}, "bob", false)
              .accepted,
         "another player cannot spend someone else's inspiration");
  const dnd::CommandOutcome arm =
      server.HandleCommand(dnd::SpendInspiration{.id = 1}, "alice", false);
  Expect(arm.accepted && TokenOf(server.State(), 1).inspiration_armed &&
             !TokenOf(server.State(), 1).heroic_inspiration,
         "the owner spends the inspiration before the roll");
  Expect(!server.HandleCommand(dnd::SpendInspiration{.id = 1}, "alice", false)
              .accepted,
         "an armed inspiration cannot be spent twice");

  // Первый бросок d20 тратит вдохновение: проверка навыка съедает флаг.
  const dnd::CommandOutcome check = server.HandleCommand(
      dnd::SkillCheck{.id = 1, .skill = dnd::Skill::kStealth, .dc = 15}, "",
      true);
  Expect(check.accepted, "the inspired skill check is accepted");
  Expect(!TokenOf(server.State(), 1).inspiration_armed &&
             !TokenOf(server.State(), 1).heroic_inspiration,
         "the inspired roll consumes the inspiration");

  // Вдохновение перебрасывает d20 и берёт лучший результат: среднее такого
  // броска заметно выше 10.5.
  int total = 0;
  constexpr int k_trials = 200;
  for (int i = 0; i < k_trials; ++i) {
    (void)server.HandleCommand(dnd::SetInspiration{.id = 1, .on = true}, "",
                               true);
    (void)server.HandleCommand(dnd::SpendInspiration{.id = 1}, "alice", false);
    const dnd::CommandOutcome roll = server.HandleCommand(
        dnd::SkillCheck{.id = 1, .skill = dnd::Skill::kStealth, .dc = 15}, "",
        true);
    std::string text;
    for (const dnd::Event& event : roll.events) {
      if (std::holds_alternative<dnd::LogLineAdded>(event)) {
        text = std::get<dnd::LogLineAdded>(event).line.text;
      }
    }
    const std::size_t at = text.rfind(" = ");
    total += at == std::string::npos ? 0 : std::stoi(text.substr(at + 3));
  }
  Expect(total > k_trials * 12,
         "an inspired d20 roll takes the higher of two rolls");

  // Атака тоже тратит вдохновение, даже если бросок промахнулся.
  (void)server.HandleCommand(dnd::SetInspiration{.id = 1, .on = true}, "",
                             true);
  (void)server.HandleCommand(dnd::SpendInspiration{.id = 1}, "alice", false);
  (void)server.HandleCommand(dnd::AttackToken{.attacker = 1, .target = 2},
                             "alice", false);
  Expect(!TokenOf(server.State(), 1).inspiration_armed,
         "an attack roll consumes the armed inspiration");
}

auto TestInitiativeConditions() -> void {
  dnd::Token token;
  Expect(dnd::InitiativeRollModesFor(token).Net() == 0,
         "a plain token rolls initiative normally");

  token.conditions = {dnd::Condition{"невидим"}};
  Expect(dnd::InitiativeRollModesFor(token).Net() == 1,
         "an invisible token rolls initiative with advantage");

  token.conditions = {dnd::Condition{std::string(dnd::kIncapacitated)}};
  Expect(dnd::InitiativeRollModesFor(token).Net() == -1,
         "an incapacitated token rolls initiative with disadvantage");

  token.conditions = {dnd::Condition{std::string(dnd::kSurprised)}};
  Expect(dnd::InitiativeRollModesFor(token).Net() == -1,
         "a surprised token rolls initiative with disadvantage");

  token.conditions = {
      dnd::Condition{"невидим"},
      dnd::Condition{std::string(dnd::kSurprised)},
  };
  Expect(dnd::InitiativeRollModesFor(token).Net() == 0,
         "advantage and disadvantage cancel on initiative");

  dnd::Token downed;
  downed.hp = 0;
  Expect(dnd::IsIncapacitated(downed), "a token at zero hp is incapacitated");
  Expect(dnd::InitiativeRollModesFor(downed).Net() == -1,
         "a downed token rolls initiative with disadvantage");
}

auto TestSaveAutoFailAndDodge() -> void {
  // Модификаторы спасбросков 2024: автопровал Силы и Ловкости, уклонение.
  const dnd::Token plain;
  Expect(dnd::SaveRollModesFor(plain, dnd::Ability::kDexterity).Net() == 0 &&
             !dnd::SaveRollModesFor(plain, dnd::Ability::kDexterity).auto_fail,
         "a plain token rolls saves normally");

  for (const char* name :
       {"парализован", "оглушён", "окаменел", "без сознания"}) {
    dnd::Token afflicted;
    afflicted.conditions = {dnd::Condition{name}};
    Expect(
        dnd::SaveRollModesFor(afflicted, dnd::Ability::kStrength).auto_fail &&
            dnd::SaveRollModesFor(afflicted, dnd::Ability::kDexterity)
                .auto_fail,
        "paralyzed-like conditions auto-fail Strength and Dexterity saves");
    Expect(!dnd::SaveRollModesFor(afflicted, dnd::Ability::kConstitution)
                .auto_fail,
           "Strength/Dexterity auto-fail does not touch Constitution saves");
  }

  dnd::Token downed;
  downed.hp = 0;
  Expect(dnd::SaveRollModesFor(downed, dnd::Ability::kDexterity).auto_fail &&
             dnd::AutoFailSaveCondition(downed, dnd::Ability::kDexterity) ==
                 dnd::kUnconscious,
         "a token at zero hp auto-fails Dexterity saves as unconscious");

  dnd::Token restrained;
  restrained.conditions = {dnd::Condition{"опутан"}};
  Expect(
      dnd::SaveRollModesFor(restrained, dnd::Ability::kDexterity).Net() == -1,
      "restrained gives disadvantage on Dexterity saves");
  Expect(dnd::SaveRollModesFor(restrained, dnd::Ability::kStrength).Net() == 0,
         "restrained leaves Strength saves alone");

  dnd::Token dodging;
  dodging.dodging = true;
  Expect(dnd::DodgeActive(dodging), "dodge is active on a capable token");
  Expect(dnd::SaveRollModesFor(dodging, dnd::Ability::kDexterity).Net() == 1,
         "dodge gives advantage on Dexterity saves");
  Expect(dnd::SaveRollModesFor(dodging, dnd::Ability::kStrength).Net() == 0,
         "dodge does not change Strength saves");

  // Уклонение теряется при нулевой скорости и недееспособности, в том числе
  // для спасбросков и атаки.
  const dnd::Token basic_attacker;
  Expect(
      dnd::AttackRollModesFor(basic_attacker, dodging, 1, 0, false, true, true)
              .Net() == -1,
      "dodge gives attacks by a seen attacker disadvantage");
  const dnd::AttackRollModes unseen_attacker = dnd::AttackRollModesFor(
      basic_attacker, dodging, 1, 0, false, true, false);
  Expect(!unseen_attacker.disadvantage && unseen_attacker.advantage,
         "dodge does not give disadvantage to an attacker the target cannot "
         "see");
  dodging.conditions = {dnd::Condition{"захвачен"}};
  Expect(
      !dnd::DodgeActive(dodging) &&
          dnd::SaveRollModesFor(dodging, dnd::Ability::kDexterity).Net() == 0,
      "dodge ends when speed is zero");
  dodging.conditions = {dnd::Condition{std::string(dnd::kIncapacitated)}};
  Expect(!dnd::DodgeActive(dodging),
         "dodge ends while the character is incapacitated");

  // Сервер: автопровал Ловкости у парализованного, вдохновение не тратится.
  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "paralyzed",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .save_bonus = 100,
                  .conditions = {dnd::Condition{"парализован"}},
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "nimble",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .save_bonus = 100,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 2),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 7);
  Expect(
      server.HandleCommand(dnd::SetInspiration{.id = 1, .on = true}, "", true)
          .accepted,
      "the DM grants inspiration to the paralyzed hero");
  Expect(
      server.HandleCommand(dnd::SpendInspiration{.id = 1}, "", true).accepted,
      "inspiration is armed before the save");
  Expect(server
             .HandleCommand(
                 dnd::SetAoe{
                     .aoe =
                         dnd::AoeTemplate{
                             .shape = dnd::AoeShape::kCircle,
                             .origin = CellAt(1, 1),
                             .radius = 2,
                         },
                 },
                 "", true)
             .accepted,
         "the DM places an area template");
  const dnd::CommandOutcome aoe = server.HandleCommand(
      dnd::AoeDamage{.expression = "2d2", .save_dc = 15}, "", true);
  Expect(aoe.accepted, "the DM damages the area");
  const dnd::Token paralyzed = TokenOf(server.State(), 1);
  const dnd::Token nimble = TokenOf(server.State(), 2);
  Expect(paralyzed.hp < nimble.hp,
         "the paralyzed token auto-fails the Dexterity save and takes full "
         "damage");
  Expect(paralyzed.inspiration_armed,
         "an auto-failed save does not consume inspiration");
  Expect(std::ranges::any_of(
             aoe.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               const std::string& text =
                   std::get<dnd::LogLineAdded>(event).line.text;
               return text.find("автопровал («парализован»)") !=
                      std::string::npos;
             }),
         "the auto-fail and its cause are written to the log");

  // Уклонение даёт преимущество на спасброске Ловкости (область бьёт по
  // области): в среднем бросок выше, чем обычный d20.
  const dnd::GameSnapshot dodge_snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "dancer",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(1, 1),
                  .dodging = true,
              },
              dnd::Token{
                  .id = 2,
                  .name = "bound",
                  .owner = "dm",
                  .hp = 50,
                  .max_hp = 50,
                  .save_bonus = 100,
                  .conditions = {dnd::Condition{"опутан"}},
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 2),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer dodge_server(dodge_snapshot, 6, 11);
  (void)dodge_server.HandleCommand(
      dnd::SetAoe{
          .aoe =
              dnd::AoeTemplate{
                  .shape = dnd::AoeShape::kCircle,
                  .origin = CellAt(1, 1),
                  .radius = 2,
              },
      },
      "", true);
  bool saw_advantage = false;
  bool saw_disadvantage = false;
  int dancer_total = 0;
  constexpr int trials = 200;
  for (int i = 0; i < trials; ++i) {
    const dnd::CommandOutcome outcome = dodge_server.HandleCommand(
        dnd::AoeDamage{.expression = "1d2", .save_dc = 15}, "", true);
    Expect(outcome.accepted, "the area command is accepted");
    for (const dnd::Event& event : outcome.events) {
      if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
        continue;
      }
      const std::string& text = std::get<dnd::LogLineAdded>(event).line.text;
      if (text.starts_with("bound: ")) {
        saw_disadvantage =
            saw_disadvantage || text.find("с помехой") != std::string::npos;
        continue;
      }
      if (text.starts_with("dancer: ")) {
        saw_advantage =
            saw_advantage || text.find("с преимуществом") != std::string::npos;
        const std::size_t at = text.rfind(" = ");
        if (at != std::string::npos) {
          dancer_total += std::stoi(text.substr(at + 3));
        }
      }
    }
    (void)dodge_server.HandleCommand(dnd::HealToken{.id = 1, .amount = 50}, "",
                                     true);
    (void)dodge_server.HandleCommand(dnd::HealToken{.id = 2, .amount = 50}, "",
                                     true);
  }
  Expect(saw_advantage && saw_disadvantage,
         "dodge advantage and restrained disadvantage reach the log");
  Expect(dancer_total > trials * 10 + 50,
         "dodge raises the average Dexterity save");
}

}  // namespace

auto RunConditionsTests() -> void {
  TestStableRecovery();
  TestAutoDeathSave();
  TestUnconsciousProne();
  TestAoeDamage();
  TestDeathSaves();
  TestConditionDurationAndInitiative();
  TestConditionSaves();
  TestConditionPaletteAndExhaustion();
  TestConditionAttackModifiers();
  TestCharmAndFear();
  TestConcealmentAttacks();
  TestInitiativeConditions();
  TestHeroicInspiration();
  TestSaveAutoFailAndDodge();
}
