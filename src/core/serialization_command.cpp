#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

#include "core/byte_io.h"
#include "core/conditions.h"
#include "core/levels.h"
#include "core/map_background.h"
#include "core/movement.h"
#include "core/serialization.h"
#include "core/serialization_internal.h"
#include "core/skills.h"
#include "core/spell.h"

namespace dnd {

namespace {
constexpr std::uint8_t kCommandMoveToken = 1;

constexpr std::uint8_t kCommandSay = 2;

constexpr std::uint8_t kCommandRollDice = 3;

constexpr std::uint8_t kCommandAddToken = 4;

constexpr std::uint8_t kCommandRemoveToken = 5;

constexpr std::uint8_t kCommandSetTokenHp = 6;

constexpr std::uint8_t kCommandSetInitiative = 7;

constexpr std::uint8_t kCommandStartEncounter = 8;

constexpr std::uint8_t kCommandEndEncounter = 9;

constexpr std::uint8_t kCommandNextTurn = 10;

constexpr std::uint8_t kCommandClaimToken = 11;

constexpr std::uint8_t kCommandSetTokenOwner = 12;

constexpr std::uint8_t kCommandRenameToken = 13;

constexpr std::uint8_t kCommandSetTokenMaxHp = 14;

constexpr std::uint8_t kCommandSetTokenColor = 15;

constexpr std::uint8_t kCommandUpdateTokenSheet = 16;

constexpr std::uint8_t kCommandReleaseToken = 17;

constexpr std::uint8_t kCommandRollExpression = 18;

constexpr std::uint8_t kCommandUpdateTokenCombat = 19;

constexpr std::uint8_t kCommandSetAoe = 20;

constexpr std::uint8_t kCommandDamageToken = 21;

constexpr std::uint8_t kCommandHealToken = 22;

constexpr std::uint8_t kCommandRestParty = 23;

constexpr std::uint8_t kCommandAoeDamage = 24;

constexpr std::uint8_t kCommandDeathSave = 25;

constexpr std::uint8_t kCommandPing = 26;

constexpr std::uint8_t kCommandSetMapBackground = 27;

constexpr std::uint8_t kCommandSetTokenPortrait = 28;

constexpr std::uint8_t kCommandRevealArea = 29;

constexpr std::uint8_t kCommandClearRevealed = 30;

constexpr std::uint8_t kCommandAwardXp = 31;

constexpr std::uint8_t kCommandAttackToken = 32;

constexpr std::uint8_t kCommandHideArea = 33;

constexpr std::uint8_t kCommandAdvanceTime = 34;

constexpr std::uint8_t kCommandUseTurnAction = 35;

constexpr std::uint8_t kCommandSetEncounterComposition = 36;

constexpr std::uint8_t kCommandFallToken = 37;

constexpr std::uint8_t kCommandSetTokenLight = 38;

constexpr std::uint8_t kCommandStabilize = 39;

constexpr std::uint8_t kCommandSkillCheck = 40;

constexpr std::uint8_t kCommandEquipWeapon = 41;

constexpr std::uint8_t kCommandSetArmor = 42;

constexpr std::uint8_t kCommandSetShield = 43;

constexpr std::uint8_t kCommandSelectAttack = 44;

constexpr std::uint8_t kCommandAddSpell = 45;

constexpr std::uint8_t kCommandCastSpell = 46;

constexpr std::uint8_t kCommandSetInspiration = 47;

constexpr std::uint8_t kCommandSpendInspiration = 48;

auto DecodeSetAoeCommand(ByteReader& reader) -> std::optional<Command> {
  AoeTemplate aoe;
  if (!ReadAoe(reader, aoe) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetAoe{.aoe = aoe}};
}

auto DecodeSetMapBackgroundCommand(ByteReader& reader)
    -> std::optional<Command> {
  MapBackground background;
  if (!ReadMapBackground(reader, background) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetMapBackground{.background = std::move(background)}};
}

auto DecodeDamageCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t amount = 0;
  std::uint8_t damage_type = 0;
  if (!reader.U32(id) || !reader.I32(amount) || !reader.U8(damage_type) ||
      damage_type > static_cast<std::uint8_t>(DamageType::kThunder) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{
      DamageToken{.id = id,
                  .amount = amount,
                  .damage_type = static_cast<DamageType>(damage_type)}};
}

auto DecodeHealCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t amount = 0;
  if (!reader.U32(id) || !reader.I32(amount) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{HealToken{.id = id, .amount = amount}};
}

auto DecodeRestCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint8_t long_rest = 0;
  std::int32_t hit_dice = 0;
  if (!reader.U8(long_rest) || long_rest > 1 || !reader.I32(hit_dice) ||
      hit_dice < 0 || hit_dice > kMaxLevel || !reader.Done()) {
    return std::nullopt;
  }
  return Command{RestParty{.long_rest = long_rest != 0, .hit_dice = hit_dice}};
}

auto DecodeFallCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t feet = 0;
  if (!reader.U32(id) || !reader.I32(feet) || feet <= 0 ||
      feet > kMaxFallFeet || !reader.Done()) {
    return std::nullopt;
  }
  return Command{FallToken{.id = id, .feet = feet}};
}

