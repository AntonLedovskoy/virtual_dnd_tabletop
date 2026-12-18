#include "core/serialization.h"

#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

#include "core/byte_io.h"
#include "core/conditions.h"
#include "core/levels.h"
#include "core/map_background.h"
#include "core/movement.h"
#include "core/skills.h"
#include "core/spell.h"

namespace dnd {
namespace {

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

constexpr std::uint8_t kEventTokenMoved = 1;
constexpr std::uint8_t kEventViewUpdated = 2;
constexpr std::uint8_t kEventLogLineAdded = 3;
constexpr std::uint8_t kEventTokenAdded = 4;
constexpr std::uint8_t kEventTokenRemoved = 5;
constexpr std::uint8_t kEventTokenUpdated = 6;
constexpr std::uint8_t kEventEncounterUpdated = 7;
constexpr std::uint8_t kEventAoeUpdated = 8;
constexpr std::uint8_t kEventPingMarker = 9;
constexpr std::uint8_t kEventMapBackgroundUpdated = 10;
constexpr std::uint8_t kEventRevealedUpdated = 11;
constexpr std::uint8_t kEventFogChanged = 12;

// Запись профиля заклинания из книги токена (сохранение 38): уровень, школа,
// время сотворения, дистанция, площадь, урон и усиление, флаги, свет и
// затемнение эффекта. Порядок фиксирован — ReadSpellProfile читает так же.
auto WriteSpellProfile(ByteWriter& writer, const SpellProfile& profile,
                       const SnapshotFormat& format) -> void {
  (void)format;
  writer.String(profile.name);
  writer.U8(static_cast<std::uint8_t>(profile.level));
  writer.U8(static_cast<std::uint8_t>(profile.school));
  writer.U8(static_cast<std::uint8_t>(profile.cast_time));
  writer.I32(profile.range_cells);
  writer.U8(static_cast<std::uint8_t>(profile.area));
  writer.I32(profile.area_size_cells);
  writer.I32(profile.area_width_cells);
  writer.String(profile.damage);
  for (int slot = 1; slot <= kMaxSpellLevel; ++slot) {
    writer.String(profile.scaling[static_cast<std::size_t>(slot - 1)]);
  }
  writer.U8(profile.healing ? 1 : 0);
  writer.U8(static_cast<std::uint8_t>(profile.damage_type));
  writer.U8(profile.attack_roll ? 1 : 0);
  writer.U8(static_cast<std::uint8_t>(profile.save_ability));
  writer.I32(profile.save_dc);
  writer.U8(profile.half_on_save ? 1 : 0);
  writer.String(profile.conditions);
  writer.I32(profile.duration_seconds);
  writer.U8(profile.concentration ? 1 : 0);
  writer.U8(profile.self_only ? 1 : 0);
  writer.U8(profile.cantrip ? 1 : 0);
  writer.U8(profile.light_override);
  writer.U8(static_cast<std::uint8_t>(profile.effect_obscurement));
  writer.String(profile.notes);
}

auto ReadSpellProfile(ByteReader& reader, SpellProfile& profile,
                      const SnapshotFormat& format) -> bool {
  (void)format;
  std::string name;
  std::uint8_t level = 0;
  std::uint8_t school = 0;
  std::uint8_t cast_time = 0;
  std::int32_t range_cells = 0;
  std::uint8_t area = 0;
  std::int32_t area_size_cells = 0;
  std::int32_t area_width_cells = 1;
  std::string damage;
  std::array<std::string, kMaxSpellLevel> scaling;
  std::uint8_t healing = 0;
  std::uint8_t damage_type = 0;
  std::uint8_t attack_roll = 0;
  std::uint8_t save_ability = 0;
  std::int32_t save_dc = 0;
  std::uint8_t half_on_save = 0;
  std::string conditions;
  std::int32_t duration_seconds = 0;
  std::uint8_t concentration = 0;
  std::uint8_t self_only = 0;
  std::uint8_t cantrip = 0;
  std::uint8_t light_override = 0;
  std::uint8_t effect_obscurement = 0;
  std::string notes;
  if (!reader.String(name, kMaxSpellNameBytes) || !reader.U8(level) ||
      !reader.U8(school) || !reader.U8(cast_time) || !reader.I32(range_cells) ||
      !reader.U8(area) || !reader.I32(area_size_cells) ||
      !reader.I32(area_width_cells) ||
      !reader.String(damage, kMaxSpellDamageLength)) {
    return false;
  }
  for (int slot = 1; slot <= kMaxSpellLevel; ++slot) {
    if (!reader.String(scaling[static_cast<std::size_t>(slot - 1)],
                       kMaxSpellDamageLength)) {
      return false;
    }
  }
  if (!reader.U8(healing) || !reader.U8(damage_type) ||
      !reader.U8(attack_roll) || !reader.U8(save_ability) ||
      !reader.I32(save_dc) || !reader.U8(half_on_save) ||
      !reader.String(conditions, kMaxSpellNotesLength) ||
      !reader.I32(duration_seconds) || !reader.U8(concentration) ||
      !reader.U8(self_only) || !reader.U8(cantrip) ||
      !reader.U8(light_override) || !reader.U8(effect_obscurement) ||
      !reader.String(notes, kMaxSpellNotesLength)) {
    return false;
  }
  if (level > kMaxSpellLevel || !IsValidSpellSchool(school) ||
      !IsValidCastTime(cast_time) || range_cells < 0 ||
      range_cells > kMaxLightCells || !IsValidSpellArea(area) ||
      area_size_cells < 0 || area_size_cells > kMaxAoeRadius ||
      area_width_cells < 1 || area_width_cells > kMaxAoeWidth ||
      damage_type >= kDamageTypeCount || save_ability >= kAbilityCount ||
      save_dc < 0 || save_dc > kMaxSaveDc || duration_seconds < 0 ||
      duration_seconds > kMaxConditionSeconds || light_override > 3 ||
      effect_obscurement > static_cast<std::uint8_t>(Obscurement::kHeavy)) {
    return false;
  }
  profile.name = std::move(name);
  profile.level = level;
  profile.school = static_cast<SpellSchool>(school);
  profile.cast_time = static_cast<CastTimeKind>(cast_time);
  profile.range_cells = range_cells;
  profile.area = static_cast<SpellAreaKind>(area);
  profile.area_size_cells = area_size_cells;
  profile.area_width_cells = area_width_cells;
  profile.damage = std::move(damage);
  profile.scaling = std::move(scaling);
  profile.healing = healing != 0;
  profile.damage_type = static_cast<DamageType>(damage_type);
  profile.attack_roll = attack_roll != 0;
  profile.save_ability = static_cast<Ability>(save_ability);
  profile.save_dc = save_dc;
  profile.half_on_save = half_on_save != 0;
  profile.conditions = std::move(conditions);
  profile.duration_seconds = duration_seconds;
  profile.concentration = concentration != 0;
  profile.self_only = self_only != 0;
  profile.cantrip = cantrip != 0;
  profile.light_override = light_override;
  profile.effect_obscurement = static_cast<Obscurement>(effect_obscurement);
  profile.notes = std::move(notes);
  return true;
}

auto WriteToken(ByteWriter& writer, const Token& token,
                const SnapshotFormat& format) -> void {
  writer.U32(token.id);
  writer.String(token.name);
  writer.String(token.owner);
  writer.I32(token.hp);
  writer.I32(token.max_hp);
  writer.I32(token.temp_hp);
  writer.I32(token.initiative);
  writer.I32(token.ac);
  writer.I32(token.speed);
  writer.U8(static_cast<std::uint8_t>(token.kind));
  writer.U32(token.color);
  writer.I32(token.cell.x);
  writer.I32(token.cell.y);
  writer.String(token.notes);
  writer.I32(token.attack_bonus);
  writer.I32(token.save_bonus);
  writer.I32(token.initiative_bonus);
  writer.String(token.damage);
  writer.U32(static_cast<std::uint32_t>(token.conditions.size()));
  for (const Condition& condition : token.conditions) {
    writer.String(condition.name);
    writer.I32(condition.seconds);
    writer.I32(condition.save_dc);
    if (format.has_condition_source) {
      writer.U32(condition.source_id);
    }
    // Характеристика спасброска состояния появилась в сохранении 36; старые
    // файлы читаются как Телосложение.
    if (format.has_abilities) {
      writer.U8(static_cast<std::uint8_t>(condition.save_ability));
    }
  }
  writer.I32(token.movement_used);
  writer.I32(token.diagonal_parity);
  writer.I32(token.death_save_successes);
  writer.I32(token.death_save_failures);
  writer.String(token.portrait);
  writer.I32(token.xp);
  writer.I32(token.hit_die);
  writer.I32(token.con_modifier);
  writer.I32(token.hit_dice_spent);
  // Экономика хода появилась в сохранении 28, защиты и дистанция — в 29.
  if (format.has_turn_economy) {
    writer.U8(token.action_used ? 1 : 0);
    writer.U8(token.bonus_action_used ? 1 : 0);
    writer.U8(token.reaction_used ? 1 : 0);
    writer.I32(token.movement_bonus);
    writer.U8(token.disengaged ? 1 : 0);
    writer.U8(token.dodging ? 1 : 0);
  }
  if (format.has_damage_profile) {
    writer.U32(token.resist);
    writer.U32(token.vulnerable);
    writer.U32(token.immune);
    writer.I32(token.attack_range);
  }
  if (format.has_cell_props) {
    writer.I32(token.swim_speed);
    writer.I32(token.climb_speed);
    writer.U32(static_cast<std::uint32_t>(token.hazards_done.size()));
    for (const std::uint8_t hazard : token.hazards_done) {
      writer.U8(hazard);
    }
  }
  if (format.has_vision) {
    writer.I32(token.darkvision_cells);
    writer.I32(token.light_bright_cells);
    writer.I32(token.light_dim_cells);
  }
  if (format.has_auto_hp) {
    writer.U8(token.auto_hp ? 1 : 0);
    writer.I32(token.hit_dice_count);
  }
  // Проверки способностей, скрытность и «Помощь» появились в сохранении 34.
  if (format.has_skills) {
    writer.I32(token.skill_bonus);
    writer.U32(token.skill_proficiency);
    writer.U8(token.helped ? 1 : 0);
    writer.U8(token.readied ? 1 : 0);
    writer.U8(token.hidden ? 1 : 0);
    writer.I32(token.stealth_total);
  }
  if (format.has_abilities) {
    writer.I32(token.abilities.strength);
    writer.I32(token.abilities.dexterity);
    writer.I32(token.abilities.constitution);
    writer.I32(token.abilities.intelligence);
    writer.I32(token.abilities.wisdom);
    writer.I32(token.abilities.charisma);
    writer.U8(token.ability_mode ? 1 : 0);
    writer.U32(token.save_proficiency);
  }
  // Снаряжение появилось в сохранении 37: копии профилей, инвентарь и груз.
  if (format.has_equipment) {
    writer.U8(static_cast<std::uint8_t>(token.attacks.size()));
    for (const AttackProfile& attack : token.attacks) {
      writer.String(attack.name);
      writer.U8(static_cast<std::uint8_t>(attack.ability));
      writer.String(attack.damage);
      writer.U8(static_cast<std::uint8_t>(attack.damage_type));
      writer.I32(attack.reach_cells);
      writer.I32(attack.normal_range_cells);
      writer.I32(attack.long_range_cells);
      writer.U32(attack.properties);
      writer.I32(attack.weight_lb);
    }
    writer.I32(token.attack_index);
    writer.String(token.armor.name);
    writer.I32(token.armor.ac_base);
    writer.I32(token.armor.dex_cap);
    writer.I32(token.armor.strength_req);
    writer.U8(token.armor.stealth_disadvantage ? 1 : 0);
    writer.U8(token.armor.shield ? 1 : 0);
    writer.I32(token.armor.weight_lb);
    writer.U8(token.shield ? 1 : 0);
    writer.U8(token.auto_ac ? 1 : 0);
    writer.U8(static_cast<std::uint8_t>(token.items.size()));
    for (const ItemEntry& item : token.items) {
      writer.String(item.name);
      writer.I32(item.quantity);
      writer.I32(item.weight_lb);
    }
    writer.I32(token.ammo);
    writer.I32(token.ammo_spent);
    writer.U8(token.equip_used ? 1 : 0);
    writer.U8(token.loading_used ? 1 : 0);
  }
  // Книга заклинаний, ячейки и характеристика колдовства — сохранение 38.
  if (format.has_spells) {
    writer.U32(static_cast<std::uint32_t>(token.spells.size()));
    for (const SpellProfile& spell : token.spells) {
      WriteSpellProfile(writer, spell, format);
    }
    for (int slot = 0; slot < kMaxSpellSlots; ++slot) {
      writer.I32(token.slots_max[static_cast<std::size_t>(slot)]);
      writer.I32(token.slots_used[static_cast<std::size_t>(slot)]);
    }
    writer.U8(static_cast<std::uint8_t>(token.casting_ability));
  }
}

auto ReadToken(ByteReader& reader, Token& token, const SnapshotFormat& format)
    -> bool {
  std::uint32_t id = 0;
  std::string name;
  std::string owner;
  std::int32_t hp = 0;
  std::int32_t max_hp = 0;
  std::int32_t temp_hp = 0;
  std::int32_t initiative = 0;
  std::int32_t ac = 10;
  std::int32_t speed = 9;
  std::uint8_t kind = 0;
  std::uint32_t color = 0;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::string notes;
  std::int32_t attack_bonus = 0;
  std::int32_t save_bonus = 0;
  std::int32_t initiative_bonus = 0;
  std::string damage;
  std::uint32_t condition_count = 0;
  std::vector<Condition> conditions;
  std::int32_t movement_used = 0;
  std::int32_t diagonal_parity = 0;
  std::int32_t death_successes = 0;
  std::int32_t death_failures = 0;
  std::string portrait;
  std::int32_t xp = 0;
  std::int32_t hit_die = 8;
  std::int32_t con_modifier = 0;
  std::int32_t hit_dice_spent = 0;
  std::uint8_t action_used = 0;
  std::uint8_t bonus_action_used = 0;
  std::uint8_t reaction_used = 0;
  std::int32_t movement_bonus = 0;
  std::uint8_t disengaged = 0;
  std::uint8_t dodging = 0;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
  std::int32_t attack_range = 0;
  std::int32_t swim_speed = 0;
  std::int32_t climb_speed = 0;
  std::uint32_t hazards_done_count = 0;
  std::vector<std::uint8_t> hazards_done;
  std::int32_t darkvision_cells = 0;
  std::int32_t light_bright_cells = 0;
  std::int32_t light_dim_cells = 0;
  std::uint8_t auto_hp = 0;
  std::int32_t hit_dice_count = 0;
  std::int32_t skill_bonus = 0;
  std::uint32_t skill_proficiency = 0;
  std::uint8_t helped = 0;
  std::uint8_t readied = 0;
  std::uint8_t hidden = 0;
  std::int32_t stealth_total = 0;
  std::int32_t strength = kDefaultAbilityScore;
  std::int32_t dexterity = kDefaultAbilityScore;
  std::int32_t constitution = kDefaultAbilityScore;
  std::int32_t intelligence = kDefaultAbilityScore;
  std::int32_t wisdom = kDefaultAbilityScore;
  std::int32_t charisma = kDefaultAbilityScore;
  std::uint8_t ability_mode = 0;
  std::uint32_t save_proficiency = 0;
  std::uint8_t attack_count = 0;
  std::vector<AttackProfile> attacks;
  std::int32_t attack_index = 0;
  std::string armor_name;
  std::int32_t armor_ac_base = 10;
  std::int32_t armor_dex_cap = -1;
  std::int32_t armor_strength_req = 0;
  std::uint8_t armor_stealth = 0;
  std::uint8_t armor_shield = 0;
  std::int32_t armor_weight = 0;
  std::uint8_t has_shield = 0;
  std::uint8_t auto_ac = 0;
  std::uint8_t item_count = 0;
  std::vector<ItemEntry> items;
  std::int32_t ammo = 0;
  std::int32_t ammo_spent = 0;
  std::uint8_t equip_used = 0;
  std::uint8_t loading_used = 0;
  std::vector<SpellProfile> spells;
  std::array<int, kMaxSpellSlots> slots_max{};
  std::array<int, kMaxSpellSlots> slots_used{};
  auto casting_ability = static_cast<std::uint8_t>(Ability::kIntelligence);
  if (!reader.U32(id) || !reader.String(name, kMaxNameLength) ||
      !reader.String(owner, kMaxNameLength) || !reader.I32(hp) ||
      !reader.I32(max_hp) || !reader.I32(temp_hp) || !reader.I32(initiative) ||
      !reader.I32(ac) || !reader.I32(speed) || !reader.U8(kind) ||
      !reader.U32(color) || !reader.I32(x) || !reader.I32(y) ||
      !reader.String(notes, kMaxNotes) || !reader.I32(attack_bonus) ||
      !reader.I32(save_bonus) || !reader.I32(initiative_bonus) ||
      !reader.String(damage, kMaxNotes) || !reader.U32(condition_count) ||
      condition_count > kMaxConditions) {
    return false;
  }
  conditions.reserve(condition_count);
  for (std::uint32_t i = 0; i < condition_count; ++i) {
    std::string condition_name;
    std::int32_t seconds = 0;
    std::int32_t save_dc = 0;
    std::uint32_t source_id = 0;
    auto save_ability = static_cast<std::uint8_t>(Ability::kConstitution);
    if (!reader.String(condition_name, kMaxConditionLength) ||
        !reader.I32(seconds) || seconds < 0 || seconds > kMaxConditionSeconds ||
        !reader.I32(save_dc) || save_dc < 0 || save_dc > kMaxSaveDc) {
      return false;
    }
    if (format.has_condition_source && !reader.U32(source_id)) {
      return false;
    }
    if (format.has_abilities &&
        (!reader.U8(save_ability) || save_ability >= kAbilityCount)) {
      return false;
    }
    conditions.emplace_back(std::move(condition_name), seconds, save_dc,
                            source_id, static_cast<Ability>(save_ability));
  }
  if (!reader.I32(movement_used) || !reader.I32(diagonal_parity) ||
      !reader.I32(death_successes) || !reader.I32(death_failures) ||
      !reader.String(portrait, kMaxImageNameLength) || !reader.I32(xp) ||
      !reader.I32(hit_die) || !reader.I32(con_modifier) ||
      !reader.I32(hit_dice_spent) || diagonal_parity < 0 ||
      diagonal_parity > 1 || death_successes < 0 || death_successes > 3 ||
      death_failures < 0 || death_failures > 3) {
    return false;
  }
  if (format.has_turn_economy &&
      (!reader.U8(action_used) || !reader.U8(bonus_action_used) ||
       !reader.U8(reaction_used) || !reader.I32(movement_bonus) ||
       !reader.U8(disengaged) || !reader.U8(dodging))) {
    return false;
  }
  if (format.has_damage_profile &&
      (!reader.U32(resist) || !reader.U32(vulnerable) || !reader.U32(immune) ||
       !reader.I32(attack_range))) {
    return false;
  }
  if (format.has_cell_props) {
    if (!reader.I32(swim_speed) || !reader.I32(climb_speed) ||
        !reader.U32(hazards_done_count) || hazards_done_count > kMaxHazards) {
      return false;
    }
    hazards_done.reserve(hazards_done_count);
    for (std::uint32_t i = 0; i < hazards_done_count; ++i) {
      std::uint8_t hazard = 0;
      if (!reader.U8(hazard) || hazard >= kMaxHazards) {
        return false;
      }
      hazards_done.push_back(hazard);
    }
  }
  if (format.has_vision &&
      (!reader.I32(darkvision_cells) || !reader.I32(light_bright_cells) ||
       !reader.I32(light_dim_cells))) {
    return false;
  }
  if (format.has_auto_hp &&
      (!reader.U8(auto_hp) || !reader.I32(hit_dice_count))) {
    return false;
  }
  if (format.has_skills &&
      (!reader.I32(skill_bonus) || !reader.U32(skill_proficiency) ||
       !reader.U8(helped) || !reader.U8(readied) || !reader.U8(hidden) ||
       !reader.I32(stealth_total))) {
    return false;
  }
  if (format.has_abilities &&
      (!reader.I32(strength) || !reader.I32(dexterity) ||
       !reader.I32(constitution) || !reader.I32(intelligence) ||
       !reader.I32(wisdom) || !reader.I32(charisma) ||
       !reader.U8(ability_mode) || !reader.U32(save_proficiency))) {
    return false;
  }
  if (format.has_equipment) {
    if (!reader.U8(attack_count) || attack_count > kMaxAttackProfiles) {
      return false;
    }
    attacks.reserve(attack_count);
    for (std::uint8_t i = 0; i < attack_count; ++i) {
      AttackProfile profile;
      std::uint8_t ability = 0;
      std::uint8_t damage_type = 0;
      std::uint32_t properties = 0;
      if (!reader.String(profile.name, kMaxItemNameBytes) ||
          !reader.U8(ability) ||
          !reader.String(profile.damage, kMaxWeaponDamageLength) ||
          !reader.U8(damage_type) || !reader.I32(profile.reach_cells) ||
          !reader.I32(profile.normal_range_cells) ||
          !reader.I32(profile.long_range_cells) || !reader.U32(properties) ||
          !reader.I32(profile.weight_lb)) {
        return false;
      }
      profile.ability = static_cast<WeaponAbility>(ability);
      profile.damage_type = static_cast<DamageType>(damage_type);
      profile.properties = static_cast<WeaponProperties>(properties);
      if (!IsValidAttackProfile(profile)) {
        return false;
      }
      attacks.push_back(std::move(profile));
    }
    if (!reader.I32(attack_index) ||
        !reader.String(armor_name, kMaxItemNameBytes) ||
        !reader.I32(armor_ac_base) || !reader.I32(armor_dex_cap) ||
        !reader.I32(armor_strength_req) || !reader.U8(armor_stealth) ||
        !reader.U8(armor_shield) || !reader.I32(armor_weight) ||
        !reader.U8(has_shield) || !reader.U8(auto_ac) ||
        !reader.U8(item_count) || item_count > kMaxInventoryItems) {
      return false;
    }
    items.reserve(item_count);
    for (std::uint8_t i = 0; i < item_count; ++i) {
      ItemEntry item;
      if (!reader.String(item.name, kMaxItemNameBytes) ||
          !reader.I32(item.quantity) || !reader.I32(item.weight_lb)) {
        return false;
      }
      if (item.quantity < 0 || item.quantity > 10000 || item.weight_lb < 0 ||
          item.weight_lb > kMaxItemWeightLb) {
        return false;
      }
      items.push_back(std::move(item));
    }
    if (!reader.I32(ammo) || !reader.I32(ammo_spent) ||
        !reader.U8(equip_used) || !reader.U8(loading_used)) {
      return false;
    }
    const int attack_total = static_cast<int>(attack_count);
    if (attack_index < 0 ||
        (attack_total == 0 ? attack_index != 0
                           : attack_index >= attack_total) ||
        !IsValidArmorProfile(
            ArmorProfile{.name = armor_name,
                         .ac_base = armor_ac_base,
                         .dex_cap = armor_dex_cap,
                         .strength_req = armor_strength_req,
                         .stealth_disadvantage = armor_stealth != 0,
                         .shield = armor_shield != 0,
                         .weight_lb = armor_weight}) ||
        armor_stealth > 1 || armor_shield > 1 || has_shield > 1 ||
        auto_ac > 1 || ammo < 0 || ammo > 10000 || ammo_spent < 0 ||
        ammo_spent > 10000 || equip_used > 1 || loading_used > 1) {
      return false;
    }
  }
  if (max_hp < 0 || max_hp > 1000000 || temp_hp < 0 || temp_hp > 1000 ||
      initiative < -1000000 || initiative > 1000000 || ac <= 0 || ac > 1000 ||
      speed < 0 || speed > 1000 || attack_bonus < -100 || attack_bonus > 100 ||
      save_bonus < -100 || save_bonus > 100 || initiative_bonus < -100 ||
      initiative_bonus > 100 || movement_used < 0 || movement_used > 1000 ||
      xp < 0 || xp > kMaxXp || !IsValidHitDie(hit_die) ||
      con_modifier < -kMaxConModifier || con_modifier > kMaxConModifier ||
      hit_dice_spent < 0 || hit_dice_spent > kMaxLevel || action_used > 1 ||
      bonus_action_used > 1 || reaction_used > 1 || movement_bonus < 0 ||
      movement_bonus > 1000 || disengaged > 1 || dodging > 1 ||
      kind > static_cast<std::uint8_t>(TokenKind::kMonster) ||
      (color & 0xFF000000U) != 0 ||
      (!portrait.empty() && !IsSafeImageName(portrait)) ||
      !IsValidDamageTypeBit(resist) || !IsValidDamageTypeBit(vulnerable) ||
      !IsValidDamageTypeBit(immune) || attack_range < 0 ||
      attack_range > 1000 || swim_speed < 0 || swim_speed > 1000 ||
      climb_speed < 0 || climb_speed > 1000 || darkvision_cells < 0 ||
      darkvision_cells > kMaxLightCells || light_bright_cells < 0 ||
      light_bright_cells > kMaxLightCells || light_dim_cells < 0 ||
      light_dim_cells > kMaxLightCells ||
      light_dim_cells < light_bright_cells || auto_hp > 1 ||
      hit_dice_count < 0 || hit_dice_count > 1000 || skill_bonus < -100 ||
      skill_bonus > 100 || !IsValidSkillMask(skill_proficiency) || helped > 1 ||
      readied > 1 || hidden > 1 || stealth_total < 0 || stealth_total > 1000 ||
      !IsValidAbilityScore(strength) || !IsValidAbilityScore(dexterity) ||
      !IsValidAbilityScore(constitution) ||
      !IsValidAbilityScore(intelligence) || !IsValidAbilityScore(wisdom) ||
      !IsValidAbilityScore(charisma) || ability_mode > 1 ||
      !IsValidSaveMask(save_proficiency)) {
    return false;
  }
  if (!std::is_sorted(hazards_done.begin(),  // NOLINT(modernize-use-ranges)
                      hazards_done.end()) ||  // NOLINT(modernize-use-ranges)
      std::adjacent_find(hazards_done.begin(),  // NOLINT(modernize-use-ranges)
                         hazards_done.end()) !=  // NOLINT(modernize-use-ranges)
          hazards_done.end()) {
    return false;
  }
  // Книга заклинаний, ячейки и характеристика колдовства — сохранение 38.
  // Старые файлы (has_spells из версии 37 и раньше) блока не содержат:
  // отсутствие байт читаем как пустую книгу, а не как битый файл.
  bool spells_exhausted = false;
  if (format.has_spells) {
    std::uint32_t spell_count = 0;
    if (reader.U32(spell_count) && spell_count <= kMaxSpellsPerToken) {
      spells.reserve(spell_count);
      for (std::uint32_t i = 0; i < spell_count; ++i) {
        SpellProfile profile;
        if (!ReadSpellProfile(reader, profile, format)) {
          return false;
        }
        spells.push_back(std::move(profile));
      }
      for (int slot = 0; slot < kMaxSpellSlots; ++slot) {
        if (!reader.I32(slots_max[static_cast<std::size_t>(slot)]) ||
            !reader.I32(slots_used[static_cast<std::size_t>(slot)])) {
          return false;
        }
      }
      std::uint8_t casting_ability_read = 0;
      if (!reader.U8(casting_ability_read) ||
          casting_ability_read >= static_cast<std::uint8_t>(kAbilityCount)) {
        return false;
      }
      casting_ability = casting_ability_read;
    } else {
      spells_exhausted = true;
    }
  }
  if (spells_exhausted) {
    spells.clear();
    slots_max.fill(0);
    slots_used.fill(0);
  }
  token = Token{
      .id = id,
      .name = std::move(name),
      .owner = std::move(owner),
      .hp = hp,
      .max_hp = max_hp,
      .temp_hp = temp_hp,
      .hit_die = hit_die,
      .con_modifier = con_modifier,
      .auto_hp = auto_hp != 0,
      .hit_dice_count = hit_dice_count,
      .hit_dice_spent = hit_dice_spent,
      .initiative = initiative,
      .ac = ac,
      .speed = speed,
      .swim_speed = swim_speed,
      .climb_speed = climb_speed,
      .darkvision_cells = darkvision_cells,
      .light_bright_cells = light_bright_cells,
      .light_dim_cells = light_dim_cells,
      .notes = std::move(notes),
      .attack_bonus = attack_bonus,
      .save_bonus = save_bonus,
      .initiative_bonus = initiative_bonus,
      .skill_bonus = skill_bonus,
      .skill_proficiency = skill_proficiency,
      .damage = std::move(damage),
      .resist = resist,
      .vulnerable = vulnerable,
      .immune = immune,
      .attack_range = attack_range,
      .conditions = std::move(conditions),
      .xp = xp,
      .movement_used = movement_used,
      .diagonal_parity = diagonal_parity,
      .death_save_successes = death_successes,
      .death_save_failures = death_failures,
      .kind = static_cast<TokenKind>(kind),
      .color = color,
      .portrait = std::move(portrait),
      .cell = Cell{.x = x, .y = y},
      .action_used = action_used != 0,
      .bonus_action_used = bonus_action_used != 0,
      .reaction_used = reaction_used != 0,
      .movement_bonus = movement_bonus,
      .disengaged = disengaged != 0,
      .dodging = dodging != 0,
      .helped = helped != 0,
      .readied = readied != 0,
      .hidden = hidden != 0,
      .stealth_total = stealth_total,
      .hazards_done = std::move(hazards_done),
      .abilities = AbilityScores{.strength = strength,
                                 .dexterity = dexterity,
                                 .constitution = constitution,
                                 .intelligence = intelligence,
                                 .wisdom = wisdom,
                                 .charisma = charisma},
      .save_proficiency = save_proficiency,
      .ability_mode = ability_mode != 0,
      .attacks = std::move(attacks),
      .attack_index = attack_index,
      .armor = ArmorProfile{.name = std::move(armor_name),
                            .ac_base = armor_ac_base,
                            .dex_cap = armor_dex_cap,
                            .strength_req = armor_strength_req,
                            .stealth_disadvantage = armor_stealth != 0,
                            .shield = armor_shield != 0,
                            .weight_lb = armor_weight},
      .shield = has_shield != 0,
      .auto_ac = auto_ac != 0,
      .items = std::move(items),
      .ammo = ammo,
      .ammo_spent = ammo_spent,
      .equip_used = equip_used != 0,
      .loading_used = loading_used != 0,
      .spells = std::move(spells),
      .casting_ability = static_cast<Ability>(casting_ability),
      .slots_max = slots_max,
      .slots_used = slots_used,
  };
  return true;
}

auto ReadPosition(ByteReader& reader, Cell& cell) -> bool {
  std::int32_t x = 0;
  std::int32_t y = 0;
  if (!reader.I32(x) || !reader.I32(y)) {
    return false;
  }
  cell = Cell{.x = x, .y = y};
  return true;
}

auto WriteEncounter(ByteWriter& writer, const Encounter& encounter) -> void {
  writer.U8(encounter.active ? 1 : 0);
  writer.I32(encounter.round);
  writer.U32(static_cast<std::uint32_t>(encounter.order.size()));
  for (const TokenId id : encounter.order) {
    writer.U32(id);
  }
  writer.U32(static_cast<std::uint32_t>(encounter.turn_index));
}

auto ReadEncounter(ByteReader& reader, Encounter& encounter) -> bool {
  std::uint8_t active = 0;
  std::int32_t round = 0;
  std::uint32_t count = 0;
  if (!reader.U8(active) || !reader.I32(round) || !reader.U32(count) ||
      count > kMaxTokens) {
    return false;
  }
  std::vector<TokenId> order;
  order.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint32_t id = 0;
    if (!reader.U32(id)) {
      return false;
    }
    order.push_back(id);
  }
  std::uint32_t turn_index = 0;
  if (!reader.U32(turn_index)) {
    return false;
  }
  if (round < 0 || turn_index > count) {
    return false;
  }
  if (count == 0 && active != 0) {
    return false;
  }
  if (count > 0 && turn_index >= count) {
    return false;
  }
  encounter = Encounter{
      .active = active != 0,
      .round = round,
      .order = std::move(order),
      .turn_index = turn_index,
  };
  return true;
}

auto WriteAoe(ByteWriter& writer, const AoeTemplate& aoe) -> void {
  writer.U8(static_cast<std::uint8_t>(aoe.shape));
  writer.I32(aoe.origin.x);
  writer.I32(aoe.origin.y);
  writer.I32(aoe.direction);
  writer.I32(aoe.radius);
  writer.I32(aoe.width);
}

auto ReadAoe(ByteReader& reader, AoeTemplate& aoe) -> bool {
  std::uint8_t shape = 0;
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t direction = 0;
  std::int32_t radius = 0;
  std::int32_t width = 0;
  if (!reader.U8(shape) || !reader.I32(x) || !reader.I32(y) ||
      !reader.I32(direction) || !reader.I32(radius) || !reader.I32(width)) {
    return false;
  }
  if (shape > static_cast<std::uint8_t>(AoeShape::kLine)) {
    return false;
  }
  const AoeTemplate decoded{
      .shape = static_cast<AoeShape>(shape),
      .origin = Cell{.x = x, .y = y},
      .direction = direction,
      .radius = radius,
      .width = width,
  };
  if (!IsValidAoe(decoded)) {
    return false;
  }
  aoe = decoded;
  return true;
}

auto DecodeSetAoeCommand(ByteReader& reader) -> std::optional<Command> {
  AoeTemplate aoe;
  if (!ReadAoe(reader, aoe) || !reader.Done()) {
    return std::nullopt;
  }
  return Command{SetAoe{.aoe = aoe}};
}

auto WriteMapBackground(ByteWriter& writer, const MapBackground& background)
    -> void {
  writer.String(background.image);
  writer.I32(background.opacity);
  writer.I32(background.scale);
}

auto ReadMapBackground(ByteReader& reader, MapBackground& background) -> bool {
  std::string image;
  std::int32_t opacity = 0;
  std::int32_t scale = 0;
  if (!reader.String(image, kMaxImageNameLength) || !reader.I32(opacity) ||
      !reader.I32(scale)) {
    return false;
  }
  const MapBackground decoded{
      .image = std::move(image),
      .opacity = opacity,
      .scale = scale,
  };
  if (!IsValidMapBackground(decoded)) {
    return false;
  }
  background = decoded;
  return true;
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
      (flags & ~0x7U) != 0 || (flags & 0x3U) == 0x3U || !reader.Done()) {
    return std::nullopt;
  }
  return Command{AttackToken{.attacker = attacker,
                             .target = target,
                             .advantage = (flags & 0x1U) != 0,
                             .disadvantage = (flags & 0x2U) != 0,
                             .reaction = (flags & 0x4U) != 0}};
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

auto DecodeAoeUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  AoeTemplate aoe;
  if (!ReadAoe(reader, aoe) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{AoeUpdated{.aoe = aoe}};
}

auto DecodePingMarkerEvent(ByteReader& reader) -> std::optional<Event> {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::string author;
  if (!reader.I32(x) || !reader.I32(y) ||
      !reader.String(author, kMaxNameLength) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{
      PingMarker{.cell = Cell{.x = x, .y = y}, .author = std::move(author)}};
}

auto DecodeMapBackgroundUpdatedEvent(ByteReader& reader)
    -> std::optional<Event> {
  MapBackground background;
  if (!ReadMapBackground(reader, background) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{MapBackgroundUpdated{.background = std::move(background)}};
}

auto DecodeRevealedUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<Cell> cells;
  cells.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Cell cell;
    if (!ReadPosition(reader, cell) || cell.x < 0 || cell.y < 0 ||
        std::cmp_greater_equal(cell.x, kMaxDimension) ||
        std::cmp_greater_equal(cell.y, kMaxDimension)) {
      return std::nullopt;
    }
    cells.push_back(cell);
  }
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Event{RevealedUpdated{.cells = std::move(cells)}};
}

auto DecodeFogChangedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<FogCell> cells;
  cells.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Cell cell;
    std::uint8_t flags = 0;
    std::uint8_t light = 0;
    if (!ReadPosition(reader, cell) || cell.x < 0 || cell.y < 0 ||
        std::cmp_greater_equal(cell.x, kMaxDimension) ||
        std::cmp_greater_equal(cell.y, kMaxDimension) || !reader.U8(flags) ||
        flags > 3 || !reader.U8(light) ||
        light > static_cast<std::uint8_t>(LightLevel::kBright)) {
      return std::nullopt;
    }
    cells.push_back(FogCell{
        .cell = cell,
        .visible = (flags & 1) != 0,
        .explored = (flags & 2) != 0,
        .light = light,
    });
  }
  if (!reader.Done()) {
    return std::nullopt;
  }
  return Event{FogChanged{.cells = std::move(cells)}};
}

