#include "core/chat_command.h"

#include <charconv>
#include <cstddef>
#include <system_error>

#include "core/chat_suggest.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/equipment_types.h"
#include "core/image_name.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/map_background.h"
#include "core/movement.h"
#include "core/skills.h"

namespace dnd {
namespace {

// Предел радиуса света в метрах: 1500 м заведомо больше любой карты.
inline constexpr int kMaxLightMeters = 1000;

// Команда без хвоста или команда с хвостом через пробел: «/map» и «/map off».
auto MatchesCommand(std::string_view text, std::string_view name) -> bool {
  return text == name || (text.size() > name.size() && text.starts_with(name) &&
                          text[name.size()] == ' ');
}

// Хвост после «команда »; пустая строка, если хвоста нет.
auto CommandArgs(std::string_view text, std::string_view name)
    -> std::string_view {
  return text.size() > name.size() ? text.substr(name.size() + 1)
                                   : std::string_view{};
}

// Целое число целиком, без пробелов; ноль и отрицательные не годятся.
auto ParsePositiveNumber(std::string_view text, int& value) -> bool {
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

// Как ParsePositiveNumber, но принимает отрицательные: предел проверяется
// отдельно (у прозрачности и масштаба подложки он свой).
auto ParseSignedNumber(std::string_view text, int& value) -> bool {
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

// /time: число с необязательным суффиксом s/m/h, по умолчанию минуты.
auto ParseTimeSeconds(std::string_view text, int& seconds) -> bool {
  if (text.empty()) {
    return false;
  }
  int multiplier = kSecondsPerMinute;
  const char suffix = text.back();
  if (suffix == 's' || suffix == 'S') {
    multiplier = 1;
    text.remove_suffix(1);
  } else if (suffix == 'm' || suffix == 'M') {
    text.remove_suffix(1);
  } else if (suffix == 'h' || suffix == 'H') {
    multiplier = kSecondsPerHour;
    text.remove_suffix(1);
  }
  int amount = 0;
  if (!ParsePositiveNumber(text, amount)) {
    return false;
  }
  const std::int64_t total = static_cast<std::int64_t>(amount) * multiplier;
  if (total > kMaxConditionSeconds) {
    return false;
  }
  seconds = static_cast<int>(total);
  return true;
}

}  // namespace

auto ParseChatCommand(std::string_view text) -> ChatCommand {
  ChatCommand command{.text = std::string(text)};
  if (text.empty() || text.front() != '/') {
    return command;
  }

  const auto reject = [&command](ChatCommandError error) -> ChatCommand {
    command.error = error;
    return command;
  };
  // Имена команд берутся из общего списка chat_suggest, чтобы подсказка и
  // разбор не разошлись.
  const auto name_of = [](ChatCommandKind kind,
                          std::size_t alt = 0) -> std::string_view {
    return ChatCommandName(kind, alt);
  };

  for (const auto kind : {
           ChatCommandKind::kClass,
           ChatCommandKind::kFeat,
           ChatCommandKind::kSpecies,
           ChatCommandKind::kSubclass,
           ChatCommandKind::kBackground,
       }) {
    const auto name = name_of(kind);
    if (MatchesCommand(text, name)) {
      command.kind = kind;
      const auto id = CommandArgs(text, name);
      if (id.empty() || id.find_first_of(" \t\n\r") != std::string_view::npos) {
        return reject(ChatCommandError::kBadChoice);
      }
      return command;
    }
  }
  if (const std::string_view name = name_of(ChatCommandKind::kRoll);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kRoll;
    command.text = std::string(CommandArgs(text, name));
    DiceExpression expression;
    if (!ParseDiceExpression(command.text, expression)) {
      return reject(ChatCommandError::kBadRoll);
    }
    return command;
  }

  if (text == name_of(ChatCommandKind::kClaim)) {
    command.kind = ChatCommandKind::kClaim;
    return command;
  }

  if (text == name_of(ChatCommandKind::kPing)) {
    command.kind = ChatCommandKind::kPing;
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kMapImage);
      MatchesCommand(text, name)) {
    const std::string_view args = CommandArgs(text, name);
    command.kind = ChatCommandKind::kMapImage;
    command.text = std::string(args);
    if (args == "off") {
      command.kind = ChatCommandKind::kMapOff;
      command.text.clear();
      return command;
    }
    int value = 0;
    if (args.starts_with("opacity ")) {
      command.kind = ChatCommandKind::kMapOpacity;
      if (!ParseSignedNumber(args.substr(8), value) ||
          value < kMinBackgroundOpacity || value > kMaxBackgroundOpacity) {
        return reject(ChatCommandError::kBadMap);
      }
      command.value = value;
      return command;
    }
    if (args.starts_with("scale ")) {
      command.kind = ChatCommandKind::kMapScale;
      if (!ParseSignedNumber(args.substr(6), value) ||
          value < kMinBackgroundScale || value > kMaxBackgroundScale) {
        return reject(ChatCommandError::kBadMap);
      }
      command.value = value;
      return command;
    }
    if (!IsSafeImageName(args)) {
      return reject(ChatCommandError::kBadMap);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kKick);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kKick;
    command.text = std::string(CommandArgs(text, name));
    if (command.text.empty()) {
      return reject(ChatCommandError::kBadKick);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kSceneList);
      MatchesCommand(text, name)) {
    const std::string_view args = CommandArgs(text, name);
    if (args.empty()) {
      command.kind = ChatCommandKind::kSceneList;
      command.text.clear();
    } else if (args == "new") {
      command.kind = ChatCommandKind::kSceneNew;
      command.text.clear();
    } else if (args == "rename" || args.starts_with("rename ")) {
      // Хвост («СТАРОЕ НОВОЕ») приложение отклоняет: в игре сцены только
      // загружаются, структуру меняет редактор карт.
      command.kind = ChatCommandKind::kSceneRename;
      command.text = std::string(args.substr(6));
    } else {
      command.kind = ChatCommandKind::kSceneSwitch;
      command.text = std::string(args);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kAoe);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kAoe;
    std::string_view args = CommandArgs(text, name);
    // Необязательный тип урона идёт последним словом: «2d6 15 огонь».
    const std::size_t last_space = args.find_last_of(' ');
    if (last_space != std::string_view::npos) {
      if (const std::optional<DamageType> type =
              ParseDamageType(args.substr(last_space + 1));
          type.has_value()) {
        command.damage_type = *type;
        args = args.substr(0, last_space);
      }
    }
    const std::size_t space = args.find_last_of(' ');
    int save_dc = 0;
    DiceExpression expression;
    if (space == std::string_view::npos ||
        !ParseDiceExpression(args.substr(0, space), expression) ||
        !ParsePositiveNumber(args.substr(space + 1), save_dc) ||
        save_dc > 100) {
      return reject(ChatCommandError::kBadAoe);
    }
    command.text = std::string(args.substr(0, space));
    command.save_dc = save_dc;
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kOwner);
      MatchesCommand(text, name)) {
    // Пустой хвост — снять владельца, это допустимо.
    command.kind = ChatCommandKind::kOwner;
    command.text = std::string(CommandArgs(text, name));
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kRename);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kRename;
    command.text = std::string(CommandArgs(text, name));
    if (command.text.empty()) {
      return reject(ChatCommandError::kBadRename);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kPortrait);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kPortrait;
    command.text = std::string(CommandArgs(text, name));
    if (command.text == "off") {
      command.text.clear();
      return command;
    }
    if (!IsSafeImageName(command.text)) {
      return reject(ChatCommandError::kBadPortrait);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kMaxHp);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kMaxHp;
    if (!ParsePositiveNumber(CommandArgs(text, name), command.value)) {
      return reject(ChatCommandError::kBadMaxHp);
    }
    return command;
  }