auto DecodeAdvanceTimeCommand(ByteReader& reader) -> std::optional<Command> {
  std::int32_t seconds = 0;
  if (!reader.I32(seconds) || !reader.Done() || seconds <= 0 ||
      seconds > kMaxConditionSeconds) {
    return std::nullopt;
  }
  return Command{AdvanceTime{.seconds = seconds}};
}

auto DecodeAoeDamageCommand(ByteReader& reader) -> std::optional<Command> {
  std::string expression;
  std::int32_t save_dc = 0;
  std::uint8_t damage_type = 0;
  if (!reader.String(expression, kMaxNotes) || !reader.I32(save_dc) ||
      !reader.U8(damage_type) ||
      damage_type > static_cast<std::uint8_t>(DamageType::kThunder) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{
      AoeDamage{.expression = std::move(expression),
                .save_dc = save_dc,
                .damage_type = static_cast<DamageType>(damage_type)}};
}

auto DecodeDeathSaveCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{DeathSave{.id = id}};
}

auto DecodeStabilizeCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{Stabilize{.id = id}};
}

auto DecodeAttackCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t attacker = 0;
  std::uint32_t target = 0;
  std::uint8_t flags = 0;
  if (!reader.U32(attacker) || !reader.U32(target) || !reader.U8(flags) ||
      (flags & ~0xFU) != 0 || (flags & 0x3U) == 0x3U || !reader.Done()) {
    return std::nullopt;
  }
  return Command{AttackToken{.attacker = attacker,
                             .target = target,
                             .advantage = (flags & 0x1U) != 0,
                             .disadvantage = (flags & 0x2U) != 0,
                             .reaction = (flags & 0x4U) != 0,
                             .knockout = (flags & 0x8U) != 0}};
}

auto DecodeSetInspirationCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint8_t on = 0;
  if (!reader.U32(id) || !reader.U8(on) || on > 1 || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetInspiration{.id = id, .on = on != 0}};
}

auto DecodeSpendInspirationCommand(ByteReader& reader)
    -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SpendInspiration{.id = id}};
}

auto DecodeUseTurnActionCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint8_t kind = 0;
  std::uint32_t target = 0;
  std::int32_t dc = 0;
  if (!reader.U32(id) || !reader.U8(kind) || !reader.U32(target) ||
      !reader.I32(dc) || kind >= static_cast<std::uint8_t>(kTurnActionCount) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{UseTurnAction{.id = id,
                               .kind = static_cast<TurnActionKind>(kind),
                               .target = target,
                               .dc = dc}};
}

auto DecodeSkillCheckCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint8_t skill = 0;
  std::int32_t dc = 0;
  if (!reader.U32(id) || !reader.U8(skill) || !reader.I32(dc) ||
      skill >= static_cast<std::uint8_t>(kSkillCount) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{
      SkillCheck{.id = id, .skill = static_cast<Skill>(skill), .dc = dc}};
}

auto DecodeEquipWeaponCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string item_id;
  if (!reader.U32(id) || !reader.String(item_id, kMaxItemNameBytes) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{EquipWeapon{.id = id, .item_id = std::move(item_id)}};
}

auto DecodeSetArmorCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string item_id;
  std::uint8_t shield = 0;
  if (!reader.U32(id) || !reader.String(item_id, kMaxItemNameBytes) ||
      !reader.U8(shield) || shield > 1 || !reader.Done()) {
    return std::nullopt;
  }
  return Command{
      SetArmor{.id = id, .item_id = std::move(item_id), .shield = shield != 0}};
}

auto DecodeSetShieldCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint8_t on = 0;
  if (!reader.U32(id) || !reader.U8(on) || on > 1 || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetShield{.id = id, .on = on != 0}};
}

auto DecodeSelectAttackCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t index = 0;
  if (!reader.U32(id) || !reader.I32(index) || index < 0 ||
      index >= kMaxAttackProfiles || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SelectAttack{.id = id, .index = index}};
}

auto DecodeAddSpellCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string spell_id;
  if (!reader.U32(id) || !reader.String(spell_id, kMaxSpellIdBytes) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{AddSpell{.id = id, .spell_id = std::move(spell_id)}};
}

auto DecodeCastSpellCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t token = 0;
  std::int32_t spell_index = 0;
  std::uint8_t slot_level = 0;
  std::string spell_id;
  std::uint32_t target = 0;
  std::int32_t x = 0;
  std::int32_t y = 0;
  if (!reader.U32(token) || !reader.I32(spell_index) ||
      !reader.U8(slot_level) || !reader.String(spell_id, kMaxSpellIdBytes) ||
      !reader.U32(target) || !reader.I32(x) || !reader.I32(y) ||
      spell_index < -1 || spell_index >= kMaxSpellsPerToken ||
      slot_level > kMaxSpellLevel || !reader.Done()) {
    return std::nullopt;
  }
  return Command{CastSpell{.token = token,
                           .spell_index = spell_index,
                           .slot_level = static_cast<int>(slot_level),
                           .spell_id = std::move(spell_id),
                           .target = target,
                           .cell = Cell{.x = x, .y = y}}};
}

