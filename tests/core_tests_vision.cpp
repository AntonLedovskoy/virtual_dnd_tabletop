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
auto TestFogLineOfSight() -> void {
  dnd::GridMap map(5, 1);
  map.SetBlocked(CellAt(3, 0), true);

  dnd::FogOfWar fog(5, 1);
  fog.Recompute(map, {CellAt(0, 0)}, 4);

  Expect(fog.IsVisible(CellAt(0, 0)), "observer cell is visible");
  Expect(fog.IsVisible(CellAt(2, 0)), "open cell before wall is visible");
  Expect(fog.IsVisible(CellAt(3, 0)), "wall tile itself is visible");
  Expect(!fog.IsVisible(CellAt(4, 0)), "cell behind wall is hidden");
  Expect(fog.IsExplored(CellAt(2, 0)), "visible cell becomes explored");
  Expect(!fog.IsExplored(CellAt(4, 0)), "hidden cell is not explored");

  dnd::GridMap tree_map(6, 1);
  tree_map.SetTerrain(CellAt(2, 0), dnd::Terrain::kTree);
  dnd::FogOfWar tree_fog(6, 1);
  tree_fog.Recompute(tree_map, {CellAt(0, 0)}, 5);
  Expect(tree_fog.IsVisible(CellAt(2, 0)), "the tree cell itself is visible");
  Expect(tree_fog.IsVisible(CellAt(5, 0)),
         "a tree is light obscurement and does not shorten sight");

  dnd::GridMap water_map(6, 1);
  water_map.SetTerrain(CellAt(2, 0), dnd::Terrain::kWater);
  water_map.SetTerrain(CellAt(3, 0), dnd::Terrain::kLava);
  dnd::FogOfWar water_fog(6, 1);
  water_fog.Recompute(water_map, {CellAt(0, 0)}, 5);
  Expect(water_fog.IsVisible(CellAt(5, 0)),
         "water and lava do not block sight");

  // Сильное затемнение обрывает луч, но сама клетка видна облаком.
  dnd::GridMap smoke_map(6, 1);
  dnd::CellProps smoke = smoke_map.PropsAt(CellAt(2, 0));
  smoke.obscurement = dnd::Obscurement::kHeavy;
  smoke_map.SetProps(CellAt(2, 0), smoke);
  dnd::FogOfWar smoke_fog(6, 1);
  smoke_fog.Recompute(smoke_map, {CellAt(0, 0)}, 5);
  Expect(smoke_fog.IsVisible(CellAt(2, 0)), "the smoke cell is visible");
  Expect(!smoke_fog.IsVisible(CellAt(3, 0)), "smoke blocks sight beyond it");

  // Слабое затемнение (кустарник) обзор не режет.
  dnd::GridMap haze_map(6, 1);
  dnd::CellProps haze = haze_map.PropsAt(CellAt(2, 0));
  haze.obscurement = dnd::Obscurement::kLight;
  haze_map.SetProps(CellAt(2, 0), haze);
  dnd::FogOfWar haze_fog(6, 1);
  haze_fog.Recompute(haze_map, {CellAt(0, 0)}, 5);
  Expect(haze_fog.IsVisible(CellAt(5, 0)),
         "light obscurement does not block sight");
}

auto TestFogDiagonalSeal() -> void {
  dnd::GridMap sealed(4, 4);
  sealed.SetBlocked(CellAt(1, 0), true);
  sealed.SetBlocked(CellAt(0, 1), true);
  dnd::FogOfWar fog(4, 4);
  fog.Recompute(sealed, {CellAt(0, 0)}, 4);
  Expect(fog.IsVisible(CellAt(0, 0)), "observer cell is visible");
  Expect(!fog.IsVisible(CellAt(1, 1)),
         "walls touching by a corner seal diagonal sight");
  Expect(!fog.IsVisible(CellAt(2, 2)),
         "nothing behind a sealed diagonal corner is visible");

  dnd::GridMap open(4, 4);
  open.SetBlocked(CellAt(1, 0), true);
  dnd::FogOfWar open_fog(4, 4);
  open_fog.Recompute(open, {CellAt(0, 0)}, 4);
  Expect(open_fog.IsVisible(CellAt(1, 1)),
         "a single corner wall still lets sight around it");
}

