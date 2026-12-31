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
auto TestEncounter() -> void {
  const dnd::GridMap map(10, 10);
  dnd::GameState state(map);
  const dnd::TokenId a = state.AddToken("a", CellAt(0, 0));
  const dnd::TokenId b = state.AddToken("b", CellAt(1, 0));
  const dnd::TokenId c = state.AddToken("c", CellAt(2, 0));
  (void)state.SetInitiative(a, 5);
  (void)state.SetInitiative(b, 15);
  (void)state.SetInitiative(c, 10);

  Expect(state.StartEncounter(), "encounter starts");
  Expect(state.EncounterState().active && state.EncounterState().round == 1,
         "encounter begins in round one");
  Expect(state.EncounterState().order.size() == 3 &&
             state.EncounterState().order[0] == b &&
             state.EncounterState().order[1] == c &&
             state.EncounterState().order[2] == a,
         "order is sorted by initiative");
  Expect(state.ActiveTokenId() == b, "first turn goes to the highest roll");

  Expect(state.NextTurn() && state.ActiveTokenId() == c, "second turn");
  Expect(state.NextTurn() && state.ActiveTokenId() == a, "third turn");
  Expect(state.NextTurn() && state.EncounterState().round == 2 &&
             state.ActiveTokenId() == b,
         "wrap advances the round");

  (void)state.SetInitiative(a, 99);
  Expect(state.EncounterState().order[0] == a,
         "changing initiative re-sorts the order");
  Expect(state.ActiveTokenId() == b, "re-sorting keeps the current turn");

  state.RemoveToken(c);
  Expect(state.EncounterState().order.size() == 2,
         "removed tokens leave the order");

  state.EndEncounter();
  Expect(!state.EncounterState().active, "encounter can be ended");
  Expect(!state.NextTurn(), "next turn needs an active encounter");

  dnd::GameState empty(map);
  Expect(!empty.StartEncounter(), "empty encounter is rejected");
}


auto TestEncounterComposition() -> void {
  // Герой видит двух монстров рядом; третий стоит за пределами обзора и в
  // бой при старте не попадает.
  const dnd::GridMap map(12, 4);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 20,
                         .max_hp = 20,
                         .speed = 9,
                         .attack_bonus = 100,
                         .initiative_bonus = 100,
                         .damage = "1d4",
                         .attack_range = 10,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
              dnd::Token{.id = 2,
                         .name = "goblin",
                         .owner = "dm",
                         .hp = 20,
                         .max_hp = 20,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 3,
                         .name = "orc",
                         .owner = "dm",
                         .hp = 20,
                         .max_hp = 20,
                         .ac = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(2, 0)},
              dnd::Token{.id = 4,
                         .name = "far",
                         .owner = "dm",
                         .hp = 20,
                         .max_hp = 20,
                         .ac = 10,
                         .conditions = {dnd::Condition{"застигнут врасплох"}},
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(8, 0)},
          },
      .next_token_id = 5,
  };
  dnd::GameServer server(snapshot, 6, 7);
  const dnd::CommandOutcome start =
      server.HandleCommand(dnd::StartEncounter{}, "", true);
  Expect(start.accepted, "the DM starts a composed encounter");
  const dnd::Encounter before = server.State().EncounterState();
  Expect(before.order.size() == 3 &&
             std::ranges::find(before.order, 4) == before.order.end(),
         "unseen monsters stay out of the encounter");
  Expect(server.State().ActiveTokenId() == 1,
         "the visible party acts first by initiative");

  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(3, 0)},
                            "alice", false)
             .accepted,
         "the hero moves closer to the hidden monster");
  const dnd::CommandOutcome attack = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 4}, "alice", false);
  Expect(attack.accepted, "the hero strikes the newly seen monster");
  const dnd::Encounter after = server.State().EncounterState();
  Expect(after.order.size() == 4 && after.order.back() == 4,
         "a struck monster joins at the end of the round");
  Expect(after.turn_index == before.turn_index,
         "joining does not shift the current turn");
  const dnd::Token joined = TokenOf(server.State(), 4);
  Expect(joined.initiative >= 1 && joined.initiative <= 20,
         "the joining monster rolls a real initiative");
  Expect(!HasCondition(joined, "застигнут врасплох"),
         "the surprise condition is spent when the monster joins");
  Expect(std::ranges::any_of(
             attack.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "вступает в бой") != std::string::npos;
             }),
         "the log announces the joining monster");

  // Игрок состав не правит.
  Expect(!server
              .HandleCommand(
                  dnd::SetEncounterComposition{.id = 4, .joined = false},
                  "alice", false)
              .accepted,
         "players cannot edit the encounter composition");

  // DM выводит монстра из боя.
  Expect(
      server
          .HandleCommand(dnd::SetEncounterComposition{.id = 4, .joined = false},
                         "", true)
          .accepted,
      "the DM removes a monster from the encounter");
  Expect(server.State().EncounterState().order.size() == 3,
         "the removed monster leaves the order");

  // Новый токен в бою получает настоящий бросок, а не нулевую инициативу.
  const dnd::CommandOutcome added =
      server.HandleCommand(dnd::AddToken{.name = "troll",
                                         .cell = CellAt(10, 3),
                                         .owner = "dm",
                                         .kind = dnd::TokenKind::kMonster,
                                         .max_hp = 10},
                           "", true);
  Expect(added.accepted, "the DM adds a monster during the encounter");
  const dnd::Encounter with_troll = server.State().EncounterState();
  Expect(with_troll.order.size() == 4 && with_troll.order.back() == 5,
         "the added monster joins the encounter");
  const dnd::Token troll = TokenOf(server.State(), 5);
  Expect(troll.initiative >= 1 && troll.initiative <= 20,
         "the added monster gets a real initiative roll");
}


