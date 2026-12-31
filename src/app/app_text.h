#pragma once

#include "app/app.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <string>
#include <string_view>
#include <vector>

#include "core/chat_command.h"
#include "core/scene_io.h"
#include "core/update.h"
#include "core/utf8.h"

namespace dnd {

inline auto NextTokenColor(const Token& token) -> std::uint32_t {
  const std::uint32_t current =
      token.color != 0 ? token.color
                       : kTokenPalette[(token.id - 1) % kAutoTokenColorCount];
  for (std::size_t i = 0; i < kTokenPalette.size(); ++i) {
    if (current == kTokenPalette[i]) {
      return kTokenPalette[(i + 1) % kTokenPalette.size()];
    }
  }
  return kTokenPalette.front();
}


inline auto BuildSnapshot() -> GameSnapshot {
  GridMap map(kMapWidth, kMapHeight);
  // Вертикальная стена с одним проходом и горизонтальная стена с разрывом.
  for (int y = 0; y <= 5; ++y) {
    if (y != 3) {
      map.SetBlocked(Cell{.x = 7, .y = y}, true);
    }
  }
  for (int x = 8; x <= 16; ++x) {
    if (x != 12) {
      map.SetBlocked(Cell{.x = x, .y = 6}, true);
    }
  }

  std::vector<Token> tokens{
      Token{.id = kHeroId,
            .name = "Герой",
            .kind = TokenKind::kPlayer,
            .cell = Cell{.x = 2, .y = 2}},
      Token{.id = kGoblinId,
            .name = "Гоблин",
            .owner = std::string(kDmOwner),
            .kind = TokenKind::kMonster,
            .cell = Cell{.x = 10, .y = 4}},
      Token{.id = kAllyId,
            .name = "Союзник",
            .kind = TokenKind::kPlayer,
            .cell = Cell{.x = 5, .y = 8}},
  };

  return GameSnapshot{
      .map = std::move(map),
      .tokens = std::move(tokens),
      .next_token_id = kAllyId + 1,
  };
}

// Шаблон кампании не несёт следов партии: туман, бой, часы и открытые
// области остаются в оверлее. `revealed` тоже след партии: в редакторе его
// не расставляют, а шаблон должен начинаться с чистого обзора.

inline auto CleanTemplateSnapshot(GameSnapshot snapshot) -> GameSnapshot {
  snapshot.fog.clear();
  snapshot.revealed.clear();
  snapshot.encounter = Encounter{};
  snapshot.game_time_seconds = 0;
  snapshot.last_long_rest_seconds = -1;
  return snapshot;
}


inline auto ScenePath() -> std::filesystem::path {
  if (const char* base = SDL_GetBasePath()) {
    return std::filesystem::path(base) / "scene.dndscene";
  }
  return {"scene.dndscene"};
}


inline auto SessionLogPath() -> std::filesystem::path {
  if (const char* base = SDL_GetBasePath()) {
    return std::filesystem::path(base) / "session.log";
  }
  return {"session.log"};
}

// Ресурсы (подложка, портреты) ищутся рядом с .exe: сцена хранит только имя.

inline auto BaseDirectory() -> std::filesystem::path {
  if (const char* base = SDL_GetBasePath()) {
    return {base};
  }
  return {};
}


inline auto AssetPath(std::string_view name) -> std::filesystem::path {
  return BaseDirectory() / std::string(name);
}


inline auto ParseNumber(std::string_view text, int& value) -> bool {
  if (text.empty()) {
    return false;
  }
  int parsed = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
      parsed <= 0) {
    return false;
  }
  value = parsed;
  return true;
}


inline auto ParseSignedNumber(std::string_view text, int& value) -> bool {
  if (text.empty()) {
    return false;
  }
  int parsed = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return false;
  }
  value = parsed;
  return true;
}

// Подсказка для команды, которую не удалось разобрать.