auto DecodeEncounterUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  Encounter encounter;
  if (!ReadEncounter(reader, encounter) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{EncounterUpdated{.encounter = std::move(encounter)}};
}

auto DecodeTokenMovedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t id = 0;
  Cell from;
  Cell to;
  if (!reader.U32(id) || !ReadPosition(reader, from) ||
      !ReadPosition(reader, to) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenMoved{.id = id, .from = from, .to = to}};
}

auto DecodeViewUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t snapshot_size = 0;
  std::vector<std::uint8_t> snapshot_bytes;
  if (!reader.U32(snapshot_size) ||
      !reader.Bytes(snapshot_size, snapshot_bytes)) {
    return std::nullopt;
  }
  std::optional<GameSnapshot> snapshot =
      DecodeSnapshot(snapshot_bytes.data(), snapshot_bytes.size());
  if (!snapshot.has_value()) {
    return std::nullopt;
  }

  std::uint32_t fog_size = 0;
  std::vector<std::uint8_t> fog_bytes;
  if (!reader.U32(fog_size) || !reader.Bytes(fog_size, fog_bytes) ||
      !reader.Done()) {
    return std::nullopt;
  }
  std::optional<FogSnapshot> fog =
      DecodeFog(fog_bytes.data(), fog_bytes.size());
  if (!fog.has_value()) {
    return std::nullopt;
  }
  return Event{ViewUpdated{
      .snapshot = std::move(*snapshot),
      .fog = std::move(*fog),
  }};
}

