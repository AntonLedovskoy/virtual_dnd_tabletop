#include "core/game_server.h"
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/attack.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_light.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

#include "core/server_text.h"

namespace dnd {

namespace {
constexpr int kMaxDiceCount = 20;

constexpr int kMinDiceSides = 2;

constexpr int kMaxDiceSides = 100;

constexpr std::size_t kMaxChatLength = 256;

constexpr std::size_t kMaxTokenName = 64;

constexpr std::size_t kMaxNotes = 512;

constexpr std::size_t kMaxDamageExpression = 64;

constexpr std::size_t kMaxRollLabel = 64;

constexpr int kMaxHp = 1000000;

constexpr int kMaxAc = 1000;

constexpr int kMaxSpeed = 1000;

constexpr int kMaxBonus = 100;

constexpr int kMaxTempHp = 1000;

constexpr std::size_t kMaxConditions = 16;

constexpr std::size_t kMaxConditionLength = 32;
}  // namespace

auto GameServer::HandleAddToken(const AddToken& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "токены добавляет только DM"};
  }
  if (!state_.Map().Contains(command.cell) ||
      state_.Map().IsBlocked(command.cell)) {
    return CommandOutcome{.reject_reason =
                              "нельзя создать токен в этой клетке"};
  }
  if (!IsValidKind(command.kind)) {
    return CommandOutcome{.reject_reason = "некорректный тип токена"};
  }
  std::string name = command.name;
  if (name.empty()) {
    name = command.kind == TokenKind::kPlayer ? "player" : "monster";
  }
  if (name.size() > kMaxTokenName) {
    return CommandOutcome{.reject_reason = "имя токена слишком длинное"};
  }
  if (command.max_hp <= 0 || command.max_hp > kMaxHp) {
    return CommandOutcome{.reject_reason = "некорректный максимум HP"};
  }
  if (!IsValidHitDie(command.hit_die)) {
    return CommandOutcome{.reject_reason = "некорректная кость хитов"};
  }
  if (command.con_modifier < -kMaxConModifier ||
      command.con_modifier > kMaxConModifier) {
    return CommandOutcome{.reject_reason =
                              "некорректный модификатор Телосложения"};
  }
  if (command.hit_dice_count < 0 || command.hit_dice_count > 1000) {
    return CommandOutcome{.reject_reason = "некорректное число костей хитов"};
  }
  if (command.ac <= 0 || command.ac > kMaxAc || command.speed < 0 ||
      command.speed > kMaxSpeed) {
    return CommandOutcome{.reject_reason = "некорректные КД или скорость"};
  }
  if (command.notes.size() > kMaxNotes) {
    return CommandOutcome{.reject_reason = "заметки слишком длинные"};
  }
  if (command.attack_bonus < -kMaxBonus || command.attack_bonus > kMaxBonus ||
      command.save_bonus < -kMaxBonus || command.save_bonus > kMaxBonus) {
    return CommandOutcome{.reject_reason = "некорректный бонус"};
  }
  if (command.damage.size() > kMaxDamageExpression) {
    return CommandOutcome{.reject_reason = "слишком длинное выражение урона"};
  }
  if (!command.damage.empty()) {
    DiceExpression damage;
    DamageType damage_type = DamageType::kNone;
    if (!ParseDamageProfile(command.damage, damage, damage_type)) {
      return CommandOutcome{.reject_reason = "некорректное выражение урона"};
    }
  }
  if (command.attack_range < 0 || command.attack_range > kMaxSpeed) {
    return CommandOutcome{.reject_reason = "некорректная дистанция атаки"};
  }
  if (!IsValidDamageTypeBit(command.resist) ||
      !IsValidDamageTypeBit(command.vulnerable) ||
      !IsValidDamageTypeBit(command.immune)) {
    return CommandOutcome{.reject_reason = "некорректная защита от урона"};
  }
  std::string owner = command.owner;
  if (owner.size() > kMaxTokenName) {
    return CommandOutcome{.reject_reason = "имя владельца слишком длинное"};
  }
  if (owner.empty() && command.kind != TokenKind::kPlayer) {
    owner = std::string(kDmOwner);
  }

  const bool encounter_active = state_.EncounterState().active;
  const TokenId id = state_.AddToken(
      name, command.cell, std::move(owner), command.kind, command.max_hp, 0,
      command.ac, command.speed, command.notes, command.attack_bonus,
      command.save_bonus, command.damage, command.attack_range, command.resist,
      command.vulnerable, command.immune, command.hit_die, command.con_modifier,
      command.hit_dice_count, command.auto_hp);
  const std::optional<Token> token = state_.TokenCopy(id);
  if (!token.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось создать токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenAdded{.token = *token});
  if (encounter_active) {
    // Новый токен получает настоящий бросок, а не нулевую инициативу.
    (void)JoinEncounterIfNeeded(id, outcome.events);
  }
  if (command.kind == TokenKind::kPlayer) {
    // Новый персонаж может изменить обзор партии.
    RecomputeFog();
  }
  return outcome;
}


