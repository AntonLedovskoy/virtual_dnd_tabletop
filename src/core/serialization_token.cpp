#include <algorithm>
#include <string>
#include <type_traits>
#include <utility>

#include "core/byte_io.h"
#include "core/conditions.h"
#include "core/damage.h"
#include "core/levels.h"
#include "core/map_background.h"
#include "core/movement.h"
#include "core/serialization.h"
#include "core/serialization_internal.h"
#include "core/skills.h"
#include "core/spell.h"

namespace dnd {

namespace {
auto WriteCharacter(ByteWriter& writer, const Token& token) -> void {
  writer.String(token.class_name);
  writer.String(token.subclass_name);
  writer.String(token.background_name);
  writer.U8(token.asi_taken);
  writer.U32(token.features);
  const auto& species = token.species;
  writer.String(species.name);
  writer.U8(static_cast<std::uint8_t>(species.size));
  writer.I32(species.speed);
  writer.I32(species.darkvision_cells);
  writer.U32(species.resist);
  writer.U32(species.vulnerable);
  writer.U32(species.immune);
  writer.U32(static_cast<std::uint32_t>(token.feats.size()));
  for (const auto& feat : token.feats) {
    writer.String(feat.name);
    writer.U32(feat.skills);
    writer.U32(feat.saves);
    writer.I32(feat.hp_per_level);
    for (const int bonus : feat.ability_bonuses) {
      writer.I32(bonus);
    }
  }
}

auto ReadCharacter(ByteReader& reader, Token& token) -> bool {
  auto& species = token.species;
  std::uint8_t size = 0;
  std::uint32_t count = 0;
  if (!reader.String(token.class_name, kMaxNameLength) ||
      !reader.String(token.subclass_name, kMaxNameLength) ||
      !reader.String(token.background_name, kMaxNameLength) ||
      !reader.U8(token.asi_taken) || token.asi_taken > kMaxLevel ||
      !reader.U32(token.features) ||
      (token.class_name.empty() &&
       (!token.subclass_name.empty() || token.asi_taken != 0 ||
        token.features != 0)) ||
      !reader.String(species.name, kMaxNameLength) || !reader.U8(size) ||
      size > static_cast<std::uint8_t>(CreatureSize::kGargantuan) ||
      !reader.I32(species.speed) || species.speed < 0 || species.speed > 1000 ||
      !reader.I32(species.darkvision_cells) || species.darkvision_cells < 0 ||
      species.darkvision_cells > kMaxLightCells ||
      !reader.U32(species.resist) || !reader.U32(species.vulnerable) ||
      !reader.U32(species.immune) ||
      !IsValidDamageTypeBit(species.resist | species.vulnerable |
                            species.immune) ||
      !reader.U32(count) || count > kMaxFeats) {
    return false;
  }
  species.size = static_cast<CreatureSize>(size);
  token.feats.resize(count);
  for (auto& feat : token.feats) {
    if (!reader.String(feat.name, kMaxNameLength) || feat.name.empty() ||
        !reader.U32(feat.skills) || !IsValidSkillMask(feat.skills) ||
        !reader.U32(feat.saves) || !IsValidSaveMask(feat.saves) ||
        !reader.I32(feat.hp_per_level) || feat.hp_per_level < 0 ||
        feat.hp_per_level > 100) {
      return false;
    }
    for (int& bonus : feat.ability_bonuses) {
      if (!reader.I32(bonus) || bonus < 0 || bonus > 30) {
        return false;
      }
    }
  }
  return true;
}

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
}  // namespace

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
  // «Вдохновение героя» — сохранение 39.
  if (format.has_inspiration) {
    writer.U8(token.heroic_inspiration ? 1 : 0);
    writer.U8(token.inspiration_armed ? 1 : 0);
  }
  if (format.has_classes) {
    WriteCharacter(writer, token);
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
  std::uint8_t heroic_inspiration = 0;
  std::uint8_t inspiration_armed = 0;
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
        !IsValidArmorProfile(ArmorProfile{
            .name = armor_name,
            .ac_base = armor_ac_base,
            .dex_cap = armor_dex_cap,
            .strength_req = armor_strength_req,
            .stealth_disadvantage = armor_stealth != 0,
            .shield = armor_shield != 0,
            .weight_lb = armor_weight,
        }) ||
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
  if (!std::is_sorted(hazards_done.begin(),      // NOLINT(modernize-use-ranges)
                      hazards_done.end()) ||     // NOLINT(modernize-use-ranges)
      std::adjacent_find(hazards_done.begin(),   // NOLINT(modernize-use-ranges)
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
  // «Вдохновение героя» — сохранение 39.
  if (format.has_inspiration &&
      (!reader.U8(heroic_inspiration) || !reader.U8(inspiration_armed) ||
       heroic_inspiration > 1 || inspiration_armed > 1)) {
    return false;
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
      .abilities =
          AbilityScores{
              .strength = strength,
              .dexterity = dexterity,
              .constitution = constitution,
              .intelligence = intelligence,
              .wisdom = wisdom,
              .charisma = charisma,
          },
      .save_proficiency = save_proficiency,
      .ability_mode = ability_mode != 0,
      .attacks = std::move(attacks),
      .attack_index = attack_index,
      .armor =
          ArmorProfile{
              .name = std::move(armor_name),
              .ac_base = armor_ac_base,
              .dex_cap = armor_dex_cap,
              .strength_req = armor_strength_req,
              .stealth_disadvantage = armor_stealth != 0,
              .shield = armor_shield != 0,
              .weight_lb = armor_weight,
          },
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
      .heroic_inspiration = heroic_inspiration != 0,
      .inspiration_armed = inspiration_armed != 0,
  };
  return !format.has_classes || ReadCharacter(reader, token);
}

}  // namespace dnd