auto DecodeLogLineEvent(ByteReader& reader) -> std::optional<Event> {
  std::string author;
  std::string text;
  std::uint32_t timestamp = 0;
  if (!reader.String(author, kMaxLogAuthor) ||
      !reader.String(text, kMaxLogText) || !reader.U32(timestamp) ||
      !reader.Done()) {
    return std::nullopt;
  }
  return Event{LogLineAdded{
      .line = LogLine{.author = std::move(author),
                      .text = std::move(text),
                      .timestamp = timestamp},
  }};
}

auto DecodeTokenAddedEvent(ByteReader& reader) -> std::optional<Event> {
  Token token;
  if (!ReadToken(reader, token, SnapshotFormat{}) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenAdded{.token = std::move(token)}};
}

auto DecodeTokenRemovedEvent(ByteReader& reader) -> std::optional<Event> {
  std::uint32_t id = 0;
  if (!reader.U32(id) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenRemoved{.id = id}};
}

auto DecodeTokenUpdatedEvent(ByteReader& reader) -> std::optional<Event> {
  Token token;
  if (!ReadToken(reader, token, SnapshotFormat{}) || !reader.Done()) {
    return std::nullopt;
  }
  return Event{TokenUpdated{.token = std::move(token)}};
}

auto WriteFogRecords(ByteWriter& writer, const std::vector<FogRecord>& records)
    -> void {
  writer.U32(static_cast<std::uint32_t>(records.size()));
  for (const FogRecord& record : records) {
    writer.String(record.owner);
    writer.U32(static_cast<std::uint32_t>(record.explored.size()));
    writer.Bytes(record.explored.data(), record.explored.size());
  }
}

