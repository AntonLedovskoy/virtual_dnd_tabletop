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
auto TestGridMap() -> void {
  dnd::GridMap map(4, 3);
  Expect(map.Contains(CellAt(0, 0)), "map contains origin");
  Expect(map.Contains(CellAt(3, 2)), "map contains last cell");
  Expect(!map.Contains(CellAt(4, 0)), "map rejects x overflow");
  Expect(!map.Contains(CellAt(-1, 0)), "map rejects negative x");
  Expect(!map.IsBlocked(CellAt(1, 1)), "cell starts free");
  map.SetBlocked(CellAt(1, 1), true);
  Expect(map.IsBlocked(CellAt(1, 1)), "cell becomes blocked");
  Expect(!map.IsBlocked(CellAt(9, 9)), "outside cell is not blocked");

  dnd::GridMap reachable_map(5, 5);
  reachable_map.SetBlocked(CellAt(2, 2), true);
  const auto reachable = dnd::ReachableCells(reachable_map, CellAt(0, 0), 2);
  Expect(HasCell(reachable, CellAt(0, 0)), "movement range includes origin");
  Expect(HasCell(reachable, CellAt(2, 0)),
         "movement range includes open cells");
  Expect(HasCell(reachable, CellAt(1, 1)),
         "movement range includes diagonals at one cell each");
  Expect(!HasCell(reachable, CellAt(2, 2)), "movement range excludes walls");
  Expect(!HasCell(reachable, CellAt(3, 3)), "movement range respects budget");

  dnd::GridMap corner_map(3, 3);
  corner_map.SetBlocked(CellAt(1, 0), true);
  corner_map.SetBlocked(CellAt(0, 1), true);
  const auto corner_range = dnd::ReachableCells(corner_map, CellAt(0, 0), 2);
  Expect(!HasCell(corner_range, CellAt(1, 1)),
         "movement range does not cut through a sealed corner");

  const auto straight =
      dnd::PathCostCells(reachable_map, CellAt(0, 0), CellAt(2, 0));
  Expect(straight.has_value() && straight->cost == 2,
         "path cost counts straight steps");
  const auto stay =
      dnd::PathCostCells(reachable_map, CellAt(0, 0), CellAt(0, 0));
  Expect(stay.has_value() && stay->cost == 0,
         "path cost to the same cell is zero");
  Expect(!dnd::PathCostCells(reachable_map, CellAt(0, 0), CellAt(2, 2)),
         "path cost skips walls");
  Expect(!dnd::PathCostCells(corner_map, CellAt(0, 0), CellAt(1, 1)),
         "path cost does not cut through a sealed corner");

  const dnd::GridMap open(6, 6);
  const auto two_diagonals =
      dnd::PathCostCells(open, CellAt(0, 0), CellAt(2, 2));
  Expect(two_diagonals.has_value() && two_diagonals->cost == 2,
         "each diagonal costs one cell (SRD 5.2.1)");
  const auto three_diagonals =
      dnd::PathCostCells(open, CellAt(0, 0), CellAt(3, 3));
  Expect(three_diagonals.has_value() && three_diagonals->cost == 3,
         "three diagonals cost three cells");

  const std::array<dnd::Cell, 2> blocked{CellAt(1, 0), CellAt(1, 1)};
  const auto detour =
      dnd::PathCostCells(open, CellAt(0, 0), CellAt(2, 0), blocked);
  Expect(detour.has_value() && detour->cost > 2,
         "occupied cells force a detour");
  const auto occupied_target =
      dnd::PathCostCells(open, CellAt(0, 0), CellAt(1, 0), blocked);
  Expect(!occupied_target.has_value(), "an occupied target is unreachable");

  dnd::GridMap terrain_map(4, 4);
  terrain_map.SetTerrain(CellAt(1, 0), dnd::Terrain::kTree);
  terrain_map.SetTerrain(CellAt(2, 0), dnd::Terrain::kWater);
  terrain_map.SetTerrain(CellAt(0, 2), dnd::Terrain::kPit);
  terrain_map.SetTerrain(CellAt(1, 2), dnd::Terrain::kLava);
  Expect(terrain_map.TerrainAt(CellAt(1, 0)) == dnd::Terrain::kTree,
         "terrain is stored per cell");
  Expect(!terrain_map.IsBlocked(CellAt(1, 0)) &&
             terrain_map.IsDifficultTerrain(CellAt(1, 0)),
         "a tree is passable difficult terrain");
  for (const dnd::Cell cell : {CellAt(2, 0), CellAt(1, 2)}) {
    Expect(!terrain_map.IsBlocked(cell),
           "water and lava are passable by the 2024 rules");
    Expect(!terrain_map.BlocksSight(cell),
           "water, pits and lava do not block sight");
  }
  Expect(terrain_map.IsBlocked(CellAt(0, 2)), "a pit blocks movement");
  Expect(!terrain_map.BlocksSight(CellAt(1, 0)),
         "a tree does not block sight completely");
  const auto tree_path =
      dnd::PathCostCells(terrain_map, CellAt(0, 0), CellAt(1, 0));
  Expect(tree_path.has_value() && tree_path->cost == 2,
         "entering a tree costs double movement");
  const auto water_path =
      dnd::PathCostCells(terrain_map, CellAt(1, 0), CellAt(2, 0));
  Expect(water_path.has_value() && water_path->cost == 2,
         "deep water costs double movement");
  Expect(
      !dnd::PathCostCells(terrain_map, CellAt(0, 0), CellAt(0, 2)).has_value(),
      "the pit cell itself is unreachable");

  dnd::GridMap pit_map(3, 1);
  pit_map.SetTerrain(CellAt(1, 0), dnd::Terrain::kPit);
  const auto pit_reach = dnd::ReachableCells(pit_map, CellAt(0, 0), 4);
  Expect(!HasCell(pit_reach, CellAt(1, 0)), "movement range excludes a pit");
  Expect(!HasCell(pit_reach, CellAt(2, 0)),
         "a pit cuts the map without a detour");
}