auto TestEncounterCommands() -> void {
  const dnd::GridMap map(10, 10);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .initiative = 5,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "goblin",
                         .owner = "dm",
                         .initiative = 15,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(2, 2)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 1);

  Expect(!server.HandleCommand(dnd::StartEncounter{}, "alice", false).accepted,
         "players cannot start an encounter");
  const dnd::CommandOutcome start =
      server.HandleCommand(dnd::StartEncounter{}, "", true);
  Expect(start.accepted, "DM starts the encounter");
  Expect(!start.events.empty() && std::holds_alternative<dnd::EncounterUpdated>(
                                      start.events.front()),
         "start broadcasts EncounterUpdated");
  if (!start.events.empty() &&
      std::holds_alternative<dnd::EncounterUpdated>(start.events.front())) {
    const auto& encounter =
        std::get<dnd::EncounterUpdated>(start.events.front()).encounter;
    Expect(encounter.active && encounter.order.front() == 2,
           "goblin acts first by initiative");
    Expect(server.EventVisibleTo(start.events.front(), "alice"),
           "encounter updates reach players");
  }

  dnd::ClientView view;
  for (const dnd::Event& event : start.events) {
    view.Apply(event);
  }
  Expect(
      view.EncounterState().active && view.EncounterState().order.front() == 2,
      "client view tracks the encounter");

  Expect(!server.HandleCommand(dnd::NextTurn{}, "alice", false).accepted,
         "players cannot advance turns");
  const dnd::CommandOutcome next =
      server.HandleCommand(dnd::NextTurn{}, "", true);
  Expect(next.accepted, "DM advances the turn");
  Expect(server.State().EncounterState().turn_index == 1, "turn pointer moved");

  const dnd::CommandOutcome end =
      server.HandleCommand(dnd::EndEncounter{}, "", true);
  Expect(end.accepted, "DM ends the encounter");
  Expect(!server.State().EncounterState().active, "encounter is cleared");
}


