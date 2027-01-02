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
auto TestPendingMove() -> void {
  const dnd::GridMap map(8, 1);
  const auto snapshot = [&map](dnd::Cell cell) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = map,
        .tokens =
            {
                dnd::Token{
                    .id = 1,
                    .name = "hero",
                    .owner = "alice",
                    .kind = dnd::TokenKind::kPlayer,
                    .cell = cell,
                },
            },
        .next_token_id = 2,
    };
  };
  const dnd::FogSnapshot fog{
      .width = 8,
      .height = 1,
      .visible = std::vector<std::uint8_t>(8, 1),
      .explored = std::vector<std::uint8_t>(8, 1),
  };
  dnd::ClientView view;
  view.Reset(snapshot(CellAt(0, 0)), fog);

  view.PredictMove(1, CellAt(3, 0), 100);
  Expect(view.PendingMoveCell(1) == CellAt(3, 0),
         "a pending move draws the token on the target cell");
  Expect(!view.PendingMoveCell(2).has_value(),
         "a pending move belongs only to its token");
  Expect(view.Tokens().front().cell == CellAt(0, 0),
         "the predicted move does not change the server copy");

  view.ExpirePendingMove(100 + dnd::kPendingMoveSeconds - 1);
  Expect(view.PendingMoveCell(1).has_value(),
         "the prediction survives until the timeout");
  view.ExpirePendingMove(100 + dnd::kPendingMoveSeconds);
  Expect(!view.PendingMoveCell(1).has_value(),
         "a lost answer drops the prediction after the timeout");

  view.PredictMove(1, CellAt(4, 0), 200);
  view.Apply(
      dnd::TokenMoved{.id = 1, .from = CellAt(0, 0), .to = CellAt(4, 0)});
  Expect(!view.PendingMoveCell(1).has_value(),
         "the server answer confirms and drops the prediction");
  Expect(view.Tokens().front().cell == CellAt(4, 0),
         "the confirmed move lands in the client view");

  view.PredictMove(1, CellAt(5, 0), 300);
  view.ClearPendingMove();
  Expect(!view.PendingMoveCell(1).has_value(),
         "a rejection clears the prediction");

  view.PredictMove(1, CellAt(6, 0), 400);
  view.Reset(snapshot(CellAt(6, 0)), fog);
  Expect(!view.PendingMoveCell(1).has_value(),
         "a full resync clears the prediction");
}

auto TestOwnership() -> void {
  const dnd::GridMap map(20, 1);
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
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(15, 0),
              },
              dnd::Token{
                  .id = 3,
                  .name = "ally",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(4, 0),
              },
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 3);

  Expect(server.ClientSnapshot("alice").tokens.size() == 1,
         "far goblin and ally are hidden from alice");
  Expect(server.DmSnapshot().tokens.size() == 3, "DM sees the goblin");

  const dnd::CommandOutcome owner_move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(1, 0)}, "alice", false);
  Expect(owner_move.accepted, "owner may move their token");

  const dnd::CommandOutcome foreign_move = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(16, 0)}, "alice", false);
  Expect(!foreign_move.accepted, "player cannot move a DM token");
  Expect(!foreign_move.reject_reason.empty(), "rejection carries a reason");

  const dnd::CommandOutcome dm_move = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(16, 0)}, "", true);
  Expect(dm_move.accepted, "DM may move any token");

  // Монстр всегда принадлежит DM: освободить или передать его нельзя.
  Expect(!server.HandleCommand(dnd::ReleaseToken{.id = 2}, "", true).accepted,
         "the DM cannot release a monster");
  Expect(
      !server.HandleCommand(dnd::SetTokenOwner{.id = 2, .owner = ""}, "", true)
           .accepted,
      "a monster cannot lose its owner");
  Expect(!server
              .HandleCommand(dnd::SetTokenOwner{.id = 2, .owner = "alice"}, "",
                             true)
              .accepted,
         "a monster cannot be handed to a player");
  Expect(TokenOf(server.State(), 2).owner == "dm",
         "the monster stays with the DM");

  const dnd::CommandOutcome locked_move = server.HandleCommand(
      dnd::MoveToken{.id = 3, .target = CellAt(5, 0)}, "bob", false);
  Expect(!locked_move.accepted, "unclaimed characters cannot be moved");

  Expect(server.HandleCommand(dnd::ClaimToken{.id = 3}, "bob", false).accepted,
         "a free character can be claimed before moving");
  const dnd::CommandOutcome free_move = server.HandleCommand(
      dnd::MoveToken{.id = 3, .target = CellAt(5, 0)}, "bob", false);
  Expect(free_move.accepted, "the claimed character can be moved by its owner");

  const dnd::CommandOutcome other_move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 0)}, "bob", false);
  Expect(!other_move.accepted, "players cannot move somebody else's token");
}