auto TestFogExploredMemory() -> void {
  const dnd::GridMap map(6, 1);
  dnd::FogOfWar fog(6, 1);

  fog.Recompute(map, {CellAt(0, 0)}, 2);
  Expect(fog.IsVisible(CellAt(1, 0)), "cell visible from first position");

  fog.Recompute(map, {CellAt(5, 0)}, 1);
  Expect(!fog.IsVisible(CellAt(1, 0)), "old cell is no longer visible");
  Expect(fog.IsExplored(CellAt(1, 0)), "old cell stays explored");
  Expect(fog.IsVisible(CellAt(5, 0)), "new observer cell is visible");

  fog.Recompute(map, {CellAt(99, 99)}, 5);
  Expect(!fog.IsVisible(CellAt(5, 0)), "out-of-map observers reveal nothing");

  // Точечная правка после FogChanged: ровно полученное состояние.
  fog.SetCell(CellAt(5, 0), true, true);
  Expect(fog.IsVisible(CellAt(5, 0)) && fog.IsExplored(CellAt(5, 0)),
         "a cell patch makes a cell visible and explored");
  fog.SetCell(CellAt(5, 0), false, true);
  Expect(!fog.IsVisible(CellAt(5, 0)) && fog.IsExplored(CellAt(5, 0)),
         "a cell patch can hide an explored cell");
  fog.SetCell(CellAt(99, 99), true, true);
  Expect(!fog.IsVisible(CellAt(99, 99)), "patches outside the map are ignored");
}

auto TestLightField() -> void {
  dnd::GridMap map(8, 1);
  map.SetAmbientLight(dnd::LightLevel::kDark);
  const dnd::LightField field =
      dnd::ComputeLightField(map, {
                                      dnd::LightSource{
                                          .cell = CellAt(0, 0),
                                          .bright_cells = 1,
                                          .dim_cells = 3,
                                      },
                                  });
  Expect(field.At(CellAt(0, 0)) == dnd::LightLevel::kBright,
         "the source cell is bright");
  Expect(field.At(CellAt(1, 0)) == dnd::LightLevel::kBright,
         "the bright radius covers the next cell");
  Expect(field.At(CellAt(2, 0)) == dnd::LightLevel::kDim,
         "outside the bright radius is dim");
  Expect(field.At(CellAt(3, 0)) == dnd::LightLevel::kDim,
         "the dim radius reaches its edge");
  Expect(field.At(CellAt(4, 0)) == dnd::LightLevel::kDark,
         "beyond the dim radius is dark");

  dnd::GridMap walled(8, 1);
  walled.SetAmbientLight(dnd::LightLevel::kDark);
  walled.SetBlocked(CellAt(2, 0), true);
  const dnd::LightField wall_light =
      dnd::ComputeLightField(walled, {
                                         dnd::LightSource{
                                             .cell = CellAt(0, 0),
                                             .bright_cells = 1,
                                             .dim_cells = 6,
                                         },
                                     });
  Expect(wall_light.At(CellAt(2, 0)) == dnd::LightLevel::kDim,
         "the wall face itself is lit");
  Expect(wall_light.At(CellAt(3, 0)) == dnd::LightLevel::kDark,
         "cells behind a wall stay dark");

  // Кисть редактора задаёт свет клетки, пока источник его не поднимет.
  dnd::GridMap painted(3, 1);
  dnd::CellProps props = painted.PropsAt(CellAt(1, 0));
  props.light = static_cast<std::uint8_t>(dnd::LightLevel::kDim);
  painted.SetProps(CellAt(1, 0), props);
  const dnd::LightField painted_light = dnd::ComputeLightField(painted, {});
  Expect(painted_light.At(CellAt(1, 0)) == dnd::LightLevel::kDim,
         "a painted cell keeps its light");
  Expect(painted_light.At(CellAt(0, 0)) == dnd::LightLevel::kBright,
         "other cells use the ambient light");

  Expect(dnd::LightCellsFromMeters(9) == 6 && dnd::LightMetersFromCells(6) == 9,
         "meters and cells convert both ways");
}