auto DecodePingCommand(ByteReader& reader) -> std::optional<Command> {
  std::int32_t x = 0;
  std::int32_t y = 0;
  if (!reader.I32(x) || !reader.I32(y) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{PingAt{.cell = Cell{.x = x, .y = y}}};
}

auto DecodeStartEncounterCommand(ByteReader& reader) -> std::optional<Command> {
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Command{StartEncounter{}};
}

auto DecodeEndEncounterCommand(ByteReader& reader) -> std::optional<Command> {
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Command{EndEncounter{}};
}

auto DecodeNextTurnCommand(ByteReader& reader) -> std::optional<Command> {
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Command{NextTurn{}};
}

auto DecodeSetEncounterCompositionCommand(ByteReader& reader)
    -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint8_t joined = 0;
  if (!reader.U32(id) || !reader.U8(joined) || joined > 1 || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetEncounterComposition{.id = id, .joined = joined != 0}};
}

auto DecodeMoveCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  Cell cell;
  std::uint8_t flags = 0;
  if (!reader.U32(id) || !ReadPosition(reader, cell) || !reader.U8(flags) ||
      (flags & ~0x3U) != 0 || (flags & 0x3U) == 0x3U || !reader.Done()) {
    return std::nullopt;
  }
  return Command{MoveToken{.id = id,
                           .target = cell,
                           .crawl = (flags & 0x1U) != 0,
                           .jump = (flags & 0x2U) != 0}};
}

auto DecodeSayCommand(ByteReader& reader) -> std::optional<Command> {
  std::string text;
  if (!reader.String(text, kMaxChatText) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{Say{.text = std::move(text)}};
}

auto DecodeRollCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t count = 0;
  std::uint32_t sides = 0;
  if (!reader.U32(count) || !reader.U32(sides) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{RollDice{
      .count = static_cast<int>(count),
      .sides = static_cast<int>(sides),
  }};
}

auto DecodeRollExpressionCommand(ByteReader& reader) -> std::optional<Command> {
  std::string expression;
  std::string label;
  if (!reader.String(expression, kMaxNotes) ||
      !reader.String(label, kMaxNotes) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{RollExpression{.expression = std::move(expression),
                                .label = std::move(label)}};
}

auto DecodeAddCommand(ByteReader& reader) -> std::optional<Command> {
  std::string name;
  Cell cell;
  std::string owner;
  std::uint8_t kind = 0;
  std::int32_t max_hp = 0;
  std::int32_t ac = 10;
  std::int32_t speed = 9;
  std::string notes;
  std::int32_t attack_bonus = 0;
  std::int32_t save_bonus = 0;
  std::string damage;
  std::int32_t attack_range = 0;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
  std::int32_t hit_die = 8;
  std::int32_t con_modifier = 0;
  std::int32_t hit_dice_count = 0;
  std::uint8_t auto_hp = 0;
  if (!reader.String(name, kMaxNameLength) || !ReadPosition(reader, cell) ||
      !reader.String(owner, kMaxNameLength) || !reader.U8(kind) ||
      !reader.I32(max_hp) || !reader.I32(ac) || !reader.I32(speed) ||
      !reader.String(notes, kMaxNotes) || !reader.I32(attack_bonus) ||
      !reader.I32(save_bonus) || !reader.String(damage, kMaxNotes) ||
      !reader.I32(attack_range) || !reader.U32(resist) ||
      !reader.U32(vulnerable) || !reader.U32(immune) || !reader.I32(hit_die) ||
      !reader.I32(con_modifier) || !reader.I32(hit_dice_count) ||
      !reader.U8(auto_hp) || !reader.Done()) {
    return std::nullopt;
  }
  if (kind > static_cast<std::uint8_t>(TokenKind::kMonster) || max_hp <= 0 ||
      max_hp > 1000000 || ac <= 0 || ac > 1000 || speed < 0 || speed > 1000 ||
      attack_bonus < -100 || attack_bonus > 100 || save_bonus < -100 ||
      save_bonus > 100 || attack_range < 0 || attack_range > 1000 ||
      !IsValidDamageTypeBit(resist) || !IsValidDamageTypeBit(vulnerable) ||
      !IsValidDamageTypeBit(immune) || !IsValidHitDie(hit_die) ||
      con_modifier < -kMaxConModifier || con_modifier > kMaxConModifier ||
      hit_dice_count < 0 || hit_dice_count > 1000 || auto_hp > 1) {
    return std::nullopt;
  }
  return Command{AddToken{
      .name = std::move(name),
      .cell = cell,
      .owner = std::move(owner),
      .kind = static_cast<TokenKind>(kind),
      .max_hp = max_hp,
      .hit_die = hit_die,
      .con_modifier = con_modifier,
      .hit_dice_count = hit_dice_count,
      .auto_hp = auto_hp != 0,
      .ac = ac,
      .speed = speed,
      .notes = std::move(notes),
      .attack_bonus = attack_bonus,
      .save_bonus = save_bonus,
      .damage = std::move(damage),
      .attack_range = attack_range,
      .resist = resist,
      .vulnerable = vulnerable,
      .immune = immune,
  }};
}

auto DecodeRemoveCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{RemoveToken{.id = id}};
}

auto DecodeSetHpCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t hp = 0;
  if (!reader.U32(id) || !reader.I32(hp) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetTokenHp{.id = id, .hp = hp}};
}

auto DecodeSetInitiativeCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t value = 0;
  if (!reader.U32(id) || !reader.I32(value) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetInitiative{.id = id, .value = value}};
}

auto DecodeClaimTokenCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{ClaimToken{.id = id}};
}

auto DecodeReleaseTokenCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{ReleaseToken{.id = id}};
}

auto DecodeSetTokenOwnerCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string owner;
  if (!reader.U32(id) || !reader.String(owner, kMaxNameLength) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetTokenOwner{.id = id, .owner = std::move(owner)}};
}

auto DecodeRenameTokenCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string name;
  if (!reader.U32(id) || !reader.String(name, kMaxNameLength) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Command{RenameToken{.id = id, .name = std::move(name)}};
}

auto DecodeSetTokenMaxHpCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t max_hp = 0;
  if (!reader.U32(id) || !reader.I32(max_hp) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetTokenMaxHp{.id = id, .max_hp = max_hp}};
}

auto DecodeSetTokenColorCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint32_t color = 0;
  if (!reader.U32(id) || !reader.U32(color) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetTokenColor{.id = id, .color = color}};
}

auto DecodeSetTokenPortraitCommand(ByteReader& reader)
    -> std::optional<Command> {
  std::uint32_t id = 0;
  std::string portrait;
  if (!reader.U32(id) || !reader.String(portrait, kMaxImageNameLength) ||
      !reader.Done() || (!portrait.empty() && !IsSafeImageName(portrait))) {
    return std::nullopt;
  }
  return Command{SetTokenPortrait{.id = id, .portrait = std::move(portrait)}};
}

auto DecodeRevealAreaCommand(ByteReader& reader) -> std::optional<Command> {
  Cell cell;
  std::uint32_t radius = 0;
  if (!ReadPosition(reader, cell) || !reader.U32(radius) || !reader.Done() ||
      radius == 0 || radius > kMaxRevealRadiusCells) {
    return std::nullopt;
  }
  return Command{RevealArea{.cell = cell, .radius = static_cast<int>(radius)}};
}

auto DecodeClearRevealedCommand(ByteReader& reader) -> std::optional<Command> {
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Command{ClearRevealed{}};
}

auto DecodeHideAreaCommand(ByteReader& reader) -> std::optional<Command> {
  Cell cell;
  std::uint32_t radius = 0;
  if (!ReadPosition(reader, cell) || !reader.U32(radius) || !reader.Done() ||
      radius == 0 || radius > kMaxRevealRadiusCells) {
    return std::nullopt;
  }
  return Command{HideArea{.cell = cell, .radius = static_cast<int>(radius)}};
}

auto DecodeAwardXpCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t amount = 0;
  std::uint8_t party = 0;
  if (!reader.U32(id) || !reader.I32(amount) || !reader.U8(party) ||
      !reader.Done() || amount <= 0 || amount > kMaxXpAward || party > 1) {
    return std::nullopt;
  }
  return Command{AwardXp{.id = id, .amount = amount, .party = party != 0}};
}

auto DecodeUpdateTokenSheetCommand(ByteReader& reader)
    -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t ac = 10;
  std::int32_t speed = 9;
  std::string notes;
  std::int32_t attack_bonus = 0;
  std::int32_t save_bonus = 0;
  std::int32_t initiative_bonus = 0;
  std::string damage;
  std::int32_t temp_hp = 0;
  std::int32_t hit_die = 8;
  std::int32_t con_modifier = 0;
  std::int32_t attack_range = 0;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
  std::int32_t swim_speed = 0;
  std::int32_t climb_speed = 0;
  std::int32_t darkvision_cells = 0;
  std::int32_t max_hp = 10;
  std::uint8_t auto_hp = 0;
  std::int32_t hit_dice_count = 0;
  std::int32_t skill_bonus = 0;
  std::uint32_t skill_proficiency = 0;
  std::int32_t strength = kDefaultAbilityScore;
  std::int32_t dexterity = kDefaultAbilityScore;
  std::int32_t constitution = kDefaultAbilityScore;
  std::int32_t intelligence = kDefaultAbilityScore;
  std::int32_t wisdom = kDefaultAbilityScore;
  std::int32_t charisma = kDefaultAbilityScore;
  std::uint8_t ability_mode = 0;
  std::uint32_t save_proficiency = 0;
  if (!reader.U32(id) || !reader.I32(ac) || !reader.I32(speed) ||
      !reader.String(notes, kMaxNotes) || !reader.I32(attack_bonus) ||
      !reader.I32(save_bonus) || !reader.I32(initiative_bonus) ||
      !reader.String(damage, kMaxNotes) || !reader.I32(temp_hp) ||
      !reader.I32(hit_die) || !reader.I32(con_modifier) ||
      !reader.I32(attack_range) || !reader.U32(resist) ||
      !reader.U32(vulnerable) || !reader.U32(immune) ||
      !reader.I32(swim_speed) || !reader.I32(climb_speed) ||
      !reader.I32(darkvision_cells) || !reader.I32(max_hp) ||
      !reader.U8(auto_hp) || !reader.I32(hit_dice_count) ||
      !reader.I32(skill_bonus) || !reader.U32(skill_proficiency) ||
      !reader.I32(strength) || !reader.I32(dexterity) ||
      !reader.I32(constitution) || !reader.I32(intelligence) ||
      !reader.I32(wisdom) || !reader.I32(charisma) ||
      !reader.U8(ability_mode) || !reader.U32(save_proficiency) ||
      !reader.Done() || !IsValidHitDie(hit_die) ||
      con_modifier < -kMaxConModifier || con_modifier > kMaxConModifier ||
      attack_range < 0 || attack_range > 1000 || swim_speed < 0 ||
      swim_speed > 1000 || climb_speed < 0 || climb_speed > 1000 ||
      darkvision_cells < 0 || darkvision_cells > kMaxLightCells ||
      max_hp <= 0 || max_hp > 1000000 || auto_hp > 1 || hit_dice_count < 0 ||
      hit_dice_count > 1000 || skill_bonus < -100 || skill_bonus > 100 ||
      !IsValidSkillMask(skill_proficiency) || !IsValidDamageTypeBit(resist) ||
      !IsValidDamageTypeBit(vulnerable) || !IsValidDamageTypeBit(immune) ||
      !IsValidAbilityScore(strength) || !IsValidAbilityScore(dexterity) ||
      !IsValidAbilityScore(constitution) ||
      !IsValidAbilityScore(intelligence) || !IsValidAbilityScore(wisdom) ||
      !IsValidAbilityScore(charisma) || ability_mode > 1 ||
      !IsValidSaveMask(save_proficiency)) {
    return std::nullopt;
  }
  return Command{
      UpdateTokenSheet{.id = id,
                       .ac = ac,
                       .speed = speed,
                       .notes = std::move(notes),
                       .attack_bonus = attack_bonus,
                       .save_bonus = save_bonus,
                       .initiative_bonus = initiative_bonus,
                       .damage = std::move(damage),
                       .temp_hp = temp_hp,
                       .hit_die = hit_die,
                       .con_modifier = con_modifier,
                       .max_hp = max_hp,
                       .auto_hp = auto_hp != 0,
                       .hit_dice_count = hit_dice_count,
                       .attack_range = attack_range,
                       .resist = resist,
                       .vulnerable = vulnerable,
                       .immune = immune,
                       .swim_speed = swim_speed,
                       .climb_speed = climb_speed,
                       .darkvision_cells = darkvision_cells,
                       .skill_bonus = skill_bonus,
                       .skill_proficiency = skill_proficiency,
                       .abilities = AbilityScores{.strength = strength,
                                                  .dexterity = dexterity,
                                                  .constitution = constitution,
                                                  .intelligence = intelligence,
                                                  .wisdom = wisdom,
                                                  .charisma = charisma},
                       .ability_mode = ability_mode != 0,
                       .save_proficiency = save_proficiency}};
}