auto TestClaimAndTokenAdmin() -> void {
  const dnd::GridMap map(12, 12);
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
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 2),
              },
              dnd::Token{
                  .id = 3,
                  .name = "second",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(3, 3),
              },
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 8, 5);

  const dnd::CommandOutcome monster_claim =
      server.HandleCommand(dnd::ClaimToken{.id = 2}, "alice", false);
  Expect(!monster_claim.accepted, "monsters cannot be claimed");

  const dnd::CommandOutcome locked_move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 1)}, "alice", false);
  Expect(!locked_move.accepted, "unclaimed character is locked");
  Expect(locked_move.reject_reason.find("заберите") != std::string::npos,
         "locked character rejection explains the claim");

  const dnd::CommandOutcome claim =
      server.HandleCommand(dnd::ClaimToken{.id = 1}, "alice", false);
  Expect(claim.accepted, "a player claims a free character");
  Expect(!claim.events.empty() &&
             std::holds_alternative<dnd::TokenUpdated>(claim.events.front()),
         "claim broadcasts a token update");
  Expect(TokenOf(server.State(), 1).owner == "alice",
         "claim stores the player name");
  Expect(
      !server.HandleCommand(dnd::ClaimToken{.id = 3}, "alice", false).accepted,
      "a player cannot claim a second character");

  Expect(!server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 1)},
                             "bob", false)
              .accepted,
         "another player cannot move the claimed token");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 1)},
                            "alice", false)
             .accepted,
         "the owner can move the claimed token");
  Expect(!server.HandleCommand(dnd::ClaimToken{.id = 1}, "bob", false).accepted,
         "a claimed token cannot be stolen");

  const dnd::CommandOutcome assign = server.HandleCommand(
      dnd::SetTokenOwner{.id = 1, .owner = "bob"}, "", true);
  Expect(assign.accepted, "the DM can reassign a character");
  Expect(
      !server.HandleCommand(dnd::ClaimToken{.id = 1}, "alice", false).accepted,
      "the previous owner loses the token after reassignment");
  Expect(server.HandleCommand(dnd::ClaimToken{.id = 1}, "bob", false).accepted,
         "the new owner can claim the reassigned token");

  Expect(!server
              .HandleCommand(dnd::SetTokenOwner{.id = 1, .owner = "alice"},
                             "alice", false)
              .accepted,
         "players cannot assign owners");
  Expect(
      server.HandleCommand(dnd::SetTokenOwner{.id = 1, .owner = ""}, "", true)
          .accepted,
      "the DM can release a character");
  Expect(
      !server.HandleCommand(dnd::ClaimToken{.id = 1}, "alice", false).accepted,
      "a player cannot choose again after the DM released the character");
  Expect(server
             .HandleCommand(dnd::SetTokenOwner{.id = 1, .owner = "alice"}, "",
                            true)
             .accepted,
         "the DM assigns the released character");

  Expect(!server
              .HandleCommand(dnd::RenameToken{.id = 1, .name = "Алиса"},
                             "alice", false)
              .accepted,
         "players cannot rename the token");
  Expect(
      server.HandleCommand(dnd::RenameToken{.id = 1, .name = "Алиса"}, "", true)
          .accepted,
      "the DM renames the token");
  Expect(TokenOf(server.State(), 1).name == "Алиса",
         "the renamed value is stored");
  Expect(!server.HandleCommand(dnd::RenameToken{.id = 1, .name = ""}, "", true)
              .accepted,
         "empty names are rejected");

  Expect(
      server.HandleCommand(dnd::SetTokenHp{.id = 1, .hp = 10}, "alice", false)
          .accepted,
      "the owner can set hp");
  Expect(server
             .HandleCommand(dnd::SetTokenMaxHp{.id = 1, .max_hp = 5}, "alice",
                            false)
             .accepted,
         "the owner can set max hp");
  Expect(TokenOf(server.State(), 1).hp == 5,
         "hp is clamped to the new maximum");
  Expect(!server
              .HandleCommand(dnd::SetTokenMaxHp{.id = 1, .max_hp = 0}, "alice",
                             false)
              .accepted,
         "a zero maximum is rejected");

  const dnd::CommandOutcome color = server.HandleCommand(
      dnd::SetTokenColor{.id = 1, .color = 0xC85046U}, "", true);
  Expect(color.accepted, "the DM can set the colour");
  Expect(TokenOf(server.State(), 1).color == 0xC85046U, "the colour is stored");
  Expect(!server
              .HandleCommand(dnd::SetTokenColor{.id = 1, .color = 0xC85046U},
                             "alice", false)
              .accepted,
         "players cannot set the colour");

  // Лист и состояния правит только DM: игрок их лишь смотрит.
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenSheet{
                      .id = 1,
                      .ac = 16,
                      .speed = 9,
                      .notes = "Атака: +5, 1d8+3",
                      .attack_bonus = 5,
                      .save_bonus = 2,
                      .damage = "1d8+3",
                      .temp_hp = 4,
                  },
                  "alice", false)
              .accepted,
         "players cannot edit the character sheet");
  const dnd::CommandOutcome sheet = server.HandleCommand(
      dnd::UpdateTokenSheet{
          .id = 1,
          .ac = 16,
          .speed = 9,
          .notes = "Атака: +5, 1d8+3",
          .attack_bonus = 5,
          .save_bonus = 2,
          .damage = "1d8+3",
          .temp_hp = 4,
      },
      "", true);
  Expect(sheet.accepted, "the DM can edit the character sheet");
  Expect(TokenOf(server.State(), 1).ac == 16, "КД сохраняется");
  Expect(TokenOf(server.State(), 1).speed == 9, "speed is stored");
  Expect(TokenOf(server.State(), 1).notes == "Атака: +5, 1d8+3",
         "notes are stored");
  Expect(TokenOf(server.State(), 1).attack_bonus == 5,
         "attack bonus is stored");
  Expect(TokenOf(server.State(), 1).save_bonus == 2, "save bonus is stored");
  Expect(TokenOf(server.State(), 1).damage == "1d8+3", "damage is stored");
  Expect(TokenOf(server.State(), 1).temp_hp == 4, "temporary HP are stored");
  Expect(std::ranges::any_of(sheet.events,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::LogLineAdded>(
                                   event);
                             }),
         "sheet changes are written to the log");
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenSheet{
                      .id = 1,
                      .ac = 12,
                      .speed = 9,
                      .notes = "чужое",
                  },
                  "bob", false)
              .accepted,
         "other players cannot edit the sheet");
  Expect(
      !server
           .HandleCommand(
               dnd::UpdateTokenSheet{.id = 1, .ac = 0, .speed = 9, .notes = ""},
               "", true)
           .accepted,
      "некорректный КД отвергается");
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenSheet{
                      .id = 1,
                      .ac = 12,
                      .speed = 9,
                      .temp_hp = 1001,
                  },
                  "", true)
              .accepted,
         "too much temporary HP is rejected");

  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenCombat{
                      .id = 1,
                      .conditions =
                          {
                              dnd::Condition{"сбит с ног"},
                              dnd::Condition{"отравлен"},
                          },
                  },
                  "alice", false)
              .accepted,
         "players cannot update conditions");
  const dnd::CommandOutcome conditions = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions =
              {
                  dnd::Condition{"сбит с ног"},
                  dnd::Condition{"отравлен"},
              },
      },
      "", true);
  Expect(conditions.accepted, "the DM can update conditions");
  Expect(TokenOf(server.State(), 1).conditions.size() == 2,
         "conditions are stored");
  Expect(std::ranges::any_of(conditions.events,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::LogLineAdded>(
                                   event);
                             }),
         "condition changes are written to the log");
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenCombat{
                      .id = 1,
                      .conditions = {dnd::Condition{"чужое"}},
                  },
                  "bob", false)
              .accepted,
         "other players cannot update conditions");
  Expect(!server
              .HandleCommand(
                  dnd::UpdateTokenCombat{
                      .id = 1,
                      .conditions = {dnd::Condition{""}},
                  },
                  "", true)
              .accepted,
         "empty condition is rejected");

  Expect(!server.HandleCommand(dnd::ReleaseToken{.id = 1}, "alice", false)
              .accepted,
         "players cannot release the character");
  Expect(server.HandleCommand(dnd::ReleaseToken{.id = 1}, "", true).accepted,
         "the DM can release the character");
  Expect(TokenOf(server.State(), 1).owner.empty(),
         "released character becomes free");
  Expect(
      !server.HandleCommand(dnd::ClaimToken{.id = 3}, "alice", false).accepted,
      "the player cannot choose another character after the DM released");
  Expect(server
             .HandleCommand(dnd::SetTokenOwner{.id = 3, .owner = "alice"}, "",
                            true)
             .accepted,
         "the DM assigns another character instead");
}