auto TestDarkvisionAndSmoke() -> void {
  dnd::GridMap map(8, 1);
  map.SetAmbientLight(dnd::LightLevel::kDark);
  const dnd::LightField dark = dnd::ComputeLightField(map, {});
  dnd::FogOfWar fog(8, 1);
  fog.Recompute(map,
                {dnd::Observer{.cell = CellAt(0, 0), .darkvision_cells = 3}},
                dark, 0);
  Expect(fog.IsVisible(CellAt(0, 0)),
         "the observer sees its own cell in the dark");
  Expect(fog.IsVisible(CellAt(3, 0)), "darkvision reaches its radius");
  Expect(!fog.IsVisible(CellAt(4, 0)), "beyond darkvision is unseen");
  Expect(fog.LightAt(CellAt(0, 0)) == dnd::LightLevel::kDark,
         "a cell seen by darkvision stays dark for drawing");

  dnd::FogOfWar blind(8, 1);
  blind.Recompute(map,
                  {
                      dnd::Observer{
                          .cell = CellAt(0, 0),
                          .darkvision_cells = 6,
                          .blinded = true,
                      },
                  },
                  dark, 0);
  Expect(!blind.IsVisible(CellAt(0, 0)) && !blind.IsVisible(CellAt(3, 0)),
         "a blinded observer sees nothing");

  // Сильное затемнение: облако видно, луча за ним нет.
  dnd::GridMap smoke(8, 1);
  dnd::CellProps smoke_props = smoke.PropsAt(CellAt(2, 0));
  smoke_props.obscurement = dnd::Obscurement::kHeavy;
  smoke.SetProps(CellAt(2, 0), smoke_props);
  const dnd::LightField bright = dnd::ComputeLightField(smoke, {});
  dnd::FogOfWar smoke_fog(8, 1);
  smoke_fog.Recompute(smoke, {dnd::Observer{.cell = CellAt(0, 0)}}, bright, 0);
  Expect(smoke_fog.IsVisible(CellAt(2, 0)),
         "the smoke cloud itself is visible");
  Expect(!smoke_fog.IsVisible(CellAt(3, 0)), "smoke blocks sight");

  // Наблюдатели сливаются: тёмное зрение одного видит за всю партию.
  dnd::FogOfWar group(8, 1);
  group.Recompute(
      map,
      {
          dnd::Observer{.cell = CellAt(0, 0)},
          dnd::Observer{.cell = CellAt(7, 0), .darkvision_cells = 2},
      },
      dark, 0);
  Expect(group.IsVisible(CellAt(6, 0)), "another observer's darkvision counts");
}

auto TestTokenLight() -> void {
  dnd::GridMap map(10, 1);
  map.SetAmbientLight(dnd::LightLevel::kDark);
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
                  .cell = CellAt(6, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 0);
  Expect(server.ClientSnapshot("alice").tokens.size() == 1,
         "a monster in the dark is hidden");

  const dnd::CommandOutcome foreign = server.HandleCommand(
      dnd::SetTokenLight{.id = 1, .bright_cells = 3, .dim_cells = 6}, "bob",
      false);
  Expect(!foreign.accepted, "a stranger cannot light another token");

  const dnd::CommandOutcome lit = server.HandleCommand(
      dnd::SetTokenLight{.id = 1, .bright_cells = 3, .dim_cells = 6}, "alice",
      false);
  Expect(lit.accepted, "the owner lights their own token");
  Expect(server.State().Tokens().front().light_bright_cells == 3 &&
             server.State().Tokens().front().light_dim_cells == 6,
         "token light is stored in cells");
  Expect(FogVisibleAt(server.FogState("alice"), 6, 0),
         "the torch lights the corridor for its owner");
  Expect(server.ClientSnapshot("alice").tokens.size() == 2,
         "a monster in the light is revealed");

  const dnd::CommandOutcome off =
      server.HandleCommand(dnd::SetTokenLight{.id = 1}, "alice", false);
  Expect(
      off.accepted && server.State().Tokens().front().light_bright_cells == 0,
      "an empty light puts the torch out");
  Expect(server.ClientSnapshot("alice").tokens.size() == 1,
         "the monster disappears in the dark again");

  // Дым прячет существо, хотя облако видно.
  dnd::GridMap smoky(10, 1);
  smoky.SetAmbientLight(dnd::LightLevel::kBright);
  dnd::CellProps smoke = smoky.PropsAt(CellAt(6, 0));
  smoke.obscurement = dnd::Obscurement::kHeavy;
  smoky.SetProps(CellAt(6, 0), smoke);
  dnd::GameSnapshot smoky_snapshot = snapshot;
  smoky_snapshot.map = std::move(smoky);
  const dnd::GameServer smoke_server(smoky_snapshot, 0);
  Expect(FogVisibleAt(smoke_server.FogState("alice"), 6, 0),
         "the smoke cloud is visible to the party");
  Expect(smoke_server.ClientSnapshot("alice").tokens.size() == 1,
         "a token inside smoke is hidden");
}

// Ослеплённый персонаж не должен видеть партию: у игрока есть персонаж, значит
// его личный туман пуст, и партийный обзор ему не подменяет зрение.