auto TestMovementBudget() -> void {
  const dnd::GridMap map(12, 3);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .initiative = 15,
                         .speed = 9,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 1);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "DM starts the encounter for movement");

  const dnd::GameSnapshot before_move = server.Snapshot();
  const dnd::CommandOutcome full = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(7, 1)}, "alice", false);
  Expect(full.accepted, "player spends the whole turn of movement");
  const std::optional<dnd::Token> after_full = server.State().TokenCopy(1);
  Expect(after_full.has_value() && after_full->movement_used == 6,
         "six cells are charged for the move");

  bool movement_broadcast = false;
  for (const dnd::Event& event : full.events) {
    if (std::holds_alternative<dnd::TokenUpdated>(event)) {
      movement_broadcast =
          std::get<dnd::TokenUpdated>(event).token.movement_used == 6;
    }
  }
  Expect(movement_broadcast, "spent movement travels with TokenUpdated");

  dnd::ClientView view;
  view.Reset(before_move, server.FullFogState());
  for (const dnd::Event& event : full.events) {
    view.Apply(event);
  }
  Expect(view.Tokens().size() == 1 &&
             view.Tokens().front().cell == CellAt(7, 1) &&
             view.Tokens().front().movement_used == 6,
         "client view tracks the spent movement");

  Expect(!server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(7, 1)},
                             "alice", false)
              .accepted,
         "standing still is not a move");
  Expect(!server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(8, 1)},
                             "alice", false)
              .accepted,
         "player cannot move past the movement budget");

  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(8, 1)}, "",
                            true)
             .accepted,
         "DM ignores the movement budget");
  const std::optional<dnd::Token> after_dm = server.State().TokenCopy(1);
  Expect(after_dm.has_value() && after_dm->movement_used == 6,
         "DM moves do not spend movement");

  Expect(server.HandleCommand(dnd::EndEncounter{}, "", true).accepted,
         "DM ends the encounter");
  const std::optional<dnd::Token> after_end = server.State().TokenCopy(1);
  Expect(after_end.has_value() && after_end->movement_used == 0,
         "ending the encounter clears spent movement");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(11, 1)},
                            "alice", false)
             .accepted,
         "movement is unlimited out of combat");

  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "DM restarts the encounter");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(10, 1)},
                            "alice", false)
             .accepted,
         "restarting the encounter restores the budget");
  const dnd::CommandOutcome turn =
      server.HandleCommand(dnd::NextTurn{}, "", true);
  Expect(turn.accepted, "DM advances the turn");
  bool reset_broadcast = false;
  for (const dnd::Event& event : turn.events) {
    if (std::holds_alternative<dnd::TokenUpdated>(event)) {
      reset_broadcast =
          std::get<dnd::TokenUpdated>(event).token.movement_used == 0;
    }
  }
  Expect(reset_broadcast, "a new turn broadcasts the reset movement");
  const std::optional<dnd::Token> after_turn = server.State().TokenCopy(1);
  Expect(after_turn.has_value() && after_turn->movement_used == 0,
         "a new turn restores the spent movement");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(4, 1)},
                            "alice", false)
             .accepted,
         "the new turn allows a fresh move");

  // Клетка внутри глухой стены недостижима, хотя сама она свободна.
  dnd::GridMap walled(8, 8);
  for (int i = 3; i <= 5; ++i) {
    walled.SetBlocked(CellAt(i, 3), true);
    walled.SetBlocked(CellAt(i, 5), true);
    walled.SetBlocked(CellAt(3, i), true);
    walled.SetBlocked(CellAt(5, i), true);
  }
  const dnd::GameSnapshot walled_snapshot{
      .map = walled,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .initiative = 15,
                         .speed = 9,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
          },
      .next_token_id = 2,
  };
  dnd::GameServer walled_server(walled_snapshot, 6, 1);
  Expect(walled_server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "DM starts the encounter in the walled map");
  Expect(!walled_server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(4, 4)},
                             "alice", false)
              .accepted,
         "player cannot jump over a sealed wall");
}