auto TestCaseInsensitiveOwnership() -> void {
  const dnd::GridMap map(10, 1);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(3, 0),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 2, 7);
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(4, 0)},
                            "ALICE", false)
             .accepted,
         "the owner controls the character in any case");
  Expect(FogVisibleAt(server.FogState("Alice"), 4, 0),
         "fog is keyed by the folded player name");
  Expect(!server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(5, 0)},
                             "bob", false)
              .accepted,
         "another player still cannot move the character");

  Expect(server
             .HandleCommand(
                 dnd::AddToken{
                     .name = "scout",
                     .cell = CellAt(6, 0),
                     .kind = dnd::TokenKind::kPlayer,
                     .max_hp = 10,
                 },
                 "", true)
             .accepted,
         "the DM adds a second character");
  Expect(
      !server.HandleCommand(dnd::ClaimToken{.id = 2}, "Alice", false).accepted,
      "a player keeps a single character across case");

  Expect(server
             .HandleCommand(dnd::SetTokenOwner{.id = 2, .owner = "Carol"}, "",
                            true)
             .accepted,
         "the DM assigns an owner by name");
  Expect(
      server.HandleCommand(dnd::ClaimToken{.id = 2}, "carol", false).accepted,
      "the assigned player claims the character in another case");
}

auto TestTokenManagement() -> void {
  const dnd::GridMap map(20, 20);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 4, 3);

  const dnd::CommandOutcome player_add = server.HandleCommand(
      dnd::AddToken{.name = "orc", .cell = CellAt(2, 2)}, "alice", false);
  Expect(!player_add.accepted, "players cannot spawn tokens");

  const dnd::CommandOutcome dm_add = server.HandleCommand(
      dnd::AddToken{.name = "orc", .cell = CellAt(1, 2)}, "", true);
  Expect(dm_add.accepted, "DM can spawn tokens");
  Expect(dm_add.events.size() == 1 &&
             std::holds_alternative<dnd::TokenAdded>(dm_add.events.front()),
         "spawn yields TokenAdded");
  Expect(server.State().Tokens().size() == 2, "spawned token is in the world");
  Expect(server.EventVisibleTo(dm_add.events.front(), "alice"),
         "nearby spawn is visible to players");
  dnd::TokenId spawned = 0;
  if (!dm_add.events.empty() &&
      std::holds_alternative<dnd::TokenAdded>(dm_add.events.front())) {
    spawned = std::get<dnd::TokenAdded>(dm_add.events.front()).token.id;
  }
  if (spawned != 0) {
    Expect(!server
                .HandleCommand(
                    dnd::MoveToken{.id = spawned, .target = CellAt(1, 3)},
                    "alice", false)
                .accepted,
           "spawned monsters are DM-controlled");
  }

  const dnd::CommandOutcome hidden_add = server.HandleCommand(
      dnd::AddToken{.name = "far", .cell = CellAt(15, 15)}, "", true);
  Expect(hidden_add.accepted, "DM can spawn far away");
  Expect(!hidden_add.events.empty() &&
             !server.EventVisibleTo(hidden_add.events.front(), "alice"),
         "far spawn is hidden from players");

  const dnd::CommandOutcome off_map = server.HandleCommand(
      dnd::AddToken{.name = "void", .cell = CellAt(2, 40)}, "", true);
  Expect(!off_map.accepted, "spawn outside the map is rejected");

  const dnd::CommandOutcome hp_owner =
      server.HandleCommand(dnd::SetTokenHp{.id = 1, .hp = 5}, "alice", false);
  Expect(hp_owner.accepted, "owner can change hp");
  Expect(!server.HandleCommand(dnd::SetTokenHp{.id = 1, .hp = 3}, "bob", false)
              .accepted,
         "other players cannot change hp");

  const dnd::CommandOutcome hp_clamp =
      server.HandleCommand(dnd::SetTokenHp{.id = 1, .hp = 999}, "", true);
  Expect(hp_clamp.accepted, "DM hp update is accepted");
  for (const dnd::Token& token : server.State().Tokens()) {
    if (token.id == 1) {
      Expect(token.hp == token.max_hp, "hp is clamped to the maximum");
    }
  }

  const dnd::CommandOutcome init = server.HandleCommand(
      dnd::SetInitiative{.id = 1, .value = 18}, "alice", false);
  Expect(init.accepted, "owner can change initiative");
  for (const dnd::Token& token : server.State().Tokens()) {
    if (token.id == 1) {
      Expect(token.initiative == 18, "initiative is stored");
    }
  }

  dnd::ClientView view;
  view.Reset(server.ClientSnapshot("alice"), server.FogState("alice"));
  for (const dnd::Event& event : dm_add.events) {
    view.Apply(event);
  }
  Expect(view.Tokens().size() == 2, "client view learns about the spawn");

  for (const dnd::Event& event : hp_owner.events) {
    view.Apply(event);
  }
  for (const dnd::Token& token : view.Tokens()) {
    if (token.id == 1) {
      Expect(token.hp == 5, "client view applies hp updates");
    }
  }

  const dnd::CommandOutcome removed =
      server.HandleCommand(dnd::RemoveToken{.id = spawned}, "", true);
  Expect(removed.accepted, "DM can remove tokens");
  for (const dnd::Event& event : removed.events) {
    view.Apply(event);
  }
  Expect(view.Tokens().size() == 1, "client view drops removed tokens");
  Expect(
      !server.HandleCommand(dnd::RemoveToken{.id = 1}, "alice", false).accepted,
      "players cannot remove tokens");
}

}  // namespace

auto RunOwnershipTests() -> void {
  TestPendingMove();
  TestOwnership();
  TestClaimAndTokenAdmin();
  TestCaseInsensitiveOwnership();
  TestTokenManagement();
}