auto TestBlindedCharacterKeepsOwnFog() -> void {
  dnd::GridMap map(10, 1);
  map.SetAmbientLight(dnd::LightLevel::kDark);
  dnd::GameSnapshot snapshot{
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
              // Второй персонаж партии без владельца: он даёт партийный туман,
              // которым не должен пользоваться ослеплённый игрок.
              dnd::Token{
                  .id = 2,
                  .name = "ally",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(9, 0),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 0);
  Expect(FogVisibleAt(server.FogState("alice"), 0, 0),
         "a sighted character sees its own cell first");

  // Боевой путь: DM ставит состояние командой, а не правкой снимка.
  const dnd::CommandOutcome blind = server.HandleCommand(
      dnd::UpdateTokenCombat{
          .id = 1,
          .conditions = {dnd::Condition("ослеплён")},
      },
      "", true);
  Expect(blind.accepted, "the DM blinds the hero by command");
  Expect(!FogVisibleAt(server.FogState("alice"), 0, 0),
         "blinding clears the personal fog right away");
  Expect(server.ClientSnapshot("alice").tokens.empty(),
         "blinding hides every token from that player");
  Expect(FogVisibleAt(server.FogState("bob"), 9, 0),
         "an unowned player still shares the party view");

  snapshot.tokens.front().conditions.emplace_back(std::string(dnd::kBlinded));
  const dnd::GameServer blinded(snapshot, 0);
  Expect(!FogVisibleAt(blinded.FogState("alice"), 0, 0),
         "a blinded character sees nothing, not even its own cell");
  Expect(!FogVisibleAt(blinded.FogState("alice"), 9, 0),
         "a blinded player gets no party view");
  Expect(blinded.ClientSnapshot("alice").tokens.empty(),
         "a blinded player receives no tokens");
  Expect(FogVisibleAt(blinded.FogState("bob"), 9, 0),
         "a player without a character still shares the party view");
}

auto TestServerVisibility() -> void {
  dnd::GridMap map(10, 2);
  map.SetBlocked(CellAt(5, 0), true);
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
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(8, 0),
              },
          },
      .next_token_id = 3,
  };

  dnd::GameServer server(snapshot, 10);

  Expect(TokenOf(server.State(), 2).owner == "dm",
         "an unowned monster is given to the DM on load");

  const dnd::GameSnapshot client = server.ClientSnapshot("alice");
  Expect(client.tokens.size() == 1, "hidden token is not in client snapshot");
  Expect(client.tokens.front().id == 1, "visible token is in client snapshot");
  Expect(server.DmSnapshot().tokens.size() == 2, "DM snapshot sees everything");

  dnd::ClientView view;
  view.Reset(server.ClientSnapshot("alice"), server.FogState("alice"));
  Expect(view.Fog().IsVisible(CellAt(0, 0)), "view receives server fog");
  Expect(!view.Fog().IsVisible(CellAt(8, 0)), "goblin cell is hidden");

  const dnd::CommandOutcome hidden = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(9, 0)}, "", true);
  Expect(hidden.accepted, "the DM may move a hidden token");
  bool hidden_move_visible = false;
  for (const dnd::Event& event : hidden.events) {
    if (std::holds_alternative<dnd::TokenMoved>(event)) {
      hidden_move_visible = server.EventVisibleTo(event, "alice");
    }
    view.Apply(event);
  }
  Expect(!hidden_move_visible, "hidden move is not visible to players");
  Expect(view.Tokens().size() == 1, "client view still hides the goblin");

  const dnd::CommandOutcome own = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(1, 0)}, "alice", false);
  Expect(own.accepted, "visible move is accepted");
  bool own_move_visible = false;
  for (const dnd::Event& event : own.events) {
    if (std::holds_alternative<dnd::TokenMoved>(event)) {
      own_move_visible = server.EventVisibleTo(event, "alice");
    }
    view.Apply(event);
  }
  Expect(own_move_visible, "visible move is visible to players");
  Expect(view.Tokens().front().cell == CellAt(1, 0), "client view moves token");

  // Токен, скрытый при входе клиента, должен появиться, когда он попадёт
  // в поле зрения игрока. После команды приложение присылает полный срез.
  const dnd::CommandOutcome reveal = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(4, 0)}, "", true);
  Expect(reveal.accepted, "goblin move into sight is accepted");
  for (const dnd::Event& event : reveal.events) {
    view.Apply(event);
  }
  view.Reset(server.ClientSnapshot("alice"), server.FogState("alice"));
  Expect(view.Tokens().size() == 2,
         "revealed token appears in the client view");
}