auto TestCellPropsMovement() -> void {
  // Свойства клетки поверх рельефа: трудная местность не складывается,
  // дорога её отменяет, вода и лазание стоят как в правилах 2024.
  dnd::GridMap map(4, 1);
  map.SetTerrain(CellAt(1, 0), dnd::Terrain::kSwamp);
  Expect(map.MovementCost(CellAt(1, 0), dnd::MovementProfile{}) == 2,
         "swamp is difficult terrain");
  dnd::CellProps swamp = map.PropsAt(CellAt(1, 0));
  swamp.water = dnd::WaterDepth::kShallow;
  map.SetProps(CellAt(1, 0), swamp);
  Expect(map.MovementCost(CellAt(1, 0), dnd::MovementProfile{}) == 2,
         "difficult terrain does not stack with shallow water");
  swamp.flags |= dnd::kCellRoad;
  map.SetProps(CellAt(1, 0), swamp);
  Expect(map.MovementCost(CellAt(1, 0), dnd::MovementProfile{}) == 1,
         "a road cancels difficult terrain");

  dnd::GridMap stairs(3, 3);
  dnd::CellProps climb = stairs.PropsAt(CellAt(1, 0));
  climb.flags |= dnd::kCellClimbable;
  stairs.SetProps(CellAt(1, 0), climb);
  Expect(stairs.MovementCost(CellAt(1, 0), dnd::MovementProfile{}) == 2,
         "climbing without a climb speed costs double");
  Expect(stairs.MovementCost(CellAt(1, 0),
                             dnd::MovementProfile{.climb_speed = 4}) == 1,
         "a climb speed makes the wall cost normal movement");
  stairs.SetTerrain(CellAt(1, 0), dnd::Terrain::kSwamp);
  dnd::CellProps steep = stairs.PropsAt(CellAt(1, 0));
  steep.flags |= dnd::kCellClimbable;
  stairs.SetProps(CellAt(1, 0), steep);
  Expect(stairs.MovementCost(CellAt(1, 0), dnd::MovementProfile{}) == 3,
         "climbing in difficult terrain costs three cells");
  Expect(stairs.MovementCost(CellAt(1, 0),
                             dnd::MovementProfile{.climb_speed = 4}) == 2,
         "a climb speed leaves only the difficult terrain surcharge");

  dnd::GridMap pool(3, 3);
  pool.SetTerrain(CellAt(1, 1), dnd::Terrain::kWater);
  Expect(pool.MovementCost(CellAt(1, 1), dnd::MovementProfile{}) == 2,
         "deep water costs double without a swim speed");
  Expect(pool.MovementCost(CellAt(1, 1),
                           dnd::MovementProfile{.swim_speed = 4}) == 1,
         "a swim speed makes deep water cost normal movement");
  dnd::GridMap deep_marsh(2, 2);
  deep_marsh.SetTerrain(CellAt(1, 1), dnd::Terrain::kSwamp);
  dnd::CellProps deep = deep_marsh.PropsAt(CellAt(1, 1));
  deep.water = dnd::WaterDepth::kDeep;
  deep_marsh.SetProps(CellAt(1, 1), deep);
  Expect(deep_marsh.MovementCost(CellAt(1, 1), dnd::MovementProfile{}) == 3,
         "swimming in difficult terrain costs three cells");
  Expect(deep_marsh.MovementCost(CellAt(1, 1),
                                 dnd::MovementProfile{.swim_speed = 4}) == 2,
         "a swim speed leaves only the difficult terrain surcharge");
  dnd::GridMap marsh(2, 2);
  marsh.SetTerrain(CellAt(1, 1), dnd::Terrain::kSwamp);
  const auto first_diagonal =
      dnd::PathCostCells(marsh, CellAt(0, 0), CellAt(1, 1));
  Expect(first_diagonal.has_value() && first_diagonal->cost == 2,
         "difficult terrain doubles the first diagonal");
}