  const std::string_view damage_name = name_of(ChatCommandKind::kDamage);
  const std::string_view heal_name = name_of(ChatCommandKind::kHeal);
  if (MatchesCommand(text, damage_name) || MatchesCommand(text, heal_name)) {
    const bool heal = MatchesCommand(text, heal_name);
    command.kind = heal ? ChatCommandKind::kHeal : ChatCommandKind::kDamage;
    const std::string_view args =
        CommandArgs(text, heal ? heal_name : damage_name);
    // Тип урона необязателен: «/damage 7 огонь».
    const std::size_t space = args.find(' ');
    const std::string_view number =
        space == std::string_view::npos ? args : args.substr(0, space);
    if (!ParsePositiveNumber(number, command.value)) {
      return reject(ChatCommandError::kBadDamage);
    }
    if (!heal && space != std::string_view::npos) {
      const std::optional<DamageType> type =
          ParseDamageType(args.substr(space + 1));
      if (!type.has_value()) {
        return reject(ChatCommandError::kBadDamage);
      }
      command.damage_type = *type;
    }
    return command;
  }

  if (text == name_of(ChatCommandKind::kDeathSave)) {
    command.kind = ChatCommandKind::kDeathSave;
    return command;
  }

  if (text == name_of(ChatCommandKind::kStabilize)) {
    command.kind = ChatCommandKind::kStabilize;
    return command;
  }