// Каждая запись обязана описывать ровно клетки этой карты: иначе файл чужой.
auto ReadFogRecords(ByteReader& reader, std::uint32_t map_cells,
                    std::vector<FogRecord>& records) -> bool {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count > kMaxFogRecords) {
    return false;
  }
  records.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    FogRecord record;
    std::uint32_t cells = 0;
    if (!reader.String(record.owner, kMaxNameLength) || !reader.U32(cells) ||
        cells != map_cells || !reader.Bytes(cells, record.explored)) {
      return false;
    }
    records.push_back(std::move(record));
  }
  return true;
}

// Палитра урона карты: индекс 0 — «нет урона», остальные ссылаются клетки.
auto WriteHazards(ByteWriter& writer, const std::vector<HazardProfile>& hazards)
    -> void {
  writer.U32(static_cast<std::uint32_t>(hazards.size()));
  for (const HazardProfile& hazard : hazards) {
    writer.String(hazard.damage);
    writer.U8(static_cast<std::uint8_t>(hazard.type));
    writer.U8(hazard.triggers);
    writer.I32(hazard.save_dc);
    writer.U8(hazard.half_on_success ? 1 : 0);
  }
}

auto ReadHazards(ByteReader& reader, std::vector<HazardProfile>& hazards)
    -> bool {
  std::uint32_t count = 0;
  if (!reader.U32(count) || count == 0 || count > kMaxHazards) {
    return false;
  }
  hazards.clear();
  hazards.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    HazardProfile hazard;
    std::uint8_t type = 0;
    std::uint8_t triggers = 0;
    std::uint8_t half = 0;
    if (!reader.String(hazard.damage, kMaxDamageExpression) ||
        !reader.U8(type) || !reader.U8(triggers) ||
        !reader.I32(hazard.save_dc) || !reader.U8(half)) {
      return false;
    }
    if (type > static_cast<std::uint8_t>(DamageType::kThunder) ||
        !IsValidHazardTriggers(triggers) || hazard.save_dc < 0 ||
        hazard.save_dc > 100 || half > 1 ||
        (i == kNoHazard && !hazard.damage.empty())) {
      return false;
    }
    DiceExpression expression;
    if (!hazard.damage.empty() &&
        !ParseDiceExpression(hazard.damage, expression)) {
      return false;
    }
    hazard.type = static_cast<DamageType>(type);
    hazard.triggers = triggers;
    hazard.half_on_success = half != 0;
    hazards.push_back(std::move(hazard));
  }
  return true;
}

auto WriteCellProps(ByteWriter& writer, const CellProps& props,
                    const SnapshotFormat& format) -> void {
  writer.U8(props.flags);
  writer.U8(static_cast<std::uint8_t>(props.water));
  writer.U8(props.current_dir);
  writer.U8(props.current_strength);
  writer.U8(props.hazard);
  writer.I32(props.slippery_dc);
  writer.U8(props.cover_sides);
  if (format.has_vision) {
    writer.U8(props.light);
    writer.U8(static_cast<std::uint8_t>(props.obscurement));
  }
}

auto ReadCellProps(ByteReader& reader, CellProps& props,
                   const std::vector<HazardProfile>& hazards,
                   const SnapshotFormat& format) -> bool {
  std::uint8_t flags = 0;
  std::uint8_t water = 0;
  std::uint8_t hazard = 0;
  std::uint8_t light = kAmbientLight;
  std::uint8_t obscurement = 0;
  if (!reader.U8(flags) || !reader.U8(water) || !reader.U8(props.current_dir) ||
      !reader.U8(props.current_strength) || !reader.U8(hazard) ||
      !reader.I32(props.slippery_dc) || !reader.U8(props.cover_sides)) {
    return false;
  }
  if (format.has_vision && (!reader.U8(light) || !reader.U8(obscurement))) {
    return false;
  }
  if ((flags & ~kCellAllFlags) != 0 || water > 2 || props.current_dir > 8 ||
      props.current_strength > 3 || hazard >= hazards.size() ||
      props.slippery_dc < 0 || props.slippery_dc > 100 ||
      !IsValidLightValue(light) || !IsValidObscurement(obscurement)) {
    return false;
  }
  props.flags = flags;
  props.water = static_cast<WaterDepth>(water);
  props.hazard = hazard;
  props.light = light;
  props.obscurement = static_cast<Obscurement>(obscurement);
  return true;
}

}  // namespace