auto TestWalkThroughIncapacitated() -> void {
  // 2024: сквозь недееспособного врага пройти можно, сквозь живого — нет.
  const dnd::GridMap map(4, 1);
  const std::string dm = std::string(dnd::kDmOwner);
  dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = dm,
                         .hp = 10,
                         .max_hp = 10,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
              dnd::Token{.id = 2,
                         .name = "downed",
                         .owner = dm,
                         .hp = 0,
                         .max_hp = 10,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(1, 0)},
          },
      .next_token_id = 3,
  };
  Expect(dnd::BlockingCells(snapshot.tokens, 1).empty(),
         "an incapacitated monster does not block the path");

  dnd::GameServer server(snapshot, 6, 5);
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 0)}, "",
                            true)
             .accepted,
         "a player walks through a downed monster");

  snapshot.tokens[1].hp = 5;
  dnd::GameServer living(snapshot, 6, 5);
  Expect(!living
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 0)},
                             "", true)
              .accepted,
         "a living monster still blocks the path");
}


auto TestCover() -> void {
  dnd::GridMap map(6, 1);
  dnd::CellProps middle = map.PropsAt(CellAt(2, 0));
  dnd::SetCoverOnSide(middle.cover_sides, 3, dnd::CoverLevel::kHalf);
  map.SetProps(CellAt(2, 0), middle);
  Expect(dnd::CoverOnSide(middle.cover_sides, 3) == dnd::CoverLevel::kHalf,
         "cover is stored on the west side");
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0)) ==
             dnd::CoverLevel::kHalf,
         "half cover on the line of sight is found");
  Expect(dnd::CoverBonus(dnd::CoverLevel::kHalf) == 2 &&
             dnd::CoverBonus(dnd::CoverLevel::kThreeQuarters) == 5,
         "half cover gives +2 and three quarters +5 to AC");
  dnd::SetCoverOnSide(middle.cover_sides, 3, dnd::CoverLevel::kThreeQuarters);
  map.SetProps(CellAt(2, 0), middle);
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0)) ==
             dnd::CoverLevel::kThreeQuarters,
         "three quarters cover upgrades the line of sight");
  // Укрытие на стороне цели, обращённой к атакующему.
  dnd::CellProps target = map.PropsAt(CellAt(5, 0));
  dnd::SetCoverOnSide(target.cover_sides, 3, dnd::CoverLevel::kFull);
  map.SetProps(CellAt(5, 0), target);
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0)) ==
             dnd::CoverLevel::kFull,
         "cover on the target's facing side counts");
  map.SetBlocked(CellAt(3, 0), true);
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0)) ==
             dnd::CoverLevel::kFull,
         "a wall between attacker and target is full cover");
}


auto TestCreatureCover() -> void {
  // 2024: существо на линии даёт половину укрытия, стена — полное.
  const dnd::GridMap map(6, 1);
  const std::vector<dnd::Cell> creature = {CellAt(2, 0)};
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0), creature) ==
             dnd::CoverLevel::kHalf,
         "a creature on the line gives half cover");
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0)) ==
             dnd::CoverLevel::kNone,
         "without creatures the line has no cover");
  const std::vector<dnd::Cell> behind = {CellAt(5, 0)};
  Expect(dnd::CoverBetween(map, CellAt(0, 0), CellAt(5, 0), behind) ==
             dnd::CoverLevel::kNone,
         "a creature in the target cell gives no cover");
}


