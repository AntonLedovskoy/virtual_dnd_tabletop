#pragma once

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "app/app.h"
#include "core/chat_command.h"
#include "core/scene_io.h"
#include "core/update.h"
#include "core/utf8.h"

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
      Token{
          .id = kHeroId,
          .name = "Герой",
          .kind = TokenKind::kPlayer,
          .cell = Cell{.x = 2, .y = 2},
      },
      Token{
          .id = kGoblinId,
          .name = "Гоблин",
          .owner = std::string(kDmOwner),
          .kind = TokenKind::kMonster,
          .cell = Cell{.x = 10, .y = 4},
      },
      Token{
          .id = kAllyId,
          .name = "Союзник",
          .kind = TokenKind::kPlayer,
          .cell = Cell{.x = 5, .y = 8},
      },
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
    case ChatCommandError::kBadChoice:
      return strings::kChoiceUsage;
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
    case ChatCommandError::kBadInspiration:
      return strings::kInspirationUsage;
    case ChatCommandError::kNone:
      break;
  }
  return {};
}

// Короткое назначение команды для автодополнения чата (имя — из
// core/chat_suggest, текст — из strings.h, чтобы ядро не тянуло русский UI).
inline auto ChatSuggestPurpose(std::string_view name) -> std::string_view {
  struct Entry {
    std::string_view name;
    std::string_view purpose;
  };
  static constexpr std::array<Entry, 35> purposes{
      {
          {"/roll", strings::kSuggestRoll},
          {"/inspiration", strings::kSuggestInspiration},
          {"/claim", strings::kSuggestClaim},
          {"/ping", strings::kSuggestPing},
          {"/cast", strings::kSuggestCast},
          {"/light", strings::kSuggestLight},
          {"/equip", strings::kSuggestEquip},
          {"/unequip", strings::kSuggestUnequip},
          {"/armor", strings::kSuggestArmor},
          {"/shield", strings::kSuggestShield},
          {"/portrait", strings::kSuggestPortrait},
          {"/damage", strings::kSuggestDamage},
          {"/heal", strings::kSuggestHeal},
          {"/maxhp", strings::kSuggestMaxHp},
          {"/deathsave", strings::kSuggestDeathSave},
          {"/map", strings::kSuggestMap},
          {"/kick", strings::kSuggestKick},
          {"/scene", strings::kSuggestScene},
          {"/aoe", strings::kSuggestAoe},
          {"/owner", strings::kSuggestOwner},
          {"/rename", strings::kSuggestRename},
          {"/class", strings::kChoiceClass},
          {"/feat", strings::kChoiceFeat},
          {"/species", strings::kChoiceSpecies},
          {"/subclass", strings::kChoiceSubclass},
          {"/background", strings::kChoiceBackground},
          {"/xp", strings::kSuggestXp},
          {"/rest", strings::kSuggestRest},
          {"/longrest", strings::kSuggestLongRest},
          {"/time", strings::kSuggestTime},
          {"/fall", strings::kSuggestFall},
          {"/stabilize", strings::kSuggestStabilize},
          {"/reveal", strings::kSuggestReveal},
          {"/unreveal", strings::kSuggestUnreveal},
          {"/check", strings::kSuggestCheck},
      },
  };
  for (const Entry& entry : purposes) {
    if (entry.name == name) {
      return entry.purpose;
    }
  }
  return {};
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

// Монотонное время интерфейса в секундах: по нему мигает каретка и живут
// таймеры подтверждений. Не путать с игровым временем сцены.
inline auto NowSeconds() -> double {
  return static_cast<double>(SDL_GetTicks()) / 1000.0;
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