auto GameServer::HandleRemoveToken(const RemoveToken& command,
                                   bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "токены удаляет только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  const bool was_player = token->kind == TokenKind::kPlayer;
  const bool encounter_active = state_.EncounterState().active;
  if (!state_.RemoveToken(command.id)) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenRemoved{.id = command.id});
  if (encounter_active) {
    outcome.events.emplace_back(
        EncounterUpdated{.encounter = state_.EncounterState()});
  }
  if (was_player) {
    RecomputeFog();
  }
  return outcome;
}


auto GameServer::HandleSetHp(const SetTokenHp& command,
                             const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  const std::optional<Token> updated =
      state_.SetTokenHp(command.id, command.hp);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleEquipWeapon(const EquipWeapon& command,
                                   const std::string& actor,
                                   bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  const bool player_rules = FollowsPlayerRules(*token, can_control_all);
  if (player_rules && IsIncapacitated(*token)) {
    return CommandOutcome{.reject_reason = "персонаж недееспособен"};
  }
  const bool in_combat = state_.EncounterState().active;
  if (in_combat && player_rules) {
    if (state_.ActiveTokenId() != token->id) {
      return CommandOutcome{.reject_reason = "сейчас не ваш ход"};
    }
    if (token->equip_used) {
      return CommandOutcome{.reject_reason = "оружие уже менялось в этот ход"};
    }
  }

  std::vector<AttackProfile> attacks = token->attacks;
  int attack_index = token->attack_index;
  std::string action_text;
  if (command.item_id.empty()) {
    attacks.clear();
    attack_index = 0;
    action_text = token->name + " остаётся без оружия";
  } else {
    const WeaponTemplate* weapon = FindWeapon(command.item_id);
    if (weapon == nullptr) {
      return CommandOutcome{.reject_reason = "оружие не найдено в контенте"};
    }
    if (HasWeaponProperty(weapon->profile, WeaponProperty::kTwoHanded) &&
        token->shield) {
      return CommandOutcome{.reject_reason =
                                "двуручное оружие не сочетается со щитом"};
    }
    // Один и тот же предмет не дублируется: повторный /equip только выбирает
    // его профиль.
    const auto existing = std::ranges::find_if(
        attacks, [&weapon](const AttackProfile& profile) -> bool {
          return profile.name == weapon->profile.name;
        });
    if (existing != attacks.end()) {
      attack_index = static_cast<int>(std::distance(attacks.begin(), existing));
    } else {
      if (std::cmp_greater_equal(attacks.size(), kMaxAttackProfiles)) {
        return CommandOutcome{.reject_reason = "слишком много оружия в руках"};
      }
      attacks.push_back(weapon->profile);
      attack_index = static_cast<int>(attacks.size()) - 1;
    }
    action_text = token->name + " берёт оружие «" + weapon->profile.name + "»";
  }

  if (!state_
           .SetTokenEquipment(command.id, std::move(attacks), attack_index,
                              token->armor, token->shield, token->auto_ac)
           .has_value()) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (in_combat && player_rules) {
    (void)state_.SetEquipmentFlags(command.id, true, token->loading_used);
  }
  // Колчан: оружие со свойством Ammunition без запаса получает стандартный.
  // Указатель перечитывается: после записи настроек прежний снимок устарел.
  if (const Token* equipped = FindToken(command.id); equipped != nullptr) {
    const AttackProfile* active = ActiveAttackProfile(*equipped);
    if (active != nullptr &&
        HasWeaponProperty(*active, WeaponProperty::kAmmunition) &&
        equipped->ammo <= 0 && equipped->ammo_spent <= 0) {
      (void)state_.SetTokenAmmo(command.id, kDefaultAmmoCount,
                                equipped->ammo_spent);
    }
  }

  CommandOutcome outcome;
  outcome.accepted = true;
  if (const std::optional<Token> updated = state_.TokenCopy(command.id);
      updated.has_value()) {
    outcome.events.emplace_back(TokenUpdated{.token = *updated});
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = std::move(action_text),
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}


auto GameServer::HandleSetArmor(const SetArmor& command,
                                const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (state_.EncounterState().active) {
    return CommandOutcome{.reject_reason = "в бою снаряжение не меняется"};
  }

  ArmorProfile armor = token->armor;
  bool shield = token->shield;
  bool auto_ac = token->auto_ac;
  std::string action_text;
  if (command.item_id.empty()) {
    if (command.shield) {
      shield = false;
      action_text = token->name + " снимает щит";
    } else {
      armor = ArmorProfile{};
      shield = false;
      auto_ac = false;
      action_text = token->name + " снимает доспех";
    }
  } else {
    const ArmorTemplate* item = FindArmor(command.item_id);
    if (item == nullptr) {
      return CommandOutcome{.reject_reason = "доспех не найден в контенте"};
    }
    if (item->profile.shield != command.shield) {
      return CommandOutcome{.reject_reason =
                                command.shield ? "это не щит" : "это щит"};
    }
    if (command.shield) {
      if (const AttackProfile* weapon = ActiveAttackProfile(*token);
          weapon != nullptr &&
          HasWeaponProperty(*weapon, WeaponProperty::kTwoHanded)) {
        return CommandOutcome{.reject_reason =
                                  "двуручное оружие не сочетается со щитом"};
      }
      shield = true;
      auto_ac = true;
      action_text = token->name + " берёт щит";
    } else {
      armor = item->profile;
      auto_ac = true;
      action_text = token->name + " надевает доспех «" + armor.name + "»";
    }
  }

  const std::optional<Token> updated = state_.SetTokenEquipment(
      command.id, token->attacks, token->attack_index, armor, shield, auto_ac);
  CommandOutcome outcome;
  outcome.accepted = true;
  if (updated.has_value()) {
    outcome.events.emplace_back(TokenUpdated{.token = *updated});
  }
  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = std::move(action_text),
                      .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}


auto GameServer::HandleSetShield(const SetShield& command,
                                 const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  // Щит — отдельный слот той же команды доспеха: id ищется в каталоге.
  return HandleSetArmor(SetArmor{.id = command.id,
                                 .item_id = command.on ? "shield" : "",
                                 .shield = true},
                        actor, can_control_all);
}


auto GameServer::HandleSelectAttack(const SelectAttack& command,
                                    const std::string& actor,
                                    bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (command.index < 0 ||
      std::cmp_greater_equal(command.index, token->attacks.size())) {
    return CommandOutcome{.reject_reason = "нет такого профиля атаки"};
  }
  const std::optional<Token> updated =
      state_.SetTokenEquipment(command.id, token->attacks, command.index,
                               token->armor, token->shield, token->auto_ac);
  CommandOutcome outcome;
  outcome.accepted = true;
  if (updated.has_value()) {
    outcome.events.emplace_back(TokenUpdated{.token = *updated});
  }
  return outcome;
}


auto GameServer::HandleClaimToken(const ClaimToken& command,
                                  const std::string& actor) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (token->kind != TokenKind::kPlayer) {
    return CommandOutcome{.reject_reason = "забрать можно только персонажа"};
  }
  if (actor.empty()) {
    return CommandOutcome{.reject_reason = "владельца назначает DM"};
  }
  if (!token->owner.empty() && !SamePlayerName(token->owner, actor)) {
    return CommandOutcome{.reject_reason = "токен контролирует другой игрок"};
  }
  for (const Token& other : state_.Tokens()) {
    if (other.id != command.id && other.kind == TokenKind::kPlayer &&
        SamePlayerName(other.owner, actor)) {
      return CommandOutcome{.reject_reason = "у игрока уже есть персонаж"};
    }
  }
  // Выбор даётся один раз: после того как DM снял владельца, персонажа
  // назначает только DM, а не прежний игрок повторным «забрать».
  const bool already_owned = SamePlayerName(token->owner, actor);
  if (!already_owned && claimed_players_.contains(PlayerNameKey(actor))) {
    return CommandOutcome{
        .reject_reason = "персонажа выбирают один раз, дальше назначает DM"};
  }
  const std::optional<Token> updated = state_.SetTokenOwner(command.id, actor);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось забрать персонажа"};
  }
  claimed_players_.insert(PlayerNameKey(actor));
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleReleaseToken(const ReleaseToken& command,
                                    bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "персонажа освобождает только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  // Монстры и NPC всегда принадлежат DM: снять владельца нельзя, иначе
  // токен станет свободным и его начнут двигать игроки.
  if (token->kind != TokenKind::kPlayer) {
    return CommandOutcome{.reject_reason = "монстр всегда принадлежит DM"};
  }
  const std::optional<Token> updated = state_.SetTokenOwner(command.id, "");
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось освободить персонажа"};
  }
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleSetTokenOwner(const SetTokenOwner& command,
                                     bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "владельца назначает только DM"};
  }
  if (command.owner.size() > kMaxTokenName) {
    return CommandOutcome{.reject_reason = "имя владельца слишком длинное"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  // Монстра нельзя освободить или передать игроку: пока ими владеет только DM.
  if (token->kind != TokenKind::kPlayer &&
      !SamePlayerName(command.owner, kDmOwner)) {
    return CommandOutcome{.reject_reason = "монстр всегда принадлежит DM"};
  }
  const std::optional<Token> updated =
      state_.SetTokenOwner(command.id, command.owner);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  // Назначенный DM игрок тоже считается выбравшим: снятие владельца позже
  // не даёт ему забрать персонажа самому.
  if (updated->kind == TokenKind::kPlayer && !command.owner.empty()) {
    claimed_players_.insert(PlayerNameKey(command.owner));
  }
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleRenameToken(const RenameToken& command,
                                   bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "переименовывает токен только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (command.name.empty()) {
    return CommandOutcome{.reject_reason = "имя токена не может быть пустым"};
  }
  if (command.name.size() > kMaxTokenName) {
    return CommandOutcome{.reject_reason = "имя токена слишком длинное"};
  }
  const std::optional<Token> updated =
      state_.RenameToken(command.id, command.name);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось переименовать токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleSetTokenMaxHp(const SetTokenMaxHp& command,
                                     const std::string& actor,
                                     bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (token->auto_hp) {
    return CommandOutcome{.reject_reason =
                              "максимум HP считается по костям (лист L)"};
  }
  if (command.max_hp <= 0 || command.max_hp > kMaxHp) {
    return CommandOutcome{.reject_reason = "некорректный максимум HP"};
  }
  const std::optional<Token> updated =
      state_.SetTokenMaxHp(command.id, command.max_hp);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleSetTokenColor(const SetTokenColor& command,
                                     bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "цвет токена меняет только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  const std::optional<Token> updated =
      state_.SetTokenColor(command.id, command.color);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить токен"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleSetTokenPortrait(const SetTokenPortrait& command,
                                        const std::string& actor,
                                        bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  const std::optional<Token> updated =
      state_.SetTokenPortrait(command.id, command.portrait);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "некорректный портрет"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  return outcome;
}


auto GameServer::HandleSetTokenLight(const SetTokenLight& command,
                                     const std::string& actor,
                                     bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (command.bright_cells < 0 || command.bright_cells > kMaxLightCells ||
      command.dim_cells < command.bright_cells ||
      command.dim_cells > kMaxLightCells) {
    return CommandOutcome{.reject_reason = "некорректный свет"};
  }
  const std::optional<Token> updated =
      state_.SetTokenLight(command.id, command.bright_cells, command.dim_cells);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось изменить свет"};
  }
  // Свет факела меняет и поле света, и туман всех игроков.
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{.author = actor,
                  .text = command.bright_cells > 0
                              ? token->name + ": свет " +
                                    std::to_string(command.bright_cells) + "/" +
                                    std::to_string(command.dim_cells) +
                                    " клеток"
                              : token->name + ": свет выключен",
                  .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}


auto GameServer::HandleUpdateTokenSheet(const UpdateTokenSheet& command,
                                        bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "лист редактирует только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (command.ac <= 0 || command.ac > kMaxAc || command.speed < 0 ||
      command.speed > kMaxSpeed) {
    return CommandOutcome{.reject_reason = "некорректные КД или скорость"};
  }
  if (command.notes.size() > kMaxNotes) {
    return CommandOutcome{.reject_reason = "заметки слишком длинные"};
  }
  if (command.attack_bonus < -kMaxBonus || command.attack_bonus > kMaxBonus ||
      command.save_bonus < -kMaxBonus || command.save_bonus > kMaxBonus ||
      command.initiative_bonus < -kMaxBonus ||
      command.initiative_bonus > kMaxBonus ||
      command.skill_bonus < -kMaxBonus || command.skill_bonus > kMaxBonus) {
    return CommandOutcome{.reject_reason = "некорректный бонус"};
  }
  if (!IsValidSkillMask(command.skill_proficiency)) {
    return CommandOutcome{.reject_reason = "неизвестный навык во владениях"};
  }
  if (!IsValidAbilityScore(command.abilities.strength) ||
      !IsValidAbilityScore(command.abilities.dexterity) ||
      !IsValidAbilityScore(command.abilities.constitution) ||
      !IsValidAbilityScore(command.abilities.intelligence) ||
      !IsValidAbilityScore(command.abilities.wisdom) ||
      !IsValidAbilityScore(command.abilities.charisma)) {
    return CommandOutcome{.reject_reason = "некорректная характеристика"};
  }
  if (!IsValidSaveMask(command.save_proficiency)) {
    return CommandOutcome{.reject_reason = "неизвестное владение спасброском"};
  }
  if (command.damage.size() > kMaxDamageExpression) {
    return CommandOutcome{.reject_reason = "слишком длинное выражение урона"};
  }
  if (!command.damage.empty()) {
    DiceExpression damage;
    DamageType damage_type = DamageType::kNone;
    if (!ParseDamageProfile(command.damage, damage, damage_type)) {
      return CommandOutcome{.reject_reason = "некорректное выражение урона"};
    }
  }
  if (command.attack_range < 0 || command.attack_range > kMaxSpeed) {
    return CommandOutcome{.reject_reason = "некорректная дистанция атаки"};
  }
  if (!IsValidDamageTypeBit(command.resist) ||
      !IsValidDamageTypeBit(command.vulnerable) ||
      !IsValidDamageTypeBit(command.immune)) {
    return CommandOutcome{.reject_reason = "некорректная защита от урона"};
  }
  if (command.temp_hp < 0 || command.temp_hp > kMaxTempHp) {
    return CommandOutcome{.reject_reason = "некорректные временные HP"};
  }
  if (command.max_hp <= 0 || command.max_hp > kMaxHp) {
    return CommandOutcome{.reject_reason = "некорректный максимум HP"};
  }
  if (command.hit_dice_count < 0 || command.hit_dice_count > 1000) {
    return CommandOutcome{.reject_reason = "некорректное число костей хитов"};
  }
  if (!IsValidHitDie(command.hit_die)) {
    return CommandOutcome{.reject_reason = "некорректная кость хитов"};
  }
  if (command.con_modifier < -kMaxConModifier ||
      command.con_modifier > kMaxConModifier) {
    return CommandOutcome{.reject_reason =
                              "некорректный модификатор Телосложения"};
  }
  if (command.swim_speed < 0 || command.swim_speed > kMaxSpeed ||
      command.climb_speed < 0 || command.climb_speed > kMaxSpeed) {
    return CommandOutcome{.reject_reason =
                              "некорректная скорость плавания или лазания"};
  }
  if (command.darkvision_cells < 0 ||
      command.darkvision_cells > kMaxLightCells) {
    return CommandOutcome{.reject_reason = "некорректное тёмное зрение"};
  }
  const Token before = *token;
  const std::optional<Token> updated = state_.UpdateTokenSheet(
      command.id, command.ac, command.speed, command.notes,
      command.attack_bonus, command.save_bonus, command.initiative_bonus,
      command.damage, command.temp_hp, command.hit_die, command.con_modifier,
      command.attack_range, command.resist, command.vulnerable, command.immune,
      command.swim_speed, command.climb_speed, command.darkvision_cells,
      command.max_hp, command.auto_hp, command.hit_dice_count,
      command.skill_bonus, command.skill_proficiency, command.abilities,
      command.ability_mode, command.save_proficiency);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить лист"};
  }
  // Тёмное зрение из листа расширяет туман владельца.
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  std::vector<std::string> changes;
  AppendIntChange(changes, "КД", before.ac, command.ac);
  AppendIntChange(changes, "скорость", before.speed, command.speed);
  AppendIntChange(changes, "скорость плавания", before.swim_speed,
                  command.swim_speed);
  AppendIntChange(changes, "скорость лазания", before.climb_speed,
                  command.climb_speed);
  // Лист и интерфейс показывают тёмное зрение в метрах, хотя внутри оно
  // хранится в клетках: лог не должен путать игрока.
  AppendIntChange(changes, "тёмное зрение",
                  LightMetersFromCells(before.darkvision_cells),
                  LightMetersFromCells(command.darkvision_cells));
  AppendIntChange(changes, "бонус атаки", before.attack_bonus,
                  command.attack_bonus);
  AppendIntChange(changes, "бонус спасброска", before.save_bonus,
                  command.save_bonus);
  AppendIntChange(changes, "бонус инициативы", before.initiative_bonus,
                  command.initiative_bonus);
  AppendIntChange(changes, "бонус проверок", before.skill_bonus,
                  command.skill_bonus);
  if (before.skill_proficiency != command.skill_proficiency) {
    changes.emplace_back("владения навыками: " +
                         FormatSkillMask(command.skill_proficiency));
  }
  if (before.ability_mode != command.ability_mode) {
    changes.emplace_back(command.ability_mode ? "режим характеристик включён"
                                              : "режим характеристик выключен");
  }
  if (before.abilities.strength != command.abilities.strength ||
      before.abilities.dexterity != command.abilities.dexterity ||
      before.abilities.constitution != command.abilities.constitution ||
      before.abilities.intelligence != command.abilities.intelligence ||
      before.abilities.wisdom != command.abilities.wisdom ||
      before.abilities.charisma != command.abilities.charisma) {
    changes.emplace_back(
        "СИЛ " + std::to_string(command.abilities.strength) + ", ЛОВ " +
        std::to_string(command.abilities.dexterity) + ", ТЕЛ " +
        std::to_string(command.abilities.constitution) + ", ИНТ " +
        std::to_string(command.abilities.intelligence) + ", МДР " +
        std::to_string(command.abilities.wisdom) + ", ХАР " +
        std::to_string(command.abilities.charisma));
  }
  if (before.save_proficiency != command.save_proficiency) {
    const std::string list = FormatSaveMask(command.save_proficiency);
    changes.emplace_back("владения спасбросками " +
                         (list.empty() ? std::string("нет") : list));
  }
  AppendIntChange(changes, "временные HP", before.temp_hp, updated->temp_hp);
  AppendIntChange(changes, "макс. HP", before.max_hp, updated->max_hp);
  AppendIntChange(changes, "костей хитов", before.hit_dice_count,
                  command.hit_dice_count);
  if (before.auto_hp != command.auto_hp) {
    changes.emplace_back(command.auto_hp ? "авто HP включено"
                                         : "авто HP выключено");
  }
  AppendIntChange(changes, "мод. Телосложения", before.con_modifier,
                  command.con_modifier);
  AppendIntChange(changes, "дистанция атаки", before.attack_range,
                  command.attack_range);
  if (before.hit_die != command.hit_die) {
    changes.emplace_back("кость хитов d" + std::to_string(command.hit_die));
  }
  if (before.resist != updated->resist) {
    const std::string list = FormatDamageTypeList(updated->resist);
    changes.emplace_back("сопротивления " +
                         (list.empty() ? std::string("нет") : list));
  }
  if (before.vulnerable != updated->vulnerable) {
    const std::string list = FormatDamageTypeList(updated->vulnerable);
    changes.emplace_back("уязвимости " +
                         (list.empty() ? std::string("нет") : list));
  }
  if (before.immune != updated->immune) {
    const std::string list = FormatDamageTypeList(updated->immune);
    changes.emplace_back("иммунитеты " +
                         (list.empty() ? std::string("нет") : list));
  }
  if (before.damage != command.damage) {
    changes.emplace_back("урон " +
                         (command.damage.empty() ? "нет" : command.damage));
  }
  if (before.notes != command.notes) {
    changes.emplace_back("заметки");
  }
  if (!changes.empty()) {
    outcome.events.emplace_back(LogLineAdded{
        .line =
            LogLine{.author = "DM",
                    .text = "Лист " + before.name + ": " + JoinChanges(changes),
                    .timestamp = CurrentTimeSeconds()},
    });
  }
  return outcome;
}


auto GameServer::HandleUpdateTokenCombat(const UpdateTokenCombat& command,
                                         bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "состояния меняет только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (command.conditions.size() > kMaxConditions) {
    return CommandOutcome{.reject_reason = "слишком много состояний"};
  }
  for (const Condition& condition : command.conditions) {
    if (condition.name.empty() || condition.name.size() > kMaxConditionLength ||
        condition.seconds < 0 || condition.seconds > kMaxConditionSeconds ||
        condition.save_dc < 0 || condition.save_dc > kMaxSaveDc) {
      return CommandOutcome{.reject_reason = "некорректное состояние"};
    }
    // Источник состояния должен быть другим существом на столе.
    if (condition.source_id != 0 &&
        (condition.source_id == command.id ||
         FindToken(condition.source_id) == nullptr)) {
      return CommandOutcome{.reject_reason = "некорректный источник состояния"};
    }
  }
  const auto exhaustion_level = std::ranges::count_if(
      command.conditions, [](const Condition& condition) -> bool {
        return condition.name == kExhaustion;
      });
  if (exhaustion_level > kMaxExhaustionLevel) {
    return CommandOutcome{.reject_reason = "уровень истощения не выше 6"};
  }
  const Token before = *token;
  std::optional<Token> updated =
      state_.UpdateTokenCombat(command.id, command.conditions);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось обновить состояния"};
  }
  // Недееспособность и смерть рвут концентрацию без спасброска.
  bool concentration_broken = false;
  if (HasCondition(*updated, kConcentration) && IsIncapacitated(*updated)) {
    if (const std::optional<Token> without =
            state_.RemoveTokenCondition(command.id, kConcentration)) {
      updated = *without;
      concentration_broken = true;
    }
  }
  // Состояния меняют зрение: слепота, «без сознания» и смерть гасят обзор,
  // поэтому туман пересчитывается сразу, а не к следующему действию.
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  std::vector<std::string> changes;
  const auto has_condition = [](const std::vector<Condition>& list,
                                const std::string& name) -> bool {
    return std::ranges::any_of(list, [&name](const Condition& item) -> bool {
      return item.name == name;
    });
  };
  for (const Condition& condition : command.conditions) {
    if (condition.name == kExhaustion) {
      continue;
    }
    const auto before_condition = std::ranges::find_if(
        before.conditions, [&condition](const Condition& item) -> bool {
          return item.name == condition.name;
        });
    if (before_condition == before.conditions.end()) {
      std::string entry = "+" + condition.name;
      entry += " (" + FormatConditionDuration(condition.seconds);
      if (condition.save_dc > 0) {
        entry += ", КС " + std::to_string(condition.save_dc);
      }
      if (const Token* source = FindToken(condition.source_id);
          condition.source_id != 0 && source != nullptr) {
        entry += ", источник: " + source->name;
      }
      entry += ")";
      changes.push_back(std::move(entry));
      continue;
    }
    if (before_condition->save_dc != condition.save_dc) {
      changes.push_back(condition.name + ": КС " +
                        std::to_string(before_condition->save_dc) + "→" +
                        std::to_string(condition.save_dc));
    }
    if (before_condition->source_id != condition.source_id) {
      const Token* source = FindToken(condition.source_id);
      changes.push_back(
          condition.name + ": источник " +
          (source == nullptr ? std::string("снят") : source->name));
    }
  }
  for (const Condition& condition : before.conditions) {
    if (condition.name == kExhaustion) {
      continue;
    }
    if (!has_condition(command.conditions, condition.name)) {
      changes.emplace_back("−" + condition.name);
    }
  }
  // Истощение — несколько записей с одним именем, поэтому сравнивать его по
  // имени бесполезно: повышение уровня писалось бы как повтор уже имеющейся
  // записи. Уровень считаем отдельно, чтобы каждый шаг попадал в лог.
  const int exhaustion_before = ExhaustionLevel(before);
  const int exhaustion_after = ExhaustionLevel(*updated);
  if (exhaustion_after != exhaustion_before) {
    changes.push_back("истощение " + std::to_string(exhaustion_after) + "/" +
                      std::to_string(kMaxExhaustionLevel));
  }
  if (concentration_broken) {
    changes.emplace_back("−" + std::string(kConcentration) +
                         " (недееспособен)");
  }
  if (!changes.empty()) {
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = "DM",
                        .text = "Состояния " + before.name + ": " +
                                JoinChanges(changes),
                        .timestamp = CurrentTimeSeconds()},
    });
  }
  // Шестой уровень истощения убивает: состояние выставили через панель, а
  // смерть ставит GameState. Сообщаем об этом отдельной строкой.
  if (!HasCondition(before, kDead) && HasCondition(*updated, kDead)) {
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = "DM",
                        .text = before.name + ": истощение 6 — смерть",
                        .timestamp = CurrentTimeSeconds()},
    });
  }
  return outcome;
}

}  // namespace dnd