auto DecodeSetTokenLightCommand(ByteReader& reader) -> std::optional<Command> {
  std::uint32_t id = 0;
  std::int32_t bright = 0;
  std::int32_t dim = 0;
  if (!reader.U32(id) || !reader.I32(bright) || !reader.I32(dim) ||
      !reader.Done() || bright < 0 || bright > kMaxLightCells || dim < bright ||
      dim > kMaxLightCells) {
    return std::nullopt;
  }
  return Command{
      SetTokenLight{.id = id, .bright_cells = bright, .dim_cells = dim}};
}

auto DecodeUpdateTokenCombatCommand(ByteReader& reader)
    -> std::optional<Command> {
  std::uint32_t id = 0;
  std::uint32_t count = 0;
  if (!reader.U32(id) || !reader.U32(count) || count > kMaxConditions) {
    return std::nullopt;
  }
  std::vector<Condition> conditions;
  conditions.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    std::string condition_name;
    std::int32_t seconds = 0;
    std::int32_t save_dc = 0;
    std::uint32_t source_id = 0;
    auto save_ability = static_cast<std::uint8_t>(Ability::kConstitution);
    if (!reader.String(condition_name, kMaxConditionLength) ||
        !reader.I32(seconds) || seconds < 0 || seconds > kMaxConditionSeconds ||
        !reader.I32(save_dc) || save_dc < 0 || save_dc > kMaxSaveDc ||
        !reader.U32(source_id) || !reader.U8(save_ability) ||
        save_ability >= kAbilityCount) {
      return std::nullopt;
    }
    conditions.emplace_back(std::move(condition_name), seconds, save_dc,
                            source_id, static_cast<Ability>(save_ability));
  }
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Command{
      UpdateTokenCombat{.id = id, .conditions = std::move(conditions)}};
}
}  // namespace

