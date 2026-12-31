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
    "580df46065097030feeca77ca483f44bc50bde5d39b68c3fe2d70a1ae70c5d5f";
constexpr std::string_view kExpectedGoldenSetHp =
    "ce3fc694055cb2eebd7dd0f3e9230646031b981b2e280fe9726b369f8bb6326c";
constexpr std::string_view kExpectedGoldenSnapshot =
    "548e7ff805063a253542385a6568e538eb42835dd1bf8b0d44edb96d594c647b";

auto GoldenDigest(const std::vector<std::uint8_t>& bytes) -> std::string {
  return HexDigest(dnd::Sha256(std::span<const std::uint8_t>(bytes)));
}

auto GoldenCheck(std::string_view name, const std::vector<std::uint8_t>& bytes,
                 std::string_view expected) -> void {
  const std::string actual = GoldenDigest(bytes);
  if (expected.empty() || actual != expected) {
    if (expected.empty()) {
      std::fprintf(stderr, "GOLDEN-SET golden_%s=%s\n", name.data(),
                   actual.c_str());
    } else {
      std::fprintf(stderr, "GOLDEN-MISMATCH golden_%s expected=%s actual=%s\n",
                   name.data(), std::string(expected).c_str(), actual.c_str());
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
      .tokens = {dnd::Token{.id = 1,
                            .name = "hero",
                            .owner = "alice",
                            .hp = 7,
                            .max_hp = 12,
                            .cell = CellAt(1, 1)}},
      .next_token_id = 2,
  };
  return dnd::GameServer(snapshot, 6, 42);
}

auto TestGameServerGoldenSha() -> void {
  dnd::GameServer server = MakeServer();
  GoldenCheck(
      "move",
      GoldenEvents(
          server,
          dnd::Command{dnd::MoveToken{
              .id = 1, .target = CellAt(2, 1), .crawl = false, .jump = false}},
          "alice", false),
      kExpectedGoldenMove);

  dnd::GameServer add_server = MakeServer();
  GoldenCheck(
      "add_token",
      GoldenEvents(add_server,
                   dnd::Command{dnd::AddToken{.name = "bob",
                                              .cell = CellAt(3, 1),
                                              .kind = dnd::TokenKind::kPlayer,
                                              .max_hp = 8}},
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