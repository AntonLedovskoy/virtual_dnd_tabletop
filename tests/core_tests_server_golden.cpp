#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "core/cell.h"
#include "core/command.h"
#include "core/event.h"
#include "core/game_server.h"
#include "core/game_state.h"
#include "core/grid_map.h"
#include "core/serialization.h"
#include "core/sha256.h"
#include "core/snapshot.h"
#include "core/token.h"
#include "test_support.h"

namespace {

constexpr std::string_view kExpectedGoldenMove =
    "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
constexpr std::string_view kExpectedGoldenAddToken =
    "5b48b8a55ce99be9f01ffd7568a9d407fb087772fbda02b872e56beb0614def1";
constexpr std::string_view kExpectedGoldenSetHp =
    "72b413f3b43b2450c08fb67587a74534549708169cd280948dd67e4378d46072";
constexpr std::string_view kExpectedGoldenSnapshot =
    "196cd9b96f74347fc66754f3a29fb1e8813d9892e9de118815ebd7f92cc2f62e";

auto GoldenDigest(const std::vector<std::uint8_t>& bytes) -> std::string {
  return HexDigest(dnd::Sha256(std::span<const std::uint8_t>(bytes)));
}

auto GoldenCheck(std::string_view name, const std::vector<std::uint8_t>& bytes,
                 std::string_view expected) -> void {
  const std::string actual = GoldenDigest(bytes);
  if (expected.empty() || actual != expected) {
    if (expected.empty()) {
      std::fprintf(stderr, "GOLDEN-SET golden_%s=%s\n",
                   std::string(name).c_str(), actual.c_str());
    } else {
      std::fprintf(stderr, "GOLDEN-MISMATCH golden_%s expected=%s actual=%s\n",
                   std::string(name).c_str(), std::string(expected).c_str(),
                   actual.c_str());
      ++g_failures;
    }
  }
}

auto GoldenEvents(dnd::GameServer& server, const dnd::Command& command,
                  const std::string& actor, bool can_control_all)
    -> std::vector<std::uint8_t> {
  const dnd::CommandOutcome outcome =
      server.HandleCommand(command, actor, can_control_all);
  std::vector<std::uint8_t> bytes;
  for (const dnd::Event& event : outcome.events) {
    const std::vector<std::uint8_t> encoded = dnd::EncodeEvent(event);
    bytes.insert(bytes.end(), encoded.begin(), encoded.end());
  }
  return bytes;
}

auto MakeServer() -> dnd::GameServer {
  dnd::GridMap map(6, 4);
  map.SetBlocked(CellAt(2, 2), true);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .hp = 7,
                  .max_hp = 12,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  return {snapshot, 6, 42};
}

auto TestGameServerGoldenSha() -> void {
  dnd::GameServer server = MakeServer();
  GoldenCheck("move",
              GoldenEvents(server,
                           dnd::Command{dnd::MoveToken{
                               .id = 1,
                               .target = CellAt(2, 1),
                               .crawl = false,
                               .jump = false,
                           }},
                           "alice", false),
              kExpectedGoldenMove);

  dnd::GameServer add_server = MakeServer();
  GoldenCheck("add_token",
              GoldenEvents(add_server,
                           dnd::Command{dnd::AddToken{
                               .name = "bob",
                               .cell = CellAt(3, 1),
                               .kind = dnd::TokenKind::kPlayer,
                               .max_hp = 8,
                           }},
                           "alice", true),
              kExpectedGoldenAddToken);

  dnd::GameServer hp_server = MakeServer();
  GoldenCheck(
      "set_hp",
      GoldenEvents(hp_server, dnd::Command{dnd::SetTokenHp{.id = 1, .hp = 9}},
                   "alice", false),
      kExpectedGoldenSetHp);

  dnd::GameServer snap_server = MakeServer();
  const dnd::CommandOutcome outcome = snap_server.HandleCommand(
      dnd::Command{dnd::SetTokenHp{.id = 1, .hp = 9}}, "alice", false);
  (void)outcome;
  GoldenCheck("snapshot", dnd::EncodeSnapshot(snap_server.Snapshot()),
              kExpectedGoldenSnapshot);
}

}  // namespace

auto RunGameServerGoldenTests() -> void { TestGameServerGoldenSha(); }