auto TestDynamicFogObservers() -> void {
  dnd::GridMap map(12, 1);
  map.SetBlocked(CellAt(5, 0), true);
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
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 2, 2);
  Expect(!FogVisibleAt(server.FogState("alice"), 10, 0),
         "far cells start outside the player's vision");

  const dnd::CommandOutcome added = server.HandleCommand(
      dnd::AddToken{
          .name = "ally",
          .cell = CellAt(10, 0),
          .owner = "bob",
          .kind = dnd::TokenKind::kPlayer,
          .max_hp = 10,
      },
      "", true);
  Expect(added.accepted, "the DM can add a player character");
  Expect(FogVisibleAt(server.FogState("bob"), 10, 0),
         "a new character gives its player vision");
  Expect(!FogVisibleAt(server.FogState("alice"), 10, 0),
         "another player does not get vision from it");

  const dnd::CommandOutcome removed =
      server.HandleCommand(dnd::RemoveToken{.id = 2}, "", true);
  Expect(removed.accepted, "the DM can remove the character");
  Expect(!FogVisibleAt(server.FogState("bob"), 10, 0),
         "removing a character removes its vision");
  Expect(FogExploredAt(server.FogState("bob"), 10, 0),
         "the cell stays explored after the character leaves");
}

// Туман живёт в сцене: отмена, загрузка и смена карты его не обнуляют.

auto TestFogSurvivesReset() -> void {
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
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 2, 4);
  Expect(FogExploredAt(server.FogState("alice"), 1, 0),
         "the starting area is explored");
  Expect(!FogExploredAt(server.FogState("alice"), 10, 0),
         "far cells start unexplored");

  const dnd::GameSnapshot before = server.Snapshot();
  Expect(before.fog.size() == 2,
         "the scene keeps the player fog and the party fog");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(10, 0)},
                            "", true)
             .accepted,
         "the character moves across the map");
  Expect(FogExploredAt(server.FogState("alice"), 10, 0),
         "the destination becomes explored");

  // Отмена (Ctrl+Z): мир возвращается вместе с туманом того момента.
  server.Reset(before);
  Expect(FogExploredAt(server.FogState("alice"), 1, 0),
         "undo keeps the cells explored before the action");
  Expect(!FogExploredAt(server.FogState("alice"), 10, 0),
         "undo forgets cells explored by the undone action");

  // Новый сервер из снимка — это загрузка сохранения или смена сцены.
  dnd::GameServer reopened(server.Snapshot(), 2, 4);
  Expect(FogExploredAt(reopened.FogState("alice"), 1, 0),
         "a saved scene restores the explored cells");
  Expect(FogVisibleAt(reopened.FogState("alice"), 0, 0),
         "current vision is recomputed after loading");
  Expect(reopened.ClientSnapshot("alice").fog.empty(),
         "the client snapshot carries no fog records");

  // Карта другой формы: исследованное некуда переносить.
  const dnd::GameSnapshot other{
      .map = dnd::GridMap(6, 6),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(5, 5),
              },
          },
      .next_token_id = 2,
  };
  reopened.Reset(other);
  Expect(!FogExploredAt(reopened.FogState("alice"), 1, 0),
         "a map of another size starts with clean fog");
  Expect(FogExploredAt(reopened.FogState("alice"), 5, 5),
         "the new map still remembers its first sight");
}