  const std::string_view rest_name = name_of(ChatCommandKind::kRest, 0);
  const std::string_view long_rest_name = name_of(ChatCommandKind::kRest, 1);
  if (MatchesCommand(text, rest_name) || MatchesCommand(text, long_rest_name)) {
    const bool long_rest = MatchesCommand(text, long_rest_name);
    command.kind = ChatCommandKind::kRest;
    command.long_rest = long_rest;
    const std::string_view args =
        CommandArgs(text, long_rest ? long_rest_name : rest_name);
    // /rest N — сколько костей хитов тратить; без N — до полного HP.
    if (!args.empty() &&
        (long_rest || !ParsePositiveNumber(args, command.value) ||
         command.value > kMaxLevel)) {
      return reject(ChatCommandError::kBadRest);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kFall);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kFall;
    if (!ParsePositiveNumber(CommandArgs(text, name), command.value) ||
        command.value > kMaxFallFeet) {
      return reject(ChatCommandError::kBadFall);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kTime);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kTime;
    if (!ParseTimeSeconds(CommandArgs(text, name), command.value)) {
      return reject(ChatCommandError::kBadTime);
    }
    return command;
  }

  const std::string_view reveal_name = name_of(ChatCommandKind::kReveal);
  const std::string_view unreveal_name = name_of(ChatCommandKind::kUnreveal);
  if (text == reveal_name) {
    command.kind = ChatCommandKind::kReveal;
    return command;
  }

  if (text == unreveal_name) {
    command.kind = ChatCommandKind::kUnreveal;
    return command;
  }

  if (MatchesCommand(text, reveal_name) &&
      CommandArgs(text, reveal_name) == "off") {
    command.kind = ChatCommandKind::kRevealOff;
    return command;
  }

  if (MatchesCommand(text, unreveal_name) ||
      MatchesCommand(text, reveal_name)) {
    return reject(ChatCommandError::kBadReveal);
  }