auto EncodeCommand(const Command& command) -> std::vector<std::uint8_t> {
  ByteWriter writer;
  std::visit(
      [&writer](const auto& cmd) -> void {
        using T = std::decay_t<decltype(cmd)>;
        if constexpr (std::is_same_v<T, MoveToken>) {
          writer.U8(kCommandMoveToken);
          writer.U32(cmd.id);
          writer.I32(cmd.target.x);
          writer.I32(cmd.target.y);
          std::uint8_t flags = 0;
          if (cmd.crawl) {
            flags |= 0x1U;
          }
          if (cmd.jump) {
            flags |= 0x2U;
          }
          writer.U8(flags);
        } else if constexpr (std::is_same_v<T, Say>) {
          writer.U8(kCommandSay);
          writer.String(cmd.text);
        } else if constexpr (std::is_same_v<T, RollDice>) {
          writer.U8(kCommandRollDice);
          writer.U32(static_cast<std::uint32_t>(cmd.count));
          writer.U32(static_cast<std::uint32_t>(cmd.sides));
        } else if constexpr (std::is_same_v<T, RollExpression>) {
          writer.U8(kCommandRollExpression);
          writer.String(cmd.expression);
          writer.String(cmd.label);
        } else if constexpr (std::is_same_v<T, AddToken>) {
          writer.U8(kCommandAddToken);
          writer.String(cmd.name);
          writer.I32(cmd.cell.x);
          writer.I32(cmd.cell.y);
          writer.String(cmd.owner);
          writer.U8(static_cast<std::uint8_t>(cmd.kind));
          writer.I32(cmd.max_hp);
          writer.I32(cmd.ac);
          writer.I32(cmd.speed);
          writer.String(cmd.notes);
          writer.I32(cmd.attack_bonus);
          writer.I32(cmd.save_bonus);
          writer.String(cmd.damage);
          writer.I32(cmd.attack_range);
          writer.U32(cmd.resist);
          writer.U32(cmd.vulnerable);
          writer.U32(cmd.immune);
          writer.I32(cmd.hit_die);
          writer.I32(cmd.con_modifier);
          writer.I32(cmd.hit_dice_count);
          writer.U8(cmd.auto_hp ? 1 : 0);
        } else if constexpr (std::is_same_v<T, RemoveToken>) {
          writer.U8(kCommandRemoveToken);
          writer.U32(cmd.id);
        } else if constexpr (std::is_same_v<T, SetTokenHp>) {
          writer.U8(kCommandSetTokenHp);
          writer.U32(cmd.id);
          writer.I32(cmd.hp);
        } else if constexpr (std::is_same_v<T, SetInitiative>) {
          writer.U8(kCommandSetInitiative);
          writer.U32(cmd.id);
          writer.I32(cmd.value);
        } else if constexpr (std::is_same_v<T, ClaimToken>) {
          writer.U8(kCommandClaimToken);
          writer.U32(cmd.id);
        } else if constexpr (std::is_same_v<T, ReleaseToken>) {
          writer.U8(kCommandReleaseToken);
          writer.U32(cmd.id);
        } else if constexpr (std::is_same_v<T, SetTokenOwner>) {
          writer.U8(kCommandSetTokenOwner);
          writer.U32(cmd.id);
          writer.String(cmd.owner);
        } else if constexpr (std::is_same_v<T, RenameToken>) {
          writer.U8(kCommandRenameToken);
          writer.U32(cmd.id);
          writer.String(cmd.name);
        } else if constexpr (std::is_same_v<T, SetTokenMaxHp>) {
          writer.U8(kCommandSetTokenMaxHp);
          writer.U32(cmd.id);
          writer.I32(cmd.max_hp);
        } else if constexpr (std::is_same_v<T, SetTokenColor>) {
          writer.U8(kCommandSetTokenColor);
          writer.U32(cmd.id);
          writer.U32(cmd.color);
        } else if constexpr (std::is_same_v<T, UpdateTokenSheet>) {
          writer.U8(kCommandUpdateTokenSheet);
          writer.U32(cmd.id);
          writer.I32(cmd.ac);
          writer.I32(cmd.speed);
          writer.String(cmd.notes);
          writer.I32(cmd.attack_bonus);
          writer.I32(cmd.save_bonus);
          writer.I32(cmd.initiative_bonus);
          writer.String(cmd.damage);
          writer.I32(cmd.temp_hp);
          writer.I32(cmd.hit_die);
          writer.I32(cmd.con_modifier);
          writer.I32(cmd.attack_range);
          writer.U32(cmd.resist);
          writer.U32(cmd.vulnerable);
          writer.U32(cmd.immune);
          writer.I32(cmd.swim_speed);
          writer.I32(cmd.climb_speed);
          writer.I32(cmd.darkvision_cells);
          writer.I32(cmd.max_hp);
          writer.U8(cmd.auto_hp ? 1 : 0);
          writer.I32(cmd.hit_dice_count);
          writer.I32(cmd.skill_bonus);
          writer.U32(cmd.skill_proficiency);
          writer.I32(cmd.abilities.strength);
          writer.I32(cmd.abilities.dexterity);
          writer.I32(cmd.abilities.constitution);
          writer.I32(cmd.abilities.intelligence);
          writer.I32(cmd.abilities.wisdom);
          writer.I32(cmd.abilities.charisma);
          writer.U8(cmd.ability_mode ? 1 : 0);
          writer.U32(cmd.save_proficiency);
        } else if constexpr (std::is_same_v<T, SetTokenLight>) {
          writer.U8(kCommandSetTokenLight);
          writer.U32(cmd.id);
          writer.I32(cmd.bright_cells);
          writer.I32(cmd.dim_cells);
        } else if constexpr (std::is_same_v<T, UpdateTokenCombat>) {
          writer.U8(kCommandUpdateTokenCombat);
          writer.U32(cmd.id);
          writer.U32(static_cast<std::uint32_t>(cmd.conditions.size()));
          for (const Condition& condition : cmd.conditions) {
            writer.String(condition.name);
            writer.I32(condition.seconds);
            writer.I32(condition.save_dc);
            writer.U32(condition.source_id);
            writer.U8(static_cast<std::uint8_t>(condition.save_ability));
          }
        } else if constexpr (std::is_same_v<T, StartEncounter>) {
          writer.U8(kCommandStartEncounter);
        } else if constexpr (std::is_same_v<T, EndEncounter>) {
          writer.U8(kCommandEndEncounter);
        } else if constexpr (std::is_same_v<T, NextTurn>) {
          writer.U8(kCommandNextTurn);
        } else if constexpr (std::is_same_v<T, SetEncounterComposition>) {
          writer.U8(kCommandSetEncounterComposition);
          writer.U32(cmd.id);
          writer.U8(cmd.joined ? 1 : 0);
        } else if constexpr (std::is_same_v<T, SetAoe>) {
          writer.U8(kCommandSetAoe);
          WriteAoe(writer, cmd.aoe);
        } else if constexpr (std::is_same_v<T, DamageToken>) {
          writer.U8(kCommandDamageToken);
          writer.U32(cmd.id);
          writer.I32(cmd.amount);
          writer.U8(static_cast<std::uint8_t>(cmd.damage_type));
        } else if constexpr (std::is_same_v<T, HealToken>) {
          writer.U8(kCommandHealToken);
          writer.U32(cmd.id);
          writer.I32(cmd.amount);
        } else if constexpr (std::is_same_v<T, RestParty>) {
          writer.U8(kCommandRestParty);
          writer.U8(cmd.long_rest ? 1 : 0);
          writer.I32(cmd.hit_dice);
        } else if constexpr (std::is_same_v<T, FallToken>) {
          writer.U8(kCommandFallToken);
          writer.U32(cmd.id);
          writer.I32(cmd.feet);
        } else if constexpr (std::is_same_v<T, AdvanceTime>) {
          writer.U8(kCommandAdvanceTime);
          writer.I32(cmd.seconds);
        } else if constexpr (std::is_same_v<T, AoeDamage>) {
          writer.U8(kCommandAoeDamage);
          writer.String(cmd.expression);
          writer.I32(cmd.save_dc);
          writer.U8(static_cast<std::uint8_t>(cmd.damage_type));
        } else if constexpr (std::is_same_v<T, DeathSave>) {
          writer.U8(kCommandDeathSave);
          writer.U32(cmd.id);
        } else if constexpr (std::is_same_v<T, Stabilize>) {
          writer.U8(kCommandStabilize);
          writer.U32(cmd.id);
        } else if constexpr (std::is_same_v<T, AttackToken>) {
          writer.U8(kCommandAttackToken);
          writer.U32(cmd.attacker);
          writer.U32(cmd.target);
          std::uint8_t flags = 0;
          if (cmd.advantage) {
            flags |= 0x1U;
          }
          if (cmd.disadvantage) {
            flags |= 0x2U;
          }
          if (cmd.reaction) {
            flags |= 0x4U;
          }
          if (cmd.knockout) {
            flags |= 0x8U;
          }
          writer.U8(flags);
        } else if constexpr (std::is_same_v<T, UseTurnAction>) {
          writer.U8(kCommandUseTurnAction);
          writer.U32(cmd.id);
          writer.U8(static_cast<std::uint8_t>(cmd.kind));
          writer.U32(cmd.target);
          writer.I32(cmd.dc);
        } else if constexpr (std::is_same_v<T, SkillCheck>) {
          writer.U8(kCommandSkillCheck);
          writer.U32(cmd.id);
          writer.U8(static_cast<std::uint8_t>(cmd.skill));
          writer.I32(cmd.dc);
        } else if constexpr (std::is_same_v<T, PingAt>) {
          writer.U8(kCommandPing);
          writer.I32(cmd.cell.x);
          writer.I32(cmd.cell.y);
        } else if constexpr (std::is_same_v<T, SetMapBackground>) {
          writer.U8(kCommandSetMapBackground);
          WriteMapBackground(writer, cmd.background);
        } else if constexpr (std::is_same_v<T, SetTokenPortrait>) {
          writer.U8(kCommandSetTokenPortrait);
          writer.U32(cmd.id);
          writer.String(cmd.portrait);
        } else if constexpr (std::is_same_v<T, RevealArea>) {
          writer.U8(kCommandRevealArea);
          writer.I32(cmd.cell.x);
          writer.I32(cmd.cell.y);
          writer.U32(static_cast<std::uint32_t>(cmd.radius));
        } else if constexpr (std::is_same_v<T, HideArea>) {
          writer.U8(kCommandHideArea);
          writer.I32(cmd.cell.x);
          writer.I32(cmd.cell.y);
          writer.U32(static_cast<std::uint32_t>(cmd.radius));
        } else if constexpr (std::is_same_v<T, ClearRevealed>) {
          writer.U8(kCommandClearRevealed);
        } else if constexpr (std::is_same_v<T, AwardXp>) {
          writer.U8(kCommandAwardXp);
          writer.U32(cmd.id);
          writer.I32(cmd.amount);
          writer.U8(cmd.party ? 1 : 0);
        } else if constexpr (std::is_same_v<T, EquipWeapon>) {
          writer.U8(kCommandEquipWeapon);
          writer.U32(cmd.id);
          writer.String(cmd.item_id);
        } else if constexpr (std::is_same_v<T, SetArmor>) {
          writer.U8(kCommandSetArmor);
          writer.U32(cmd.id);
          writer.String(cmd.item_id);
          writer.U8(cmd.shield ? 1 : 0);
        } else if constexpr (std::is_same_v<T, SetShield>) {
          writer.U8(kCommandSetShield);
          writer.U32(cmd.id);
          writer.U8(cmd.on ? 1 : 0);
        } else if constexpr (std::is_same_v<T, SelectAttack>) {
          writer.U8(kCommandSelectAttack);
          writer.U32(cmd.id);
          writer.I32(cmd.index);
        } else if constexpr (std::is_same_v<T, AddSpell>) {
          writer.U8(kCommandAddSpell);
          writer.U32(cmd.id);
          writer.String(cmd.spell_id);
        } else if constexpr (std::is_same_v<T, CastSpell>) {
          writer.U8(kCommandCastSpell);
          writer.U32(cmd.token);
          writer.I32(cmd.spell_index);
          writer.U8(static_cast<std::uint8_t>(cmd.slot_level));
          writer.String(cmd.spell_id);
          writer.U32(cmd.target);
          writer.I32(cmd.cell.x);
          writer.I32(cmd.cell.y);
        } else if constexpr (std::is_same_v<T, SetInspiration>) {
          writer.U8(kCommandSetInspiration);
          writer.U32(cmd.id);
          writer.U8(cmd.on ? 1 : 0);
        } else if constexpr (std::is_same_v<T, SpendInspiration>) {
          writer.U8(kCommandSpendInspiration);
          writer.U32(cmd.id);
        }
      },
      command);
  return writer.Data();
}

