#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/aoe.h"
#include "core/byte_io.h"
#include "core/cell.h"
#include "core/map_background.h"
#include "core/serialization.h"
#include "core/token.h"

namespace dnd {

auto WriteToken(ByteWriter& writer, const Token& token,
                const SnapshotFormat& format) -> void;
auto ReadToken(ByteReader& reader, Token& token, const SnapshotFormat& format)
    -> bool;
auto WriteEncounter(ByteWriter& writer, const Encounter& encounter) -> void;
auto ReadEncounter(ByteReader& reader, Encounter& encounter) -> bool;
auto WriteAoe(ByteWriter& writer, const AoeTemplate& aoe) -> void;
auto ReadAoe(ByteReader& reader, AoeTemplate& aoe) -> bool;
auto WriteMapBackground(ByteWriter& writer, const MapBackground& background)
    -> void;
auto ReadMapBackground(ByteReader& reader, MapBackground& background) -> bool;
auto ReadPosition(ByteReader& reader, Cell& cell) -> bool;

constexpr std::uint32_t kMaxDimension = 4096;

constexpr std::uint32_t kMaxTokens = 100000;
// Сколько клеток DM может открыть вручную в одном снапшоте/событии.

constexpr std::uint32_t kMaxRevealedCells = 1000000;
// Туман хранится на каждого игрока плюс общий обзор партии.

constexpr std::uint32_t kMaxFogRecords = 32;

constexpr std::uint32_t kMaxNameLength = 256;

constexpr std::uint32_t kMaxChatText = 256;

constexpr std::uint32_t kMaxLogText = 512;

constexpr std::uint32_t kMaxLogAuthor = 64;

constexpr std::uint32_t kMaxNotes = 512;

constexpr std::uint32_t kMaxConditions = 16;

constexpr std::uint32_t kMaxConditionLength = 32;

constexpr std::uint32_t kMaxHazards = 64;

constexpr std::uint32_t kMaxDamageExpression = 64;

}  // namespace dnd
