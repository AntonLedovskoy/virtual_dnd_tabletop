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
auto TestAoe() -> void {
  const dnd::GridMap map(10, 10);

  const dnd::AoeTemplate circle{
      .shape = dnd::AoeShape::kCircle,
      .origin = CellAt(4, 4),
      .direction = 0,
      .radius = 2,
      .width = 1,
  };
  const std::vector<dnd::Cell> circle_cells = dnd::AoeCells(map, circle);
  Expect(circle_cells.size() == 13, "circle covers thirteen cells");
  Expect(HasCell(circle_cells, CellAt(4, 4)) &&
             HasCell(circle_cells, CellAt(6, 4)) &&
             HasCell(circle_cells, CellAt(4, 2)),
         "circle reaches its radius");
  Expect(!HasCell(circle_cells, CellAt(7, 4)),
         "circle stops outside the radius");

  dnd::AoeTemplate cone = circle;
  cone.shape = dnd::AoeShape::kCone;
  const std::vector<dnd::Cell> cone_cells = dnd::AoeCells(map, cone);
  Expect(!HasCell(cone_cells, CellAt(4, 4)),
         "cone starts in front of the origin");
  Expect(HasCell(cone_cells, CellAt(5, 4)) &&
             HasCell(cone_cells, CellAt(6, 5)) &&
             HasCell(cone_cells, CellAt(6, 3)),
         "cone widens along its direction");
  Expect(!HasCell(cone_cells, CellAt(3, 4)),
         "cone does not spread behind the origin");

  dnd::AoeTemplate line = circle;
  line.shape = dnd::AoeShape::kLine;
  line.width = 1;
  const std::vector<dnd::Cell> line_cells = dnd::AoeCells(map, line);
  Expect(line_cells.size() == 3 && HasCell(line_cells, CellAt(4, 4)) &&
             HasCell(line_cells, CellAt(6, 4)) &&
             !HasCell(line_cells, CellAt(5, 5)),
         "narrow line follows one row");
  line.width = 3;
  const std::vector<dnd::Cell> wide_line = dnd::AoeCells(map, line);
  Expect(wide_line.size() == 9 && HasCell(wide_line, CellAt(5, 3)) &&
             HasCell(wide_line, CellAt(5, 5)),
         "wide line covers three rows");

  line.radius = 1;
  line.width = 7;
  const std::vector<dnd::Cell> short_wide_line = dnd::AoeCells(map, line);
  Expect(short_wide_line.size() == 14 &&
             HasCell(short_wide_line, CellAt(4, 1)) &&
             HasCell(short_wide_line, CellAt(5, 7)),
         "wide line is not clipped by a short radius");

  Expect(dnd::RotateAoe(circle, -1).direction == 7, "rotation wraps backwards");
  Expect(dnd::RotateAoe(circle, 9).direction == 1, "rotation wraps forwards");
  Expect(dnd::ResizeAoe(circle, 100).radius == dnd::kMaxAoeRadius,
         "radius is clamped at the top");
  Expect(dnd::ResizeAoe(circle, -100).radius == 1,
         "radius is clamped at the bottom");
  Expect(dnd::WidenAoe(circle, 1).width == 3, "line widens by two");
  Expect(dnd::WidenAoe(circle, -1).width == 1,
         "line width never drops below one");
  dnd::AoeTemplate max_width = circle;
  max_width.width = dnd::kMaxAoeWidth;
  Expect(dnd::WidenAoe(max_width, 1).width % 2 == 1 &&
             dnd::WidenAoe(max_width, 1).width <= dnd::kMaxAoeWidth,
         "line width stays odd and in range");
  Expect(dnd::NextAoeShape(dnd::AoeShape::kCircle) == dnd::AoeShape::kCone &&
             dnd::NextAoeShape(dnd::AoeShape::kCone) == dnd::AoeShape::kLine &&
             dnd::NextAoeShape(dnd::AoeShape::kLine) == dnd::AoeShape::kCircle,
         "shape cycles through all kinds");

  dnd::AoeTemplate invalid = circle;
  invalid.width = 2;
  Expect(!dnd::IsValidAoe(invalid) && dnd::AoeCells(map, invalid).empty(),
         "even width is rejected");
  invalid = circle;
  invalid.direction = dnd::kAoeDirections;
  Expect(!dnd::IsValidAoe(invalid), "direction outside the range is rejected");
  invalid = circle;
  invalid.radius = 0;
  Expect(!dnd::IsValidAoe(invalid), "zero radius is rejected");
  invalid = circle;
  invalid.origin = CellAt(20, 20);
  Expect(dnd::AoeCells(map, invalid).empty(),
         "template outside the map has no cells");
  Expect(dnd::AoeCells(map, dnd::AoeTemplate{}).empty(),
         "hidden template has no cells");
}


auto TestAoeCommands() -> void {
  const dnd::GridMap map(10, 10);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens = {dnd::Token{.id = 1,
                            .name = "hero",
                            .owner = "alice",
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 1)}},
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 1);

  const dnd::SetAoe set{.aoe = dnd::AoeTemplate{
                            .shape = dnd::AoeShape::kCircle,
                            .origin = CellAt(3, 3),
                            .direction = 0,
                            .radius = 3,
                            .width = 1,
                        }};
  Expect(!server.HandleCommand(set, "alice", false).accepted,
         "players cannot place a template");

  const dnd::CommandOutcome placed = server.HandleCommand(set, "", true);
  Expect(placed.accepted, "DM places a template");
  Expect(placed.events.size() == 1 &&
             std::holds_alternative<dnd::AoeUpdated>(placed.events.front()),
         "placing broadcasts AoeUpdated");
  if (!placed.events.empty() &&
      std::holds_alternative<dnd::AoeUpdated>(placed.events.front())) {
    const auto& aoe = std::get<dnd::AoeUpdated>(placed.events.front()).aoe;
    Expect(aoe == set.aoe, "event carries the template");
    Expect(server.EventVisibleTo(placed.events.front(), "alice"),
           "templates are visible to players");
  }
  Expect(server.State().Aoe() == set.aoe, "server keeps the template");
  Expect(server.ClientSnapshot("alice").aoe == set.aoe,
         "template is part of the snapshot");

  dnd::ClientView view;
  for (const dnd::Event& event : placed.events) {
    view.Apply(event);
  }
  Expect(view.Aoe() == set.aoe, "client view tracks the template");

  dnd::SetAoe even_width = set;
  even_width.aoe.width = 2;
  Expect(!server.HandleCommand(even_width, "", true).accepted,
         "even line width is rejected by the server");
  dnd::SetAoe outside = set;
  outside.aoe.origin = CellAt(50, 50);
  Expect(!server.HandleCommand(outside, "", true).accepted,
         "template outside the map is rejected by the server");

  const dnd::CommandOutcome cleared =
      server.HandleCommand(dnd::SetAoe{}, "", true);
  Expect(cleared.accepted, "DM clears the template");
  Expect(server.State().Aoe().shape == dnd::AoeShape::kNone,
         "clearing hides the template");
  if (!cleared.events.empty() &&
      std::holds_alternative<dnd::AoeUpdated>(cleared.events.front())) {
    view.Apply(cleared.events.front());
  }
  Expect(view.Aoe().shape == dnd::AoeShape::kNone,
         "client view forgets the template");
}

}  // namespace

auto RunAoeTests() -> void {
  TestAoe();
  TestAoeCommands();
}