auto TestHazardsAndCurrent() -> void {
  dnd::GridMap map(4, 1);
  map.SetTerrain(CellAt(1, 0), dnd::Terrain::kLava);
  std::vector<dnd::HazardProfile> hazards = dnd::DefaultHazards();
  hazards.push_back(dnd::HazardProfile{
      .damage = "1d6",
      .type = dnd::DamageType::kSlashing,
      .triggers = dnd::kHazardEnter,
      .save_dc = 10,
      .half_on_success = true,
  });
  map.SetHazards(std::move(hazards));
  dnd::CellProps spiked = map.PropsAt(CellAt(2, 0));
  spiked.hazard = 5;
  map.SetProps(CellAt(2, 0), spiked);

  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .save_bonus = 100,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 77);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the encounter starts");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                            "dm", true)
             .accepted,
         "the hero steps into lava");
  Expect(TokenOf(server.State(), 1).hp < 1000,
         "lava damages on the first entry");
  const int after_lava = TokenOf(server.State(), 1).hp;
  Expect(!TokenOf(server.State(), 1).hazards_done.empty(),
         "the hazard stays marked for this turn");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(0, 0)},
                            "dm", true)
             .accepted,
         "the hero leaves the lava");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                            "dm", true)
             .accepted,
         "the hero returns within the same turn");
  Expect(TokenOf(server.State(), 1).hp == after_lava,
         "re-entering the same hazard in one turn does not repeat damage");
  // Спасбросок делит урон пополам: с бонусом 100 успех гарантирован.
  const int before_spikes = TokenOf(server.State(), 1).hp;
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 0)},
                            "dm", true)
             .accepted,
         "the hero steps on spikes");
  const int spike_damage = before_spikes - TokenOf(server.State(), 1).hp;
  Expect(spike_damage >= 0 && spike_damage <= 3,
         "a successful save halves the hazard damage");
  // Новый ход снова срабатывает лавой и снимает метки прошлого хода.
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                            "dm", true)
             .accepted,
         "the hero stands in the lava again");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the next turn starts");
  Expect(TokenOf(server.State(), 1).hp < after_lava,
         "turn start repeats the hazard after its mark is cleared");
}


auto TestCurrentShift() -> void {
  dnd::GridMap map(3, 1);
  dnd::CellProps flow = map.PropsAt(CellAt(1, 0));
  flow.current_dir = 1;  // восток
  flow.current_strength = 1;
  map.SetProps(CellAt(1, 0), flow);
  map.SetBlocked(CellAt(2, 0), true);
  Expect(dnd::CurrentShiftCells(1) == 1 && dnd::CurrentDc(1) == 15,
         "current strength sets the shift and the DC");

  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "swimmer",
                         .owner = "dm",
                         .hp = 100,
                         .max_hp = 100,
                         .save_bonus = -100,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 5, 31);
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                            "dm", true)
             .accepted,
         "the swimmer enters the current");
  Expect(TokenOf(server.State(), 1).cell == CellAt(1, 0),
         "a blocked current presses the token against the obstacle");

  dnd::GridMap open(3, 1);
  open.SetProps(CellAt(1, 0), flow);
  const dnd::GameSnapshot pushed{
      .map = open,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "swimmer",
                         .owner = "dm",
                         .hp = 100,
                         .max_hp = 100,
                         .save_bonus = -100,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
          },
      .next_token_id = 2,
  };
  dnd::GameServer pushed_server(pushed, 5, 31);
  Expect(pushed_server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                            "dm", true)
             .accepted,
         "the swimmer enters the open current");
  Expect(TokenOf(pushed_server.State(), 1).cell == CellAt(2, 0),
         "a failed check pushes the token along the current");
}


auto TestMoveRules() -> void {
  dnd::GridMap map(5, 5);
  map.SetBlocked(CellAt(2, 2), true);
  dnd::GameState state(map);
  const dnd::TokenId id = state.AddToken("hero", CellAt(0, 0));

  Expect(state.Tokens().front().cell == CellAt(0, 0), "token starts placed");
  Expect(!state.ApplyCommand(dnd::MoveToken{.id = id, .target = CellAt(2, 2)})
              .has_value(),
         "move into wall is rejected");
  Expect(!state.ApplyCommand(dnd::MoveToken{.id = id, .target = CellAt(7, 7)})
              .has_value(),
         "move outside map is rejected");
  Expect(!state.ApplyCommand(dnd::MoveToken{.id = 999, .target = CellAt(1, 1)})
              .has_value(),
         "move of unknown token is rejected");

  const auto moved =
      state.ApplyCommand(dnd::MoveToken{.id = id, .target = CellAt(1, 1)});
  Expect(moved.has_value(), "valid move produces an event");
  if (moved.has_value()) {
    state.ApplyEvent(*moved);
  }
  Expect(state.Tokens().front().cell == CellAt(1, 1), "event moves the token");
}

}  // namespace

auto RunGridTests() -> void {
  TestGridMap();
  TestCellPropsMovement();
  TestWalkThroughIncapacitated();
  TestCover();
  TestCreatureCover();
  TestHazardsAndCurrent();
  TestCurrentShift();
  TestMoveRules();
}