  if (const std::string_view name = name_of(ChatCommandKind::kLight);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kLight;
    const std::string_view args = CommandArgs(text, name);
    if (args == "off") {
      return command;
    }
    // «/light 6» — тусклый по умолчанию вдвое больше яркого; «/light 6 12».
    const std::size_t space = args.find(' ');
    int bright = 0;
    int dim = 0;
    if (!ParsePositiveNumber(
            space == std::string_view::npos ? args : args.substr(0, space),
            bright) ||
        bright > kMaxLightMeters ||
        (space != std::string_view::npos &&
         (!ParsePositiveNumber(args.substr(space + 1), dim) ||
          dim > kMaxLightMeters))) {
      return reject(ChatCommandError::kBadLight);
    }
    if (dim == 0) {
      dim = bright * 2;
    }
    if (dim < bright || dim > kMaxLightMeters) {
      return reject(ChatCommandError::kBadLight);
    }
    command.light_bright_meters = bright;
    command.light_dim_meters = dim;
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kCheck);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kCheck;
    const std::string_view args = CommandArgs(text, name);
    // «/check восприятие», «/check скрытность 18»: КС необязательна, а имя
    // навыка может состоять из двух слов, поэтому число ищем в конце.
    std::string_view skill_text = args;
    std::string_view dc_text;
    const std::size_t space = args.rfind(' ');
    if (space != std::string_view::npos) {
      const std::string_view tail = args.substr(space + 1);
      int dc = 0;
      if (ParsePositiveNumber(tail, dc)) {
        skill_text = args.substr(0, space);
        dc_text = tail;
      }
    }
    const std::optional<Skill> skill = ParseSkill(skill_text);
    if (!skill.has_value()) {
      return reject(ChatCommandError::kBadCheck);
    }
    command.skill = *skill;
    command.save_dc = static_cast<int>(kDefaultSkillDc);
    if (!dc_text.empty()) {
      int dc = 0;
      if (!ParsePositiveNumber(dc_text, dc) || dc > kMaxSaveDc) {
        return reject(ChatCommandError::kBadCheck);
      }
      command.save_dc = dc;
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kXp);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kXp;
    const std::string_view args = CommandArgs(text, name);
    const std::size_t space = args.find(' ');
    int amount = 0;
    if (space == std::string_view::npos) {
      if (!ParsePositiveNumber(args, amount)) {
        return reject(ChatCommandError::kBadXp);
      }
    } else {
      if (args.substr(space + 1) != "all" ||
          !ParsePositiveNumber(args.substr(0, space), amount)) {
        return reject(ChatCommandError::kBadXp);
      }
      command.party = true;
    }
    command.value = amount;
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kEquip);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kEquip;
    command.text = std::string(CommandArgs(text, name));
    if (command.text.empty() || command.text.size() > kMaxItemNameBytes) {
      return reject(ChatCommandError::kBadEquip);
    }
    return command;
  }

  if (text == name_of(ChatCommandKind::kUnequip)) {
    command.kind = ChatCommandKind::kUnequip;
    command.text.clear();
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kArmor);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kArmor;
    const std::string_view args = CommandArgs(text, name);
    // «/armor off» снимает доспех и возвращает ручной КД.
    command.text = args == "off" ? std::string{} : std::string(args);
    if (command.text.empty() && args != "off") {
      return reject(ChatCommandError::kBadArmor);
    }
    if (command.text.size() > kMaxItemNameBytes) {
      return reject(ChatCommandError::kBadArmor);
    }
    return command;
  }

  if (const std::string_view name = name_of(ChatCommandKind::kShield);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kShield;
    const std::string_view args = CommandArgs(text, name);
    if (args == "on" || args == "да") {
      command.shield = true;
      return command;
    }
    if (args == "off" || args == "нет") {
      command.shield = false;
      return command;
    }
    return reject(ChatCommandError::kBadShield);
  }

  // /cast ID [ЯЧЕЙКА] — сотворить заклинание из книги выбранного токена.
  // Без числа — заговор (ячейка не тратится); уровень ячейки 0..9.
  if (const std::string_view name = name_of(ChatCommandKind::kCast);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kCast;
    const std::string_view args = CommandArgs(text, name);
    if (args.empty()) {
      return reject(ChatCommandError::kBadCast);
    }
    const std::size_t space = args.find(' ');
    command.cast_spell_id = std::string(
        space == std::string_view::npos ? args : args.substr(0, space));
    if (command.cast_spell_id.empty() ||
        command.cast_spell_id.size() > kMaxSpellIdBytes) {
      return reject(ChatCommandError::kBadCast);
    }
    if (space != std::string_view::npos) {
      const std::string_view slot_text = args.substr(space + 1);
      int slot = 0;
      if (!ParsePositiveNumber(slot_text, slot) || slot < 0 || slot > 9) {
        return reject(ChatCommandError::kBadCast);
      }
      command.cast_slot_level = slot;
    }
    return command;
  }

  // /inspiration — выдать выбранному токену «Вдохновение героя»; /inspiration
  // off — снять его.
  if (const std::string_view name = name_of(ChatCommandKind::kInspiration);
      MatchesCommand(text, name)) {
    command.kind = ChatCommandKind::kInspiration;
    const std::string_view args = CommandArgs(text, name);
    if (args.empty()) {
      return command;
    }
    if (args == "off") {
      command.inspiration_off = true;
      return command;
    }
    return reject(ChatCommandError::kBadInspiration);
  }

  // Неизвестная команда — обычное сообщение: стол может обсуждать «/что-то».
  return command;
}

}  // namespace dnd