auto EncodeSnapshot(const GameSnapshot& snapshot) -> std::vector<std::uint8_t> {
  return EncodeSnapshot(snapshot, SnapshotFormat{});
}

auto EncodeSnapshot(const GameSnapshot& snapshot, const SnapshotFormat& format)
    -> std::vector<std::uint8_t> {
  ByteWriter writer;
  writer.U32(static_cast<std::uint32_t>(snapshot.map.Width()));
  writer.U32(static_cast<std::uint32_t>(snapshot.map.Height()));
  for (int y = 0; y < snapshot.map.Height(); ++y) {
    for (int x = 0; x < snapshot.map.Width(); ++x) {
      writer.U8(static_cast<std::uint8_t>(
          snapshot.map.TerrainAt(Cell{.x = x, .y = y})));
    }
  }
  if (format.has_cell_props) {
    WriteHazards(writer, snapshot.map.Hazards());
    for (int y = 0; y < snapshot.map.Height(); ++y) {
      for (int x = 0; x < snapshot.map.Width(); ++x) {
        WriteCellProps(writer, snapshot.map.PropsAt(Cell{.x = x, .y = y}),
                       format);
      }
    }
    if (format.has_vision) {
      writer.U8(static_cast<std::uint8_t>(snapshot.map.AmbientLight()));
    }
  }
  writer.U32(static_cast<std::uint32_t>(snapshot.tokens.size()));
  for (const Token& token : snapshot.tokens) {
    WriteToken(writer, token, format);
  }
  writer.U32(snapshot.next_token_id);
  WriteEncounter(writer, snapshot.encounter);
  WriteAoe(writer, snapshot.aoe);
  WriteMapBackground(writer, snapshot.background);
  writer.U32(static_cast<std::uint32_t>(snapshot.revealed.size()));
  for (const Cell cell : snapshot.revealed) {
    writer.I32(cell.x);
    writer.I32(cell.y);
  }
  WriteFogRecords(writer, snapshot.fog);
  if (format.has_game_clock) {
    writer.U32(
        static_cast<std::uint32_t>(std::max(0, snapshot.game_time_seconds)));
    writer.I32(snapshot.last_long_rest_seconds);
  }
  // Длительные эффекты на сцене — сохранение 38 (идут вместе с книгой).
  if (format.has_spells) {
    writer.U32(static_cast<std::uint32_t>(snapshot.effects.size()));
    for (const ActiveEffect& effect : snapshot.effects) {
      writer.String(effect.name);
      writer.U32(effect.caster);
      writer.I32(effect.cell.x);
      writer.I32(effect.cell.y);
      WriteAoe(writer, effect.aoe);
      writer.String(effect.damage);
      writer.U8(static_cast<std::uint8_t>(effect.damage_type));
      writer.I32(effect.save_dc);
      writer.U8(static_cast<std::uint8_t>(effect.save_ability));
      writer.I32(effect.seconds);
      writer.U8(effect.concentration ? 1 : 0);
      writer.U8(static_cast<std::uint8_t>(effect.obscurement));
      writer.U8(effect.light_override);
    }
  }
  return writer.Data();
}