auto TestSeparateVisibility() -> void {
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
                  .name = "scout",
                  .owner = "bob",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(10, 0),
              },
              dnd::Token{
                  .id = 3,
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(15, 0),
              },
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 3, 3);

  const auto snapshot_has = [&server](std::string_view actor,
                                      dnd::TokenId id) -> bool {
    const dnd::GameSnapshot view = server.ClientSnapshot(actor);
    return std::ranges::any_of(
        view.tokens,
        [id](const dnd::Token& token) -> bool { return token.id == id; });
  };
  Expect(snapshot_has("alice", 1) && !snapshot_has("alice", 2),
         "alice sees only her own character");
  Expect(snapshot_has("bob", 2) && !snapshot_has("bob", 1),
         "bob sees only his own character");
  Expect(snapshot_has("carol", 1) && snapshot_has("carol", 2) &&
             !snapshot_has("carol", 3),
         "a player without a character sees the party, not the monsters");

  // Чужой ход не должен утекать: событие видно только владельцу.
  const dnd::CommandOutcome moved = server.HandleCommand(
      dnd::MoveToken{.id = 2, .target = CellAt(11, 0)}, "bob", false);
  Expect(moved.accepted, "bob moves his character");
  for (const dnd::Event& event : moved.events) {
    if (std::holds_alternative<dnd::TokenMoved>(event)) {
      Expect(server.EventVisibleTo(event, "bob"), "bob sees his own move");
      Expect(!server.EventVisibleTo(event, "alice"),
             "alice does not see bob's move");
    }
  }

  // Ручное открытие области DM-ом видят все, даже игрок без персонажа.
  Expect(!server.IsVisibleTo("alice", CellAt(15, 0)),
         "the far corner is hidden before the reveal");
  const dnd::CommandOutcome reveal = server.HandleCommand(
      dnd::RevealArea{.cell = CellAt(15, 0), .radius = 4}, "", true);
  Expect(
      reveal.accepted && reveal.events.size() == 1 &&
          std::holds_alternative<dnd::RevealedUpdated>(reveal.events.front()),
      "the DM reveals an area for the table");
  Expect(server.IsVisibleTo("alice", CellAt(15, 0)) &&
             server.IsVisibleTo("carol", CellAt(15, 0)),
         "revealed cells are visible to every player");
  Expect(snapshot_has("alice", 3), "the goblin appears in the revealed area");
  Expect(FogVisibleAt(server.FogState("carol"), 15, 0),
         "a characterless player receives the reveal in the party fog");
  Expect(
      !server
           .HandleCommand(dnd::RevealArea{.cell = CellAt(15, 0), .radius = 4},
                          "alice", false)
           .accepted,
      "only the DM reveals areas");

  // Смена владельца переносит обзор: старый владелец больше не видит токен.
  Expect(server
             .HandleCommand(dnd::SetTokenOwner{.id = 1, .owner = "carol"}, "",
                            true)
             .accepted,
         "the DM reassigns a character");
  Expect(server.IsVisibleTo("carol", CellAt(0, 0)),
         "the new owner gains vision from the character");
  // Без персонажа alice снова смотрит обзором партии: свой туман больше не
  // закрывает чужие области.
  Expect(FogVisibleAt(server.FogState("alice"), 10, 0),
         "the old owner falls back to the party view");

  const dnd::CommandOutcome hidden = server.HandleCommand(
      dnd::HideArea{.cell = CellAt(18, 0), .radius = 1}, "", true);
  Expect(
      hidden.accepted && hidden.events.size() == 1 &&
          std::holds_alternative<dnd::RevealedUpdated>(hidden.events.front()),
      "the DM hides a part of the revealed area");
  Expect(server.IsVisibleTo("alice", CellAt(15, 0)),
         "revealed cells outside the hidden area stay visible");
  Expect(!server.IsVisibleTo("alice", CellAt(18, 0)),
         "a targeted hide closes only its own circle");
  Expect(!server
              .HandleCommand(dnd::HideArea{.cell = CellAt(18, 0), .radius = 1},
                             "alice", false)
              .accepted,
         "only the DM hides areas");

  const dnd::CommandOutcome cleared =
      server.HandleCommand(dnd::ClearRevealed{}, "", true);
  Expect(cleared.accepted && !server.IsVisibleTo("alice", CellAt(15, 0)),
         "clearing reveals hides the area again");
  Expect(FogExploredAt(server.FogState("alice"), 15, 0),
         "cells seen through a reveal stay explored");
  Expect(!snapshot_has("alice", 3), "the goblin is hidden again");
}

auto TestStaleFogRecord() -> void {
  const dnd::GridMap map(20, 1);
  dnd::GameSnapshot snapshot{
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
                  .name = "scout",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(10, 0),
              },
          },
      .next_token_id = 3,
  };
  // След прошлой партии: у bob есть запись тумана, но персонажа нет.
  snapshot.fog.push_back(dnd::FogRecord{
      .owner = "bob",
      .explored = std::vector<std::uint8_t>(20, 0),
  });
  dnd::GameServer server(snapshot, 3, 7);

  Expect(FogVisibleAt(server.FogState("bob"), 0, 0),
         "a stale fog record does not hide the party view");
  Expect(FogVisibleAt(server.FogState("bob"), 10, 0),
         "a characterless player sees every party character");
  Expect(server.IsVisibleTo("bob", CellAt(10, 0)),
         "the characterless player receives party tokens");

  Expect(
      server
          .HandleCommand(dnd::SetTokenOwner{.id = 2, .owner = "bob"}, "", true)
          .accepted,
      "the DM assigns the character to bob");
  Expect(FogVisibleAt(server.FogState("bob"), 10, 0),
         "the assigned character gives bob his own vision");
  Expect(!FogVisibleAt(server.FogState("bob"), 0, 0),
         "bob no longer sees through alice's character");
  Expect(!FogVisibleAt(server.FogState("alice"), 10, 0),
         "alice keeps only her own vision");
}

