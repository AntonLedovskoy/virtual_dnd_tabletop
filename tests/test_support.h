#pragma once

#include <algorithm>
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

#include "core/cell.h"
#include "core/client_view.h"
#include "core/conditions.h"
#include "core/game_state.h"
#include "core/sha256.h"
#include "core/token.h"
#include "core/visibility.h"
#include "core/x25519.h"

inline int g_failures = 0;

inline auto Expect(bool condition, const char* name) -> void {
  if (!condition) {
    std::fprintf(stderr, "FAILED: %s\n", name);
    ++g_failures;
  }
}

inline auto CellAt(int x, int y) -> dnd::Cell {
  return dnd::Cell{.x = x, .y = y};
}

inline auto HasCell(const std::vector<dnd::Cell>& cells, dnd::Cell cell)
    -> bool {
  return std::ranges::find(cells, cell) != cells.end();
}

// Токен для проверок: отсутствие токена — уже ошибка теста, поэтому вместо
// разыменования optional возвращается пустой токен.
inline auto TokenOf(const dnd::GameState& state, dnd::TokenId id)
    -> dnd::Token {
  const std::optional<dnd::Token> token = state.TokenCopy(id);
  Expect(token.has_value(), "the token exists");
  return token.value_or(dnd::Token{});
}

inline auto FogVisibleAt(const dnd::FogSnapshot& fog, int x, int y) -> bool {
  return fog.visible[static_cast<std::size_t>(y) *
                         static_cast<std::size_t>(fog.width) +
                     static_cast<std::size_t>(x)] != 0;
}

inline auto FogExploredAt(const dnd::FogSnapshot& fog, int x, int y) -> bool {
  return fog.explored[static_cast<std::size_t>(y) *
                          static_cast<std::size_t>(fog.width) +
                      static_cast<std::size_t>(x)] != 0;
}

inline auto ReadContentAsset(std::string_view file = "monsters.dndcontent")
    -> std::string {
  const std::filesystem::path relative =
      std::filesystem::path("assets/content") / file;
  const std::array<std::filesystem::path, 3> paths{
      relative,
      std::filesystem::path("..") / relative,
      std::filesystem::path("../..") / relative,
  };
  for (const std::filesystem::path& path : paths) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
      continue;
    }
    return {std::istreambuf_iterator<char>(stream),
            std::istreambuf_iterator<char>()};
  }
  return {};
}

inline auto MinimalMonsterContent() -> std::string_view {
  return "format = 1\n"
         "[monster x]\n"
         "name = X\n"
         "ac = 10\n"
         "hit_die = d8\n"
         "con = 0\n"
         "hit_dice = 1\n"
         "speed = 9\n"
         "attack = 0\n"
         "damage = 1d6\n";
}

inline auto WriteVersionedFile(const std::filesystem::path& path,
                               std::uint32_t magic, std::uint32_t version,
                               const std::vector<std::uint8_t>& payload)
    -> void {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  const auto write32 = [&out](std::uint32_t value) -> void {
    for (unsigned shift = 0; shift < 32; shift += 8) {
      out.put(static_cast<char>((value >> shift) & 0xFFU));
    }
  };
  write32(magic);
  write32(version);
  write32(static_cast<std::uint32_t>(payload.size()));
  out.write(reinterpret_cast<const char*>(payload.data()),
            static_cast<std::streamsize>(payload.size()));
}

inline auto HexDigest(const dnd::Sha256Digest& digest) -> std::string {
  constexpr std::string_view digits = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (const std::uint8_t byte : digest) {
    text.push_back(digits[byte >> 4U]);
    text.push_back(digits[byte & 0x0FU]);
  }
  return text;
}

inline auto FromHex(std::string_view text) -> std::vector<std::uint8_t> {
  const auto digit = [](char symbol) -> std::uint8_t {
    if (symbol >= '0' && symbol <= '9') {
      return static_cast<std::uint8_t>(symbol - '0');
    }
    if (symbol >= 'a' && symbol <= 'f') {
      return static_cast<std::uint8_t>(symbol - 'a' + 10);
    }
    return 0;
  };
  std::vector<std::uint8_t> bytes;
  bytes.reserve(text.size() / 2);
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    bytes.push_back(static_cast<std::uint8_t>(
        (static_cast<unsigned>(digit(text[i])) << 4U) | digit(text[i + 1])));
  }
  return bytes;
}

inline auto HexBytes(std::span<const std::uint8_t> bytes) -> std::string {
  constexpr std::string_view digits = "0123456789abcdef";
  std::string text;
  text.reserve(bytes.size() * 2);
  for (const std::uint8_t byte : bytes) {
    text.push_back(digits[byte >> 4U]);
    text.push_back(digits[byte & 0x0FU]);
  }
  return text;
}

inline auto ToKey(std::string_view hex) -> dnd::X25519Key {
  dnd::X25519Key key{};
  const std::vector<std::uint8_t> bytes = FromHex(hex);
  std::copy_n(bytes.begin(), std::min(bytes.size(), key.size()), key.begin());
  return key;
}

inline auto Near(float first, float second) -> bool {
  return std::fabs(first - second) < 0.001F;
}

auto RunSpellTests() -> void;
auto RunGridTests() -> void;
auto RunVisionTests() -> void;
auto RunOwnershipTests() -> void;
auto RunDamageRestTests() -> void;
auto RunConditionsTests() -> void;
auto RunAttackTests() -> void;
auto RunContentTests() -> void;
auto RunLevelTests() -> void;
auto RunMiscTests() -> void;
auto RunEncounterTests() -> void;
auto RunSheetTests() -> void;
auto RunAoeTests() -> void;
auto RunSerializationTests() -> void;
auto RunGameServerGoldenTests() -> void;
auto RunEquipmentTests() -> void;
auto RunCampaignTests() -> void;
auto RunChatTests() -> void;
auto RunProtocolTests() -> void;
auto RunCryptoTests() -> void;
auto RunUiModelTests() -> void;
auto RunAppLogicTests() -> void;
auto RunTextEditTests() -> void;
auto RunButtonTests() -> void;
auto RunTokenBarTests() -> void;