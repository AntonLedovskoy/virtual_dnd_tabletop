#include "core/sheet.h"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <system_error>

#include "core/abilities.h"
#include "core/command.h"
#include "core/damage.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/skills.h"

namespace dnd {
namespace {

auto ParseNumber(std::string_view text, int& value) -> bool {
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

auto ParseBounded(std::string_view text, int minimum, int maximum, int& value)
    -> bool {
  int parsed = 0;
  if (!ParseNumber(text, parsed) || parsed < minimum || parsed > maximum) {
    return false;
  }
  value = parsed;
  return true;
}

auto ParseExpectedAbility(std::string_view text, AbilityScores& scores,
                          Ability ability) -> bool {
  int value = 0;
  if (!ParseBounded(text, kMinAbilityScore, kMaxAbilityScore, value)) {
    return false;
  }
  SetAbilityScore(scores, ability, value);
  return true;
}

}  // namespace

auto FormatSheetText(const Token& token) -> SheetText {
  SheetText text;
  text.ac = std::to_string(token.ac);
  text.speed = std::to_string(token.speed);
  text.swim = std::to_string(token.swim_speed);
  text.climb = std::to_string(token.climb_speed);
  text.attack = std::to_string(token.attack_bonus);
  text.save = std::to_string(token.save_bonus);
  text.initiative = std::to_string(token.initiative_bonus);
  text.temp_hp = std::to_string(token.temp_hp);
  text.hit_die = "d" + std::to_string(token.hit_die);
  // В режиме характеристик модификатор Телосложения выводится из значения:
  // выключение режима оставит в поле ровно то, что считалось.
  text.con = std::to_string(EffectiveConModifier(token));
  text.range = std::to_string(token.attack_range);
  text.darkvision =
      std::to_string(LightMetersFromCells(token.darkvision_cells));
  text.max_hp = std::to_string(token.max_hp);
  text.auto_hp = token.auto_hp ? "да" : "нет";
  text.hit_dice_count = std::to_string(token.hit_dice_count);
  text.damage = token.damage;
  text.resist = FormatDamageTypeList(token.resist);
  text.vulnerable = FormatDamageTypeList(token.vulnerable);
  text.immune = FormatDamageTypeList(token.immune);
  text.notes = token.notes;
  text.skill = std::to_string(token.skill_bonus);
  text.proficiencies = FormatSkillMask(token.skill_proficiency);
  text.strength = std::to_string(token.abilities.strength);
  text.dexterity = std::to_string(token.abilities.dexterity);
  text.constitution = std::to_string(token.abilities.constitution);
  text.intelligence = std::to_string(token.abilities.intelligence);
  text.wisdom = std::to_string(token.abilities.wisdom);
  text.charisma = std::to_string(token.abilities.charisma);
  text.ability_mode = token.ability_mode ? "да" : "нет";
  text.save_proficiencies = FormatSaveMask(token.save_proficiency);
  text.spell_slots_raw = FormatSpellSlots(token.slots_max, token.slots_used);
  return text;
}

auto ParseSheetValues(const SheetText& text, SheetValues& values)
    -> SheetError {
  if (!ParseBounded(text.ac, 1, 1000, values.ac) ||
      !ParseBounded(text.speed, 0, 1000, values.speed) ||
      !ParseBounded(text.swim, 0, 1000, values.swim) ||
      !ParseBounded(text.climb, 0, 1000, values.climb) ||
      !ParseBounded(text.attack, -100, 100, values.attack) ||
      !ParseBounded(text.save, -100, 100, values.save) ||
      !ParseBounded(text.initiative, -100, 100, values.initiative) ||
      !ParseBounded(text.temp_hp, 0, 1000, values.temp_hp)) {
    return SheetError::kNumber;
  }
  const std::optional<int> hit_die = ParseHitDie(text.hit_die);
  if (!hit_die.has_value()) {
    return SheetError::kHitDie;
  }
  values.hit_die = *hit_die;
  if (!ParseBounded(text.con, -kMaxConModifier, kMaxConModifier, values.con)) {
    return SheetError::kCon;
  }
  if (!ParseBounded(text.range, 0, 1000, values.attack_range)) {
    return SheetError::kRange;
  }
  if (!ParseBounded(text.max_hp, 1, 1000000, values.max_hp)) {
    return SheetError::kMaxHp;
  }
  if (text.auto_hp == "да" || text.auto_hp == "1") {
    values.auto_hp = true;
  } else if (text.auto_hp == "нет" || text.auto_hp == "0") {
    values.auto_hp = false;
  } else {
    return SheetError::kAutoHp;
  }
  if (!ParseBounded(text.hit_dice_count, 0, 1000, values.hit_dice_count)) {
    return SheetError::kHitDiceCount;
  }
  if (!ParseBounded(text.darkvision, 0, 1000, values.darkvision)) {
    return SheetError::kDarkvision;
  }
  if (!text.damage.empty()) {
    DiceExpression damage;
    DamageType damage_type = DamageType::kNone;
    if (!ParseDamageProfile(text.damage, damage, damage_type)) {
      return SheetError::kDamage;
    }
  }
  if (!ParseDamageTypeList(text.resist, values.resist) ||
      !ParseDamageTypeList(text.vulnerable, values.vulnerable) ||
      !ParseDamageTypeList(text.immune, values.immune)) {
    return SheetError::kDamageType;
  }
  values.damage = text.damage;
  values.notes = text.notes;
  if (!ParseBounded(text.skill, -100, 100, values.skill)) {
    return SheetError::kSkill;
  }
  const std::optional<std::uint32_t> proficiencies =
      ParseSkillMask(text.proficiencies);
  if (!proficiencies.has_value()) {
    return SheetError::kProficiency;
  }
  values.proficiencies = *proficiencies;
  AbilityScores scores;
  if (!ParseExpectedAbility(text.strength, scores, Ability::kStrength) ||
      !ParseExpectedAbility(text.dexterity, scores, Ability::kDexterity) ||
      !ParseExpectedAbility(text.constitution, scores,
                            Ability::kConstitution) ||
      !ParseExpectedAbility(text.intelligence, scores,
                            Ability::kIntelligence) ||
      !ParseExpectedAbility(text.wisdom, scores, Ability::kWisdom) ||
      !ParseExpectedAbility(text.charisma, scores, Ability::kCharisma)) {
    return SheetError::kAbilityScore;
  }
  values.abilities = scores;
  if (text.ability_mode == "да" || text.ability_mode == "1") {
    values.ability_mode = true;
  } else if (text.ability_mode == "нет" || text.ability_mode == "0") {
    values.ability_mode = false;
  } else {
    return SheetError::kAbilityMode;
  }
  const std::optional<std::uint32_t> save_proficiencies =
      ParseSaveMask(text.save_proficiencies);
  if (!save_proficiencies.has_value()) {
    return SheetError::kSaveProficiency;
  }
  values.save_proficiencies = *save_proficiencies;
  values.slots_parsed =
      ParseSpellSlots(text.spell_slots_raw, values.slot_max, values.slot_used);
  if (!values.slots_parsed) {
    return SheetError::kSpellSlots;
  }
  return SheetError::kNone;
}

auto ApplySheetValues(Token& token, const SheetValues& values) -> void {
  token.ac = values.ac;
  token.speed = values.speed;
  token.swim_speed = values.swim;
  token.climb_speed = values.climb;
  token.notes = values.notes;
  token.attack_bonus = values.attack;
  token.save_bonus = values.save;
  token.initiative_bonus = values.initiative;
  token.damage = values.damage;
  // Временные HP не складываются: остаётся большее (SRD 5.2.1).
  token.temp_hp = std::max(token.temp_hp, values.temp_hp);
  token.hit_die = values.hit_die;
  token.con_modifier = values.con;
  token.auto_hp = values.auto_hp;
  token.hit_dice_count = values.hit_dice_count;
  token.attack_range = values.attack_range;
  token.darkvision_cells = LightCellsFromMeters(values.darkvision);
  token.resist = values.resist & kAllDamageTypes;
  token.vulnerable = values.vulnerable & kAllDamageTypes;
  token.immune = values.immune & kAllDamageTypes;
  token.skill_bonus = values.skill;
  token.skill_proficiency = values.proficiencies;
  token.abilities = values.abilities;
  token.ability_mode = values.ability_mode;
  token.save_proficiency = values.save_proficiencies & kAllAbilitySaves;
  token.slots_max = values.slot_max;
  token.slots_used = values.slot_used;
  if (values.auto_hp) {
    // Максимум HP выводится из костей: правка Телосложения меняет его сразу.
    RecomputeAutoHp(token);
  } else {
    token.max_hp = std::max(1, values.max_hp);
    token.hp = std::clamp(token.hp, 0, token.max_hp);
  }
}

auto SheetFieldText(SheetText& text, SheetField field) -> std::string* {
  switch (field) {
    case SheetField::kAc:
      return &text.ac;
    case SheetField::kSpeed:
      return &text.speed;
    case SheetField::kSwim:
      return &text.swim;
    case SheetField::kClimb:
      return &text.climb;
    case SheetField::kAttack:
      return &text.attack;
    case SheetField::kSave:
      return &text.save;
    case SheetField::kInitiative:
      return &text.initiative;
    case SheetField::kTempHp:
      return &text.temp_hp;
    case SheetField::kHitDie:
      return &text.hit_die;
    case SheetField::kCon:
      return &text.con;
    case SheetField::kRange:
      return &text.range;
    case SheetField::kDarkvision:
      return &text.darkvision;
    case SheetField::kMaxHp:
      return &text.max_hp;
    case SheetField::kHitDiceCount:
      return &text.hit_dice_count;
    case SheetField::kDamage:
      return &text.damage;
    case SheetField::kResist:
      return &text.resist;
    case SheetField::kVulnerable:
      return &text.vulnerable;
    case SheetField::kImmune:
      return &text.immune;
    case SheetField::kNotes:
      return &text.notes;
    case SheetField::kSkill:
      return &text.skill;
    case SheetField::kProficiencies:
      return &text.proficiencies;
    case SheetField::kStrength:
      return &text.strength;
    case SheetField::kDexterity:
      return &text.dexterity;
    case SheetField::kConstitution:
      return &text.constitution;
    case SheetField::kIntelligence:
      return &text.intelligence;
    case SheetField::kWisdom:
      return &text.wisdom;
    case SheetField::kCharisma:
      return &text.charisma;
    case SheetField::kSaveProficiencies:
      return &text.save_proficiencies;
    case SheetField::kAutoHp:
    case SheetField::kAbilityMode:
    case SheetField::kEquipWeapon:
    case SheetField::kEquipArmor:
      return nullptr;
    case SheetField::kSpellList:
      return &text.spell_list_raw;
    case SheetField::kSpellSlots:
      return &text.spell_slots_raw;
  }
  return nullptr;
}

auto SheetFieldTextLimit(SheetField field) -> std::size_t {
  switch (field) {
    case SheetField::kDamage:
      return 64;
    case SheetField::kResist:
    case SheetField::kVulnerable:
    case SheetField::kImmune:
      return 128;
    case SheetField::kNotes:
      return 512;
    case SheetField::kProficiencies:
    case SheetField::kSaveProficiencies:
      return kMaxSkillListBytes;
    case SheetField::kSpellSlots:
    case SheetField::kSpellList:
      // «1:4 2:3 ... 9:1» (35 байт) и id вида «finger_of_death».
      return 64;
    case SheetField::kAutoHp:
    case SheetField::kAbilityMode:
    case SheetField::kEquipWeapon:
    case SheetField::kEquipArmor:
      return 0;
    default:
      return 12;
  }
}

auto SheetFieldBounds(SheetField field) -> std::optional<SheetNumberBounds> {
  switch (field) {
    case SheetField::kAc:
      return SheetNumberBounds{.minimum = 1, .maximum = 1000};
    case SheetField::kSpeed:
    case SheetField::kSwim:
    case SheetField::kClimb:
      return SheetNumberBounds{.minimum = 0, .maximum = 1000};
    case SheetField::kAttack:
    case SheetField::kSave:
    case SheetField::kInitiative:
    case SheetField::kSkill:
      return SheetNumberBounds{
          .minimum = -100,
          .maximum = 100,
          .allow_negative = true,
      };
    case SheetField::kTempHp:
      return SheetNumberBounds{.minimum = 0, .maximum = 1000};
    case SheetField::kCon:
      return SheetNumberBounds{
          .minimum = -kMaxConModifier,
          .maximum = kMaxConModifier,
          .allow_negative = true,
      };
    case SheetField::kRange:
    case SheetField::kDarkvision:
    case SheetField::kHitDiceCount:
      return SheetNumberBounds{.minimum = 0, .maximum = 1000};
    case SheetField::kMaxHp:
      return SheetNumberBounds{.minimum = 1, .maximum = 1000000};
    case SheetField::kStrength:
    case SheetField::kDexterity:
    case SheetField::kConstitution:
    case SheetField::kIntelligence:
    case SheetField::kWisdom:
    case SheetField::kCharisma:
      return SheetNumberBounds{
          .minimum = kMinAbilityScore,
          .maximum = kMaxAbilityScore,
      };
    case SheetField::kHitDie:
    case SheetField::kDamage:
    case SheetField::kResist:
    case SheetField::kVulnerable:
    case SheetField::kImmune:
    case SheetField::kNotes:
    case SheetField::kProficiencies:
    case SheetField::kAutoHp:
    case SheetField::kAbilityMode:
    case SheetField::kSaveProficiencies:
    case SheetField::kEquipWeapon:
    case SheetField::kEquipArmor:
    case SheetField::kSpellSlots:
    case SheetField::kSpellList:
      return std::nullopt;
  }
  return std::nullopt;
}

auto SheetFieldLocked(const SheetText& text, SheetField field) -> bool {
  if (field != SheetField::kCon && field != SheetField::kSkill) {
    return false;
  }
  return text.ability_mode == "да" || text.ability_mode == "1";
}

auto SheetPageOf(SheetField field) -> SheetPage {
  if (field >= SheetField::kSpellSlots) {
    return SheetPage::kSpells;
  }
  if (field >= SheetField::kEquipWeapon) {
    return SheetPage::kEquipment;
  }
  return field >= SheetField::kStrength ? SheetPage::kAbilities
                                        : SheetPage::kMain;
}

auto FirstSheetField(SheetPage page) -> SheetField {
  switch (page) {
    case SheetPage::kAbilities:
      return SheetField::kStrength;
    case SheetPage::kEquipment:
      return SheetField::kEquipWeapon;
    case SheetPage::kSpells:
      return SheetField::kSpellSlots;
    case SheetPage::kMain:
      break;
  }
  return SheetField::kAc;
}

auto StepSheetField(SheetField field, int delta) -> SheetField {
  const int count = kSheetFieldCount;
  int index = static_cast<int>(field) + delta;
  index = ((index % count) + count) % count;
  return static_cast<SheetField>(index);
}

auto NextSheetPage(SheetPage page, int delta) -> SheetPage {
  int index = static_cast<int>(page) + delta;
  index = ((index % kSheetPageCount) + kSheetPageCount) % kSheetPageCount;
  return static_cast<SheetPage>(index);
}

auto ParseSpellSlots(std::string_view text,
                     std::array<int, kMaxSpellSlots>& slots_max,
                     std::array<int, kMaxSpellSlots>& slots_used) -> bool {
  slots_max.fill(0);
  slots_used.fill(0);
  if (text.empty()) {
    return true;
  }
  std::string rest(text);
  rest += ' ';
  std::size_t cursor = 0;
  while (cursor < rest.size()) {
    while (
        cursor < rest.size() &&
        (rest[cursor] == ' ' || rest[cursor] == ',' || rest[cursor] == ';')) {
      ++cursor;
    }
    if (cursor >= rest.size()) {
      break;
    }
    std::size_t end = cursor;
    while (end < rest.size() && rest[end] != ' ' && rest[end] != ',' &&
           rest[end] != ';') {
      ++end;
    }
    const std::string_view token =
        std::string_view(rest).substr(cursor, end - cursor);
    std::size_t colon = 0;
    while (colon < token.size() && token[colon] != ':') {
      ++colon;
    }
    int level = 0;
    int maximum = 0;
    if (colon >= token.size() ||
        !ParseBounded(token.substr(0, colon), 1, kMaxSpellSlots, level) ||
        !ParseBounded(token.substr(colon + 1), 0, 99, maximum)) {
      return false;
    }
    slots_max[static_cast<std::size_t>(level - 1)] = maximum;
    cursor = end;
  }
  return true;
}

[[nodiscard]] auto FormatSpellSlots(
    const std::array<int, kMaxSpellSlots>& slots_max,
    const std::array<int, kMaxSpellSlots>& slots_used) -> std::string {
  (void)slots_used;
  std::string text;
  for (int level = 1; level <= kMaxSpellSlots; ++level) {
    const int maximum = slots_max[static_cast<std::size_t>(level - 1)];
    if (maximum <= 0) {
      continue;
    }
    if (!text.empty()) {
      text += ' ';
    }
    text += std::to_string(level) + ':' + std::to_string(maximum);
  }
  return text;
}

}  // namespace dnd