auto TestIncrementalView() -> void {
  const dnd::GridMap map(20, 5);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 2),
              },
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(19, 4),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 3, 5);
  dnd::ClientView view;
  view.Reset(server.ClientSnapshot("alice"), server.FogState("alice"));
  // Так хост отмечает только что отправленный Welcome.
  server.MarkViewSent("alice");

  const auto apply_delta =
      [&server, &view](std::string_view actor) -> std::vector<dnd::Event> {
    std::vector<dnd::Event> events = server.TakeViewDelta(actor);
    for (const dnd::Event& event : events) {
      view.Apply(event);
    }
    return events;
  };
  const auto same_fog = [](const dnd::FogSnapshot& left,
                           const dnd::FogSnapshot& right) -> bool {
    return left.width == right.width && left.height == right.height &&
           left.visible == right.visible && left.explored == right.explored &&
           left.light == right.light;
  };

  // Мир не менялся: дельта пустая, полный снимок зря не ходит.
  Expect(apply_delta("alice").empty(), "a quiet world sends no view delta");

  // Монстр входит в поле зрения — приходит только его токен.
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 2, .target = CellAt(2, 2)}, "",
                            true)
             .accepted,
         "the DM moves the goblin into sight");
  const std::vector<dnd::Event> appeared = apply_delta("alice");
  Expect(appeared.size() == 1 &&
             std::holds_alternative<dnd::TokenAdded>(appeared.front()) &&
             std::get<dnd::TokenAdded>(appeared.front()).token.id == 2,
         "a token entering sight arrives as TokenAdded");
  Expect(!std::ranges::any_of(appeared,
                              [](const dnd::Event& event) -> bool {
                                return std::holds_alternative<dnd::ViewUpdated>(
                                    event);
                              }),
         "the delta never carries the full world");
  Expect(view.Tokens().size() == 2 && view.Fog().IsVisible(CellAt(2, 2)),
         "the client shows the token and its cell");

  // Уход из поля зрения — только удаление, туман не менялся.
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 2, .target = CellAt(19, 4)},
                            "", true)
             .accepted,
         "the DM moves the goblin away");
  const std::vector<dnd::Event> left = apply_delta("alice");
  Expect(left.size() == 1 &&
             std::holds_alternative<dnd::TokenRemoved>(left.front()) &&
             std::get<dnd::TokenRemoved>(left.front()).id == 2,
         "a hidden token leaves as TokenRemoved");
  Expect(view.Tokens().size() == 1, "the client hides the token again");

  // Ход персонажа: приходят только клетки, где туман реально изменился.
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 2)}, "",
                            true)
             .accepted,
         "the character steps aside");
  const std::vector<dnd::Event> walked = apply_delta("alice");
  std::size_t changed_cells = 0;
  for (const dnd::Event& event : walked) {
    if (const auto* fog = std::get_if<dnd::FogChanged>(&event);
        fog != nullptr) {
      changed_cells += fog->cells.size();
    }
  }
  Expect(changed_cells > 0, "movement delivers changed fog cells");
  // Карта 20x5 — сто клеток; сдвиг на одну клетку трогает её край.
  Expect(changed_cells < 20, "only the edge of the fog is resent");
  Expect(same_fog(view.Fog().Snapshot(), server.FogState("alice")),
         "the client fog matches the server after the delta");

  // Ручное открытие DM-а тоже приходит дельтой: туман плюс токен в нём.
  Expect(server
             .HandleCommand(dnd::RevealArea{.cell = CellAt(19, 4), .radius = 1},
                            "", true)
             .accepted,
         "the DM reveals the far corner");
  const std::vector<dnd::Event> revealed = apply_delta("alice");
  Expect(std::ranges::any_of(revealed,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::TokenAdded>(
                                   event);
                             }),
         "the revealed token is sent as TokenAdded");
  Expect(std::ranges::any_of(revealed,
                             [](const dnd::Event& event) -> bool {
                               return std::holds_alternative<dnd::FogChanged>(
                                   event);
                             }),
         "the reveal is sent as fog cells");
  Expect(view.Tokens().size() == 2 && view.Fog().IsVisible(CellAt(19, 4)),
         "the client sees the revealed corner");
  Expect(same_fog(view.Fog().Snapshot(), server.FogState("alice")),
         "the reveal keeps both fog copies in sync");

  // Снятие открытий: токен снова скрыт, клетка остаётся разведанной.
  Expect(server.HandleCommand(dnd::ClearRevealed{}, "", true).accepted,
         "the DM clears the reveals");
  apply_delta("alice");
  Expect(view.Tokens().size() == 1, "the token is hidden again");
  Expect(!view.Fog().IsVisible(CellAt(19, 4)) &&
             view.Fog().IsExplored(CellAt(19, 4)),
         "a cell seen through a reveal stays explored on the client");
  Expect(same_fog(view.Fog().Snapshot(), server.FogState("alice")),
         "the cleared reveal keeps both fog copies in sync");

  // Слепок после полной пересылки: следующая дельта снова пустая.
  server.MarkViewSent("alice");
  Expect(apply_delta("alice").empty(),
         "marking the full view resets the delta");
}