inline auto ChatUsageText(ChatCommandError error) -> std::string_view {
  switch (error) {
    case ChatCommandError::kBadRoll:
      return strings::kRollUsage;
    case ChatCommandError::kBadKick:
      return strings::kKickUsage;
    case ChatCommandError::kBadRename:
      return strings::kRenameUsage;
    case ChatCommandError::kBadMaxHp:
      return strings::kMaxHpUsage;
    case ChatCommandError::kBadDamage:
      return strings::kDamageUsage;
    case ChatCommandError::kBadAoe:
      return strings::kAoeUsage;
    case ChatCommandError::kBadPortrait:
      return strings::kPortraitUsage;
    case ChatCommandError::kBadMap:
      return strings::kMapUsage;
    case ChatCommandError::kBadReveal:
      return strings::kRevealUsage;
    case ChatCommandError::kBadXp:
      return strings::kXpUsage;
    case ChatCommandError::kBadTime:
      return strings::kTimeUsage;
    case ChatCommandError::kBadRest:
      return strings::kRestUsage;
    case ChatCommandError::kBadFall:
      return strings::kFallUsage;
    case ChatCommandError::kBadLight:
      return strings::kLightUsage;
    case ChatCommandError::kBadCheck:
      return strings::kCheckUsage;
    case ChatCommandError::kBadEquip:
      return strings::kEquipUsage;
    case ChatCommandError::kBadArmor:
      return strings::kArmorUsage;
    case ChatCommandError::kBadShield:
      return strings::kShieldUsage;
    case ChatCommandError::kBadCast:
      return strings::kCastUsage;
    case ChatCommandError::kNone:
      break;
  }
  return {};
}

// Добавляет цифры (и минус, если он разрешён) из text в buffer, пропуская
// всё остальное и не выпуская значение за пределы minimum..maximum.

inline auto AppendBoundedNumber(std::string& buffer, const char* text, int minimum,
                         int maximum, bool allow_negative) -> void {
  if (text == nullptr) {
    return;
  }
  for (const char* it = text; *it != '\0'; ++it) {
    const bool digit = *it >= '0' && *it <= '9';
    const bool sign = allow_negative && *it == '-' && buffer.empty();
    if (!digit && !sign) {
      continue;
    }
    std::string candidate = buffer;
    candidate.push_back(*it);
    if (candidate == "-") {
      buffer = std::move(candidate);
      continue;
    }
    int value = 0;
    if (ParseSignedNumber(candidate, value) && value >= minimum &&
        value <= maximum) {
      buffer = std::move(candidate);
    }
  }
}

// Ввод кости хитов в записи правил: одна латинская «d» в начале и цифры,
// пока запись остаётся началом d6, d8, d10 или d12. Простое число тоже
// допустимо.

inline auto AppendHitDieText(std::string& buffer, const char* text) -> void {
  if (text == nullptr) {
    return;
  }
  for (const char* it = text; *it != '\0'; ++it) {
    const bool digit = *it >= '0' && *it <= '9';
    if (!digit && *it != 'd' && *it != 'D') {
      continue;
    }
    std::string candidate = buffer;
    candidate.push_back(*it);
    if (IsHitDiePrefix(candidate)) {
      buffer = std::move(candidate);
    }
  }
}

// Подпись броска с именем того, кто бросает: в общем логе видно, к кому
// относится бросок.

inline auto RollLabel(std::string_view kind, std::string_view token_name)
    -> std::string {
  const std::string prefix = std::string(kind) + " (";
  std::string name(token_name);
  if (prefix.size() + name.size() + 1 > kMaxLabelBytes) {
    TruncateUtf8(name, kMaxLabelBytes - prefix.size() - 1);
  }
  return prefix + name + ")";
}


inline auto FormatBonus(int bonus) -> std::string {
  if (bonus > 0) {
    return "+" + std::to_string(bonus);
  }
  if (bonus < 0) {
    return std::to_string(bonus);
  }
  return {};
}


inline auto TrimText(std::string_view text) -> std::string_view {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
    text.remove_suffix(1);
  }
  return text;
}


inline auto PointInside(const SDL_FRect& rect, float x, float y) -> bool {
  return x >= rect.x && y >= rect.y && x < rect.x + rect.w &&
         y < rect.y + rect.h;
}

// «0.3.0 (протокол 42)»: в диалоге версий нужны оба числа.

inline auto VersionWithProtocol(const Version& version, std::uint32_t protocol)
    -> std::string {
  return FormatVersion(version) + " (" + std::string(strings::kProtocolLabel) +
         std::to_string(protocol) + ")";
}

// Иконка окна лежит в exe (src/app/icon_png.h): игра не ищет файл рядом с
// собой, а окно и панель задач выглядят одинаково.

inline auto LoadWindowIcon() -> SDL_Surface* {
  SDL_IOStream* stream = SDL_IOFromConstMem(kIconPng.data(), kIconPng.size());
  if (stream == nullptr) {
    return nullptr;
  }
  SDL_Surface* surface = IMG_LoadPNG_IO(stream);
  SDL_CloseIO(stream);
  return surface;
}

}  // namespace dnd