namespace {
auto DecodeSnapshotBody(const std::uint8_t* data, std::size_t size,
                               const SnapshotFormat& format)
    -> std::optional<GameSnapshot> {
  ByteReader reader(data, size);
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  if (!reader.U32(width) || !reader.U32(height)) {
    return std::nullopt;
  }
  if (width == 0 || height == 0 || width > kMaxDimension ||
      height > kMaxDimension) {
    return std::nullopt;
  }

  GridMap map(static_cast<int>(width), static_cast<int>(height));
  for (int y = 0; y < map.Height(); ++y) {
    for (int x = 0; x < map.Width(); ++x) {
      std::uint8_t terrain = 0;
      if (!reader.U8(terrain)) {
        return std::nullopt;
      }
      if (terrain >= kTerrainCount) {
        return std::nullopt;
      }
      map.SetTerrain(Cell{.x = x, .y = y}, static_cast<Terrain>(terrain));
    }
  }
  if (format.has_cell_props) {
    std::vector<HazardProfile> hazards;
    if (!ReadHazards(reader, hazards)) {
      return std::nullopt;
    }
    map.SetHazards(std::move(hazards));
    for (int y = 0; y < map.Height(); ++y) {
      for (int x = 0; x < map.Width(); ++x) {
        CellProps props;
        if (!ReadCellProps(reader, props, map.Hazards(), format)) {
          return std::nullopt;
        }
        map.SetProps(Cell{.x = x, .y = y}, props);
      }
    }
    if (format.has_vision) {
      std::uint8_t ambient = 0;
      if (!reader.U8(ambient) ||
          ambient > static_cast<std::uint8_t>(LightLevel::kBright)) {
        return std::nullopt;
      }
      map.SetAmbientLight(static_cast<LightLevel>(ambient));
    }
  }

  std::uint32_t token_count = 0;
  if (!reader.U32(token_count) || token_count > kMaxTokens) {
    return std::nullopt;
  }
  std::vector<Token> tokens;
  tokens.reserve(token_count);
  for (std::uint32_t i = 0; i < token_count; ++i) {
    Token token;
    if (!ReadToken(reader, token, format) || !map.Contains(token.cell)) {
      return std::nullopt;
    }
    tokens.push_back(std::move(token));
  }

  std::uint32_t next_token_id = 0;
  if (!reader.U32(next_token_id) || next_token_id == 0) {
    return std::nullopt;
  }
  Encounter encounter;
  AoeTemplate aoe;
  MapBackground background;
  if (!ReadEncounter(reader, encounter) || !ReadAoe(reader, aoe) ||
      !ReadMapBackground(reader, background)) {
    return std::nullopt;
  }

  std::uint32_t revealed_count = 0;
  const auto map_cells = static_cast<std::uint32_t>(map.Width()) *
                         static_cast<std::uint32_t>(map.Height());
  if (!reader.U32(revealed_count) || revealed_count > map_cells ||
      revealed_count > kMaxRevealedCells) {
    return std::nullopt;
  }
  std::vector<Cell> revealed;
  revealed.reserve(revealed_count);
  for (std::uint32_t i = 0; i < revealed_count; ++i) {
    Cell cell;
    if (!ReadPosition(reader, cell) || !map.Contains(cell)) {
      return std::nullopt;
    }
    revealed.push_back(cell);
  }
  std::vector<FogRecord> fog;
  if (!ReadFogRecords(reader, map_cells, fog)) {
    return std::nullopt;
  }
  std::uint32_t game_time = 0;
  std::int32_t last_long_rest = -1;
  if (format.has_game_clock) {
    if (!reader.U32(game_time) || !reader.I32(last_long_rest) ||
        game_time > static_cast<std::uint32_t>(kMaxGameTimeSeconds) ||
        last_long_rest < -1) {
      return std::nullopt;
    }
    const auto last_rest_time = static_cast<std::int64_t>(last_long_rest);
    const auto scene_time = static_cast<std::int64_t>(game_time);
    if (last_rest_time >= 0 && last_rest_time > scene_time) {
      return std::nullopt;
    }
  }
  std::vector<ActiveEffect> effects;
  if (format.has_spells) {
    std::uint32_t effect_count = 0;
    if (reader.Remaining() >= 4 && reader.U32(effect_count) &&
        effect_count <= kMaxActiveEffects) {
      effects.reserve(effect_count);
      for (std::uint32_t i = 0; i < effect_count; ++i) {
        std::string effect_name;
        std::uint32_t caster = 0;
        std::int32_t x = 0;
        std::int32_t y = 0;
        AoeTemplate aoe;
        std::string effect_damage;
        std::uint8_t effect_damage_type = 0;
        std::int32_t effect_save_dc = 0;
        std::uint8_t effect_save_ability = 0;
        std::int32_t effect_seconds = 0;
        std::uint8_t effect_concentration = 0;
        std::uint8_t effect_obscurement = 0;
        std::uint8_t effect_light_override = 0;
        if (!reader.String(effect_name, kMaxSpellNameBytes) ||
            !reader.U32(caster) || !reader.I32(x) || !reader.I32(y) ||
            !ReadAoe(reader, aoe) ||
            !reader.String(effect_damage, kMaxSpellDamageLength) ||
            !reader.U8(effect_damage_type) || !reader.I32(effect_save_dc) ||
            !reader.U8(effect_save_ability) || !reader.I32(effect_seconds) ||
            !reader.U8(effect_concentration) ||
            !reader.U8(effect_obscurement) ||
            !reader.U8(effect_light_override)) {
          return std::nullopt;
        }
        if (!map.Contains(Cell{.x = x, .y = y}) || !IsValidAoe(aoe) ||
            effect_damage_type >= kDamageTypeCount ||
            effect_save_ability >= kAbilityCount || effect_save_dc < 0 ||
            effect_save_dc > kMaxSaveDc || effect_seconds < 0 ||
            effect_seconds > kMaxConditionSeconds ||
            effect_obscurement >
                static_cast<std::uint8_t>(Obscurement::kHeavy) ||
            effect_light_override > 3) {
          return std::nullopt;
        }
        effects.push_back(ActiveEffect{
            .name = std::move(effect_name),
            .caster = caster,
            .cell = Cell{.x = x, .y = y},
            .aoe = aoe,
            .damage = std::move(effect_damage),
            .damage_type = static_cast<DamageType>(effect_damage_type),
            .save_dc = effect_save_dc,
            .save_ability = static_cast<Ability>(effect_save_ability),
            .seconds = effect_seconds,
            .concentration = effect_concentration != 0,
            .obscurement = static_cast<Obscurement>(effect_obscurement),
            .light_override = effect_light_override});
      }
    }
  }
  if (!reader.Done()) {
    return std::nullopt;
  }

  return GameSnapshot{
      .map = std::move(map),
      .tokens = std::move(tokens),
      .next_token_id = next_token_id,
      .encounter = std::move(encounter),
      .aoe = aoe,
      .background = std::move(background),
      .revealed = std::move(revealed),
      .fog = std::move(fog),
      .game_time_seconds = static_cast<int>(game_time),
      .last_long_rest_seconds = last_long_rest,
      .effects = std::move(effects),
  };
}
}  // namespace