auto DecodeCommand(const std::uint8_t* data, std::size_t size)
    -> std::optional<Command> {
  ByteReader reader(data, size);
  std::uint8_t kind = 0;
  if (!reader.U8(kind)) {
    return std::nullopt;
  }
  switch (kind) {
    case kCommandMoveToken:
      return DecodeMoveCommand(reader);
    case kCommandSay:
      return DecodeSayCommand(reader);
    case kCommandRollDice:
      return DecodeRollCommand(reader);
    case kCommandRollExpression:
      return DecodeRollExpressionCommand(reader);
    case kCommandAddToken:
      return DecodeAddCommand(reader);
    case kCommandRemoveToken:
      return DecodeRemoveCommand(reader);
    case kCommandSetTokenHp:
      return DecodeSetHpCommand(reader);
    case kCommandSetInitiative:
      return DecodeSetInitiativeCommand(reader);
    case kCommandClaimToken:
      return DecodeClaimTokenCommand(reader);
    case kCommandReleaseToken:
      return DecodeReleaseTokenCommand(reader);
    case kCommandSetTokenOwner:
      return DecodeSetTokenOwnerCommand(reader);
    case kCommandRenameToken:
      return DecodeRenameTokenCommand(reader);
    case kCommandSetTokenMaxHp:
      return DecodeSetTokenMaxHpCommand(reader);
    case kCommandSetTokenColor:
      return DecodeSetTokenColorCommand(reader);
    case kCommandSetTokenLight:
      return DecodeSetTokenLightCommand(reader);
    case kCommandUpdateTokenSheet:
      return DecodeUpdateTokenSheetCommand(reader);
    case kCommandUpdateTokenCombat:
      return DecodeUpdateTokenCombatCommand(reader);
    case kCommandStartEncounter:
      return DecodeStartEncounterCommand(reader);
    case kCommandEndEncounter:
      return DecodeEndEncounterCommand(reader);
    case kCommandNextTurn:
      return DecodeNextTurnCommand(reader);
    case kCommandSetEncounterComposition:
      return DecodeSetEncounterCompositionCommand(reader);
    case kCommandSetAoe:
      return DecodeSetAoeCommand(reader);
    case kCommandDamageToken:
      return DecodeDamageCommand(reader);
    case kCommandHealToken:
      return DecodeHealCommand(reader);
    case kCommandRestParty:
      return DecodeRestCommand(reader);
    case kCommandFallToken:
      return DecodeFallCommand(reader);
    case kCommandAdvanceTime:
      return DecodeAdvanceTimeCommand(reader);
    case kCommandAoeDamage:
      return DecodeAoeDamageCommand(reader);
    case kCommandDeathSave:
      return DecodeDeathSaveCommand(reader);
    case kCommandStabilize:
      return DecodeStabilizeCommand(reader);
    case kCommandAttackToken:
      return DecodeAttackCommand(reader);
    case kCommandPing:
      return DecodePingCommand(reader);
    case kCommandSetMapBackground:
      return DecodeSetMapBackgroundCommand(reader);
    case kCommandSetTokenPortrait:
      return DecodeSetTokenPortraitCommand(reader);
    case kCommandRevealArea:
      return DecodeRevealAreaCommand(reader);
    case kCommandHideArea:
      return DecodeHideAreaCommand(reader);
    case kCommandClearRevealed:
      return DecodeClearRevealedCommand(reader);
    case kCommandAwardXp:
      return DecodeAwardXpCommand(reader);
    case kCommandUseTurnAction:
      return DecodeUseTurnActionCommand(reader);
    case kCommandSkillCheck:
      return DecodeSkillCheckCommand(reader);
    case kCommandEquipWeapon:
      return DecodeEquipWeaponCommand(reader);
    case kCommandSetArmor:
      return DecodeSetArmorCommand(reader);
    case kCommandSetShield:
      return DecodeSetShieldCommand(reader);
    case kCommandSelectAttack:
      return DecodeSelectAttackCommand(reader);
    case kCommandAddSpell:
      return DecodeAddSpellCommand(reader);
    case kCommandCastSpell:
      return DecodeCastSpellCommand(reader);
    case kCommandSetInspiration:
      return DecodeSetInspirationCommand(reader);
    case kCommandSpendInspiration:
      return DecodeSpendInspirationCommand(reader);
    default:
      return std::nullopt;
  }
}

}  // namespace dnd