auto TestTurnEconomy() -> void {
  const dnd::GridMap map(16, 3);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .initiative = 20,
                         .ac = 10,
                         .speed = 9,
                         .attack_bonus = 100,
                         .initiative_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "rival",
                         .owner = "bob",
                         .initiative = 10,
                         .ac = 1,
                         .speed = 9,
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 1)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 12, 7);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the DM starts a turn-economy encounter");
  Expect(server.State().ActiveTokenId() == 1, "the hero acts first");

  const dnd::CommandOutcome rival_move = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(2, 2)}, "bob", false);
  Expect(
      !rival_move.accepted && rival_move.reject_reason == "сейчас не ваш ход",
      "a player cannot move on someone else's turn");
  const dnd::CommandOutcome rival_attack = server.HandleCommand(
      dnd::AttackToken{.attacker = 2, .target = 1}, "bob", false);
  Expect(!rival_attack.accepted &&
             rival_attack.reject_reason == "сейчас не ваш ход",
         "an attack outside your turn needs a reaction");
  Expect(server
             .HandleCommand(
                 dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true},
                 "bob", false)
             .accepted,
         "an adjacent target can be attacked as a reaction");
  Expect(TokenOf(server.State(), 2).reaction_used, "the reaction is spent");
  const dnd::CommandOutcome second_reaction = server.HandleCommand(
      dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true}, "bob",
      false);
  Expect(!second_reaction.accepted &&
             second_reaction.reject_reason == "реакция уже потрачена",
         "only one reaction per round");

  Expect(
      server
          .HandleCommand(
              dnd::UseTurnAction{.id = 1, .kind = dnd::TurnActionKind::kDodge},
              "alice", false)
          .accepted,
      "the active player spends the action on Dodge");
  const dnd::Token dodging = TokenOf(server.State(), 1);
  Expect(dodging.action_used && dodging.dodging,
         "Dodge marks the action spent and the token dodging");
  const dnd::CommandOutcome spent_action = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "alice", false);
  Expect(!spent_action.accepted &&
             spent_action.reject_reason == "действие уже потрачено",
         "one action per turn");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(3, 1)},
                            "alice", false)
             .accepted,
         "movement is separate from the action");

  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the DM ends the hero turn");
  Expect(server.State().ActiveTokenId() == 2, "the rival acts next");
  Expect(server
             .HandleCommand(
                 dnd::AttackToken{.attacker = 1, .target = 2, .reaction = true},
                 "alice", false)
             .accepted,
         "the hero reacts on the rival's turn");
  Expect(TokenOf(server.State(), 1).reaction_used,
         "the hero reaction is spent");
  Expect(server
             .HandleCommand(dnd::AttackToken{.attacker = 2, .target = 1}, "bob",
                            false)
             .accepted,
         "the rival uses the action on their own turn");

  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the round returns to the hero");
  const dnd::Token fresh = TokenOf(server.State(), 1);
  Expect(!fresh.action_used && !fresh.reaction_used && !fresh.dodging &&
             fresh.movement_bonus == 0,
         "a new turn restores action, reaction and Dodge");
  Expect(
      server
          .HandleCommand(
              dnd::UseTurnAction{.id = 1, .kind = dnd::TurnActionKind::kDash},
              "alice", false)
          .accepted,
      "Dash spends the action");
  const dnd::Token dashed = TokenOf(server.State(), 1);
  Expect(dashed.movement_bonus == dnd::SpeedToCells(dashed.speed),
         "Dash adds a full speed of movement");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(10, 1)},
                            "alice", false)
             .accepted,
         "the dash budget covers a longer move");
  Expect(TokenOf(server.State(), 1).movement_used == 7,
         "the longer move is charged normally");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1, .conditions = {dnd::Condition{"оглушён"}}},
                 "", true)
             .accepted,
         "the DM stuns the hero");
  const dnd::CommandOutcome stunned_move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(11, 1)}, "alice", false);
  Expect(!stunned_move.accepted &&
             stunned_move.reject_reason == "персонаж недееспособен",
         "an incapacitated token does not move");
  const dnd::CommandOutcome stunned_attack = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "alice", false);
  Expect(!stunned_attack.accepted &&
             stunned_attack.reject_reason == "персонаж недееспособен",
         "an incapacitated token does not attack");
  const dnd::CommandOutcome stunned_action = server.HandleCommand(
      dnd::UseTurnAction{.id = 1, .kind = dnd::TurnActionKind::kHide}, "alice",
      false);
  Expect(!stunned_action.accepted &&
             stunned_action.reject_reason == "персонаж недееспособен",
         "an incapacitated token has no actions");
}

}  // namespace

auto RunEncounterTests() -> void {
  TestEncounter();
  TestEncounterComposition();
  TestEncounterCommands();
  TestMovementBudget();
  TestTurnEconomy();
}