auto TestRevealedAreas() -> void {
  dnd::GameState state{dnd::GridMap(10, 10)};
  Expect(state.RevealArea(CellAt(2, 2), 1), "an area reveal changes the list");
  Expect(state.IsRevealed(CellAt(2, 2)) && state.IsRevealed(CellAt(1, 2)) &&
             state.IsRevealed(CellAt(3, 2)),
         "the whole circle becomes revealed");
  Expect(!state.RevealArea(CellAt(2, 2), 1),
         "revealing the same circle twice changes nothing");

  Expect(state.RevealArea(CellAt(7, 7), 1) && state.IsRevealed(CellAt(7, 7)),
         "a second area joins the list");
  Expect(state.HideArea(CellAt(2, 2), 1),
         "a targeted hide removes its own circle");
  Expect(!state.IsRevealed(CellAt(2, 2)) && !state.IsRevealed(CellAt(3, 2)),
         "hidden cells leave the list");
  Expect(state.IsRevealed(CellAt(7, 7)),
         "revealed cells outside the hidden circle survive");
  Expect(!state.HideArea(CellAt(2, 2), 1),
         "hiding already hidden cells changes nothing");

  const std::vector<dnd::Cell>& revealed = state.Revealed();
  const bool sorted = std::ranges::is_sorted(
      revealed, [](dnd::Cell left, dnd::Cell right) -> bool {
        return left.y != right.y ? left.y < right.y : left.x < right.x;
      });
  Expect(sorted && std::ranges::adjacent_find(revealed) == revealed.end(),
         "revealed cells stay sorted and unique");

  Expect(state.ClearRevealed() && state.Revealed().empty(),
         "clearing removes every revealed cell");
  Expect(!state.ClearRevealed(), "clearing an empty list changes nothing");
}

auto TestFogMovement() -> void {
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
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 3, 9);

  const auto move = [&server](dnd::Cell target,
                              bool dm = false) -> dnd::CommandOutcome {
    return server.HandleCommand(dnd::MoveToken{.id = 1, .target = target},
                                dm ? "" : "alice", dm);
  };

  const dnd::CommandOutcome blind = move(CellAt(8, 0));
  Expect(!blind.accepted && blind.reject_reason == "клетка не разведана",
         "a player cannot move into an unexplored cell");
  Expect(move(CellAt(3, 0)).accepted, "moving into explored cells is allowed");
  Expect(move(CellAt(0, 0)).accepted, "the character can walk back");
  Expect(move(CellAt(6, 0)).accepted,
         "a previously explored but hidden cell is a valid target");
  const dnd::CommandOutcome far = move(CellAt(15, 0));
  Expect(!far.accepted && far.reject_reason == "клетка не разведана",
         "the far unexplored cell stays blocked");
  Expect(move(CellAt(15, 0), true).accepted, "the DM may move a token blindly");
  const dnd::CommandOutcome gap = move(CellAt(10, 0));
  Expect(!gap.accepted && gap.reject_reason == "клетка не разведана",
         "cells never seen stay closed even after the character moved away");
}

}  // namespace

auto RunVisionTests() -> void {
  TestFogLineOfSight();
  TestFogDiagonalSeal();
  TestFogExploredMemory();
  TestLightField();
  TestDarkvisionAndSmoke();
  TestTokenLight();
  TestBlindedCharacterKeepsOwnFog();
  TestServerVisibility();
  TestDynamicFogObservers();
  TestFogSurvivesReset();
  TestSeparateVisibility();
  TestStaleFogRecord();
  TestIncrementalView();
  TestRevealedAreas();
  TestFogMovement();
}