auto DecodeSnapshot(const std::uint8_t* data, std::size_t size,
                    const SnapshotFormat& format)
    -> std::optional<GameSnapshot> {
  if (const auto decoded = DecodeSnapshotBody(data, size, format);
      decoded.has_value()) {
    return decoded;
  }
  // Старый файл без блока заклинаний/эффектов: с has_spells=true декодер
  // уходит в revealed/туман-хвост как в книгу и обрывается. Повторяем в
  // legacy-формате с того же начала потока — один поток не неоднозначен.
  if (format.has_spells) {
    SnapshotFormat legacy = format;
    legacy.has_spells = false;
    return DecodeSnapshotBody(data, size, legacy);
  }
  return std::nullopt;
}

auto EncodeFog(const FogSnapshot& fog) -> std::vector<std::uint8_t> {
  ByteWriter writer;
  writer.U32(static_cast<std::uint32_t>(fog.width));
  writer.U32(static_cast<std::uint32_t>(fog.height));
  writer.Raw(fog.visible);
  writer.Raw(fog.explored);
  writer.Raw(fog.light);
  return writer.Data();
}

auto DecodeFog(const std::uint8_t* data, std::size_t size)
    -> std::optional<FogSnapshot> {
  ByteReader reader(data, size);
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  if (!reader.U32(width) || !reader.U32(height)) {
    return std::nullopt;
  }
  if (width == 0 || height == 0 || width > kMaxDimension ||
      height > kMaxDimension) {
    return std::nullopt;
  }
  const auto cells = width * height;
  if (reader.Remaining() != static_cast<std::size_t>(cells) * 3) {
    return std::nullopt;
  }

  FogSnapshot fog;
  fog.width = static_cast<int>(width);
  fog.height = static_cast<int>(height);
  if (!reader.Bytes(cells, fog.visible) || !reader.Bytes(cells, fog.explored) ||
      !reader.Bytes(cells, fog.light) || !reader.Done()) {
    return std::nullopt;
  }
  for (const std::uint8_t level : fog.light) {
    if (level > static_cast<std::uint8_t>(LightLevel::kBright)) {
      return std::nullopt;
    }
  }
  return fog;
}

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
    default:
      return std::nullopt;
  }
}

auto EncodeEvent(const Event& event) -> std::vector<std::uint8_t> {
  ByteWriter writer;
  std::visit(
      [&writer](const auto& ev) -> void {
        using T = std::decay_t<decltype(ev)>;
        if constexpr (std::is_same_v<T, TokenMoved>) {
          writer.U8(kEventTokenMoved);
          writer.U32(ev.id);
          writer.I32(ev.from.x);
          writer.I32(ev.from.y);
          writer.I32(ev.to.x);
          writer.I32(ev.to.y);
        } else if constexpr (std::is_same_v<T, ViewUpdated>) {
          const std::vector<std::uint8_t> snapshot =
              EncodeSnapshot(ev.snapshot);
          const std::vector<std::uint8_t> fog = EncodeFog(ev.fog);
          writer.U8(kEventViewUpdated);
          writer.U32(static_cast<std::uint32_t>(snapshot.size()));
          writer.Raw(snapshot);
          writer.U32(static_cast<std::uint32_t>(fog.size()));
          writer.Raw(fog);
        } else if constexpr (std::is_same_v<T, LogLineAdded>) {
          writer.U8(kEventLogLineAdded);
          writer.String(ev.line.author);
          writer.String(ev.line.text);
          writer.U32(ev.line.timestamp);
        } else if constexpr (std::is_same_v<T, TokenAdded>) {
          writer.U8(kEventTokenAdded);
          WriteToken(writer, ev.token, SnapshotFormat{});
        } else if constexpr (std::is_same_v<T, TokenRemoved>) {
          writer.U8(kEventTokenRemoved);
          writer.U32(ev.id);
        } else if constexpr (std::is_same_v<T, TokenUpdated>) {
          writer.U8(kEventTokenUpdated);
          WriteToken(writer, ev.token, SnapshotFormat{});
        } else if constexpr (std::is_same_v<T, EncounterUpdated>) {
          writer.U8(kEventEncounterUpdated);
          WriteEncounter(writer, ev.encounter);
        } else if constexpr (std::is_same_v<T, AoeUpdated>) {
          writer.U8(kEventAoeUpdated);
          WriteAoe(writer, ev.aoe);
        } else if constexpr (std::is_same_v<T, PingMarker>) {
          writer.U8(kEventPingMarker);
          writer.I32(ev.cell.x);
          writer.I32(ev.cell.y);
          writer.String(ev.author);
        } else if constexpr (std::is_same_v<T, MapBackgroundUpdated>) {
          writer.U8(kEventMapBackgroundUpdated);
          WriteMapBackground(writer, ev.background);
        } else if constexpr (std::is_same_v<T, RevealedUpdated>) {
          writer.U8(kEventRevealedUpdated);
          writer.U32(static_cast<std::uint32_t>(ev.cells.size()));
          for (const Cell cell : ev.cells) {
            writer.I32(cell.x);
            writer.I32(cell.y);
          }
        } else if constexpr (std::is_same_v<T, FogChanged>) {
          writer.U8(kEventFogChanged);
          writer.U32(static_cast<std::uint32_t>(ev.cells.size()));
          for (const FogCell& cell : ev.cells) {
            writer.I32(cell.cell.x);
            writer.I32(cell.cell.y);
            writer.U8(static_cast<std::uint8_t>((cell.visible ? 1 : 0) |
                                                (cell.explored ? 2 : 0)));
            writer.U8(cell.light);
          }
        }
      },
      event);
  return writer.Data();
}

auto DecodeEvent(const std::uint8_t* data, std::size_t size)
    -> std::optional<Event> {
  ByteReader reader(data, size);
  std::uint8_t kind = 0;
  if (!reader.U8(kind)) {
    return std::nullopt;
  }
  switch (kind) {
    case kEventTokenMoved:
      return DecodeTokenMovedEvent(reader);
    case kEventViewUpdated:
      return DecodeViewUpdatedEvent(reader);
    case kEventLogLineAdded:
      return DecodeLogLineEvent(reader);
    case kEventTokenAdded:
      return DecodeTokenAddedEvent(reader);
    case kEventTokenRemoved:
      return DecodeTokenRemovedEvent(reader);
    case kEventTokenUpdated:
      return DecodeTokenUpdatedEvent(reader);
    case kEventEncounterUpdated:
      return DecodeEncounterUpdatedEvent(reader);
    case kEventAoeUpdated:
      return DecodeAoeUpdatedEvent(reader);
    case kEventPingMarker:
      return DecodePingMarkerEvent(reader);
    case kEventMapBackgroundUpdated:
      return DecodeMapBackgroundUpdatedEvent(reader);
    case kEventRevealedUpdated:
      return DecodeRevealedUpdatedEvent(reader);
    case kEventFogChanged:
      return DecodeFogChangedEvent(reader);
    default:
      return std::nullopt;
  }
}

}  // namespace dnd
