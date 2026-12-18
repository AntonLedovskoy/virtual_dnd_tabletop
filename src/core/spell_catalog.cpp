#include "core/spell_catalog.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <utility>

#include "core/abilities.h"
#include "core/aoe.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/light.h"

namespace dnd {
namespace {

auto ParseInt(std::string_view text, int& value) -> bool {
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

auto ErrorAt(const ContentSection& section, int line, std::string_view message)
    -> std::string {
  return "строка " + std::to_string(line) + ": «[" + std::string(section.type) +
         " " + section.id + "]»: " + std::string(message);
}

auto Require(const ContentSection& section, std::string_view key,
             std::string& error) -> const ContentEntry* {
  const ContentEntry* entry = section.Find(key);
  if (entry == nullptr) {
    error = ErrorAt(section, section.line,
                    "нет обязательного поля «" + std::string(key) + "»");
  }
  return entry;
}

auto SpellError(const ContentSection& section, std::string_view message,
                std::string& error) -> bool {
  error = ErrorAt(section, section.line, message);
  return false;
}

auto ParseBool(std::string_view text, bool& value) -> bool {
  if (text == "1" || text == "true" || text == "да") {
    value = true;
    return true;
  }
  if (text == "0" || text == "false" || text == "нет") {
    value = false;
    return true;
  }
  return false;
}

auto ParseSpellSchool(std::string_view text, SpellSchool& school) -> bool {
  if (text == "abjuration") {
    school = SpellSchool::kAbjuration;
  } else if (text == "conjuration") {
    school = SpellSchool::kConjuration;
  } else if (text == "divination") {
    school = SpellSchool::kDivination;
  } else if (text == "enchantment") {
    school = SpellSchool::kEnchantment;
  } else if (text == "evocation") {
    school = SpellSchool::kEvocation;
  } else if (text == "illusion") {
    school = SpellSchool::kIllusion;
  } else if (text == "necromancy") {
    school = SpellSchool::kNecromancy;
  } else if (text == "transmutation") {
    school = SpellSchool::kTransmutation;
  } else {
    return false;
  }
  return true;
}

auto ParseCastTime(std::string_view text, CastTimeKind& cast_time) -> bool {
  if (text == "action") {
    cast_time = CastTimeKind::kAction;
  } else if (text == "bonus") {
    cast_time = CastTimeKind::kBonusAction;
  } else if (text == "reaction") {
    cast_time = CastTimeKind::kReaction;
  } else if (text == "minute") {
    cast_time = CastTimeKind::kMinute;
  } else {
    return false;
  }
  return true;
}

auto ParseSpellArea(std::string_view text, SpellAreaKind& area) -> bool {
  if (text == "none") {
    area = SpellAreaKind::kNone;
  } else if (text == "circle") {
    area = SpellAreaKind::kCircle;
  } else if (text == "cone") {
    area = SpellAreaKind::kCone;
  } else if (text == "line") {
    area = SpellAreaKind::kLine;
  } else {
    return false;
  }
  return true;
}

auto ParseLightOverride(std::string_view text, std::uint8_t& value) -> bool {
  if (text == "none" || text.empty()) {
    value = 0;
  } else if (text == "dim") {
    value = static_cast<std::uint8_t>(LightLevel::kDim);
  } else if (text == "bright") {
    value = static_cast<std::uint8_t>(LightLevel::kBright);
  } else {
    return false;
  }
  return true;
}

auto ParseObscurement(std::string_view text, Obscurement& value) -> bool {
  if (text == "none" || text.empty()) {
    value = Obscurement::kNone;
  } else if (text == "light") {
    value = Obscurement::kLight;
  } else if (text == "heavy") {
    value = Obscurement::kHeavy;
  } else {
    return false;
  }
  return true;
}

// Разбирает профиль из секции контента. Незнакомый ключ отсекает ParseContent
// по схеме SpellContentSchemas; здесь — диапазоны, кости, типы урона.
auto ParseSpellProfile(const ContentSection& section, SpellProfile& profile,
                       std::string& error) -> bool {
  const ContentEntry* entry = Require(section, "name", error);
  if (entry == nullptr) {
    return false;
  }
  if (entry->value.empty()) {
    return SpellError(section, "пустое имя заклинания", error);
  }
  if (entry->value.size() > kMaxSpellNameBytes) {
    return SpellError(section, "имя заклинания слишком длинное", error);
  }
  profile.name = entry->value;

  int level = 0;
  if (const ContentEntry* level_entry = section.Find("level");
      level_entry != nullptr) {
    if (!ParseInt(level_entry->value, level) || level < 0 ||
        level > kMaxSpellLevel) {
      return SpellError(section, "уровень заклинания — целое 0..9", error);
    }
  }
  profile.level = level;

  if (const ContentEntry* school_entry = section.Find("school");
      school_entry != nullptr) {
    SpellSchool school = SpellSchool::kEvocation;
    if (!ParseSpellSchool(school_entry->value, school)) {
      return SpellError(
          section,
          std::string("неизвестная школа «") + school_entry->value + "»",
          error);
    }
    profile.school = school;
  }

  if (const ContentEntry* cast_entry = section.Find("cast");
      cast_entry != nullptr) {
    CastTimeKind cast_time = CastTimeKind::kAction;
    if (!ParseCastTime(cast_entry->value, cast_time)) {
      return SpellError(
          section, "время сотворения — action/bonus/reaction/minute", error);
    }
    profile.cast_time = cast_time;
  }

  int range_cells = 0;
  if (const ContentEntry* range_entry = section.Find("range_cells");
      range_entry != nullptr) {
    if (!ParseInt(range_entry->value, range_cells) || range_cells < 0 ||
        range_cells > kMaxLightCells) {
      return SpellError(section, "дистанция — целое 0..1000 клеток", error);
    }
  }
  profile.range_cells = range_cells;

  if (const ContentEntry* area_entry = section.Find("area");
      area_entry != nullptr) {
    SpellAreaKind area = SpellAreaKind::kNone;
    if (!ParseSpellArea(area_entry->value, area)) {
      return SpellError(section, "площадь — none/circle/cone/line", error);
    }
    profile.area = area;
  }

  int area_size = 0;
  if (const ContentEntry* size_entry = section.Find("area_size");
      size_entry != nullptr) {
    if (!ParseInt(size_entry->value, area_size) || area_size < 0 ||
        area_size > kMaxAoeRadius) {
      return SpellError(section, "размер площади — целое 0..24", error);
    }
  }
  profile.area_size_cells = area_size;

  int area_width = 1;
  if (const ContentEntry* width_entry = section.Find("area_width");
      width_entry != nullptr) {
    if (!ParseInt(width_entry->value, area_width) || area_width < 1 ||
        area_width > kMaxAoeWidth) {
      return SpellError(section, "ширина площади — целое 1..8", error);
    }
  }
  profile.area_width_cells = area_width;

  int attack = 0;
  if (const ContentEntry* attack_entry = section.Find("attack");
      attack_entry != nullptr) {
    if (!ParseInt(attack_entry->value, attack) ||
        (attack != 0 && attack != 1)) {
      return SpellError(section, "поле attack — 0 или 1", error);
    }
  }
  profile.attack_roll = attack != 0;

  if (const ContentEntry* save_entry = section.Find("save");
      save_entry != nullptr) {
    if (!save_entry->value.empty()) {
      const std::optional<Ability> ability = ParseAbility(save_entry->value);
      if (!ability.has_value()) {
        return SpellError(section,
                          "неизвестная характеристика спасброска: «" +
                              std::string(save_entry->value) + "»",
                          error);
      }
      profile.save_ability = *ability;
    }
  }

  if (const ContentEntry* damage_entry = section.Find("damage");
      damage_entry != nullptr) {
    if (!damage_entry->value.empty()) {
      DiceExpression expression;
      if (!ParseDiceExpression(damage_entry->value, expression) ||
          damage_entry->value.size() > kMaxSpellDamageLength) {
        return SpellError(section,
                          "некорректное выражение урона: «" +
                              std::string(damage_entry->value) + "»",
                          error);
      }
    }
    profile.damage = damage_entry->value;
  }

  if (const ContentEntry* type_entry = section.Find("damage_type");
      type_entry != nullptr) {
    if (!type_entry->value.empty()) {
      const std::optional<DamageType> type = ParseDamageType(type_entry->value);
      if (!type.has_value()) {
        return SpellError(
            section,
            "неизвестный тип урона: «" + std::string(type_entry->value) + "»",
            error);
      }
      profile.damage_type = *type;
    }
  }

  bool half_on_save = false;
  if (const ContentEntry* half_entry = section.Find("half_on_save");
      half_entry != nullptr) {
    if (!ParseBool(half_entry->value, half_on_save)) {
      return SpellError(section, "поле half_on_save — 0 или 1", error);
    }
  }
  profile.half_on_save = half_on_save;

  bool healing = false;
  if (const ContentEntry* heal_entry = section.Find("heal");
      heal_entry != nullptr) {
    if (!ParseBool(heal_entry->value, healing)) {
      return SpellError(section, "поле heal — 0 или 1", error);
    }
  }
  profile.healing = healing;

  if (const ContentEntry* conditions_entry = section.Find("conditions");
      conditions_entry != nullptr) {
    if (conditions_entry->value.size() > kMaxSpellNotesLength) {
      return SpellError(section, "слишком длинный список состояний", error);
    }
    profile.conditions = conditions_entry->value;
  }

  int duration_seconds = 0;
  if (const ContentEntry* duration_entry = section.Find("duration_seconds");
      duration_entry != nullptr) {
    if (!ParseInt(duration_entry->value, duration_seconds) ||
        duration_seconds < 0 || duration_seconds > kMaxConditionSeconds) {
      return SpellError(section, "длительность — целое 0..604800 секунд",
                        error);
    }
  }
  profile.duration_seconds = duration_seconds;

  bool concentration = false;
  if (const ContentEntry* conc_entry = section.Find("concentration");
      conc_entry != nullptr) {
    if (!ParseBool(conc_entry->value, concentration)) {
      return SpellError(section, "поле concentration — 0 или 1", error);
    }
  }
  profile.concentration = concentration;

  bool self_only = false;
  if (const ContentEntry* self_entry = section.Find("self");
      self_entry != nullptr) {
    if (!ParseBool(self_entry->value, self_only)) {
      return SpellError(section, "поле self — 0 или 1", error);
    }
  }
  profile.self_only = self_only;

  bool cantrip = false;
  if (const ContentEntry* cantrip_entry = section.Find("cantrip");
      cantrip_entry != nullptr) {
    if (!ParseBool(cantrip_entry->value, cantrip)) {
      return SpellError(section, "поле cantrip — 0 или 1", error);
    }
  }
  profile.cantrip = cantrip;

  for (int slot = 1; slot <= kMaxSpellLevel; ++slot) {
    const std::string key = "damage_" + std::to_string(slot);
    if (const ContentEntry* scaling_entry = section.Find(key);
        scaling_entry != nullptr) {
      if (!scaling_entry->value.empty()) {
        DiceExpression expression;
        if (!ParseDiceExpression(scaling_entry->value, expression) ||
            scaling_entry->value.size() > kMaxSpellDamageLength) {
          return SpellError(section,
                            "некорректное усиление: «" +
                                std::string(scaling_entry->value) + "»",
                            error);
        }
      }
      profile.scaling[static_cast<std::size_t>(slot - 1)] =
          scaling_entry->value;
    }
  }

  if (const ContentEntry* light_entry = section.Find("light");
      light_entry != nullptr) {
    std::uint8_t light_override = 0;
    if (!ParseLightOverride(light_entry->value, light_override)) {
      return SpellError(section, "поле light — none/bright/dim", error);
    }
    profile.light_override = light_override;
  }

  if (const ContentEntry* obsc_entry = section.Find("obscurement");
      obsc_entry != nullptr) {
    Obscurement obscurement = Obscurement::kNone;
    if (!ParseObscurement(obsc_entry->value, obscurement)) {
      return SpellError(section, "поле obscurement — none/light/heavy", error);
    }
    profile.effect_obscurement = obscurement;
  }

  if (const ContentEntry* classes_entry = section.Find("classes");
      classes_entry != nullptr) {
    if (classes_entry->value.size() > kMaxSpellClassesLength) {
      return SpellError(section, "слишком длинный список классов", error);
    }
  }
  if (const ContentEntry* description_entry = section.Find("description");
      description_entry != nullptr) {
    if (description_entry->value.size() > kMaxSpellDescriptionLength) {
      return SpellError(section, "слишком длинное описание", error);
    }
  }
  if (const ContentEntry* notes_entry = section.Find("notes");
      notes_entry != nullptr) {
    if (notes_entry->value.size() > kMaxSpellNotesLength) {
      return SpellError(section, "слишком длинные заметки", error);
    }
    profile.notes = notes_entry->value;
  }

  return true;
}

}  // namespace

auto SpellContentSchemas() -> std::span<const ContentSchema> {
  static constexpr std::array<std::string_view, 33> spell_keys = {
      "name",          "level",    "school",     "cast",
      "range_cells",   "area",     "area_size",  "area_width",
      "attack",        "save",     "damage",     "damage_type",
      "half_on_save",  "heal",     "conditions", "duration_seconds",
      "concentration", "self",     "cantrip",    "damage_1",
      "damage_2",      "damage_3", "damage_4",   "damage_5",
      "damage_6",      "damage_7", "damage_8",   "damage_9",
      "obscurement",   "light",    "classes",    "description",
      "notes"};
  static constexpr std::array<ContentSchema, 1> spell_schemas{{
      ContentSchema{.type = "spell", .keys = spell_keys},
  }};
  return spell_schemas;
}

auto ParseSpellCatalog(const ContentFile& file, std::string& error)
    -> std::optional<SpellCatalog> {
  SpellCatalog catalog;
  std::vector<std::string> ids;
  for (const ContentSection& section : file.sections) {
    if (section.type != "spell") {
      continue;
    }
    if (section.id.empty()) {
      error = "строка " + std::to_string(section.line) +
              ": пустой id секции [spell]";
      return std::nullopt;
    }
    if (section.id.size() > kMaxSpellIdBytes) {
      error = ErrorAt(section, section.line, "слишком длинный id заклинания");
      return std::nullopt;
    }
    SpellProfile profile;
    if (!ParseSpellProfile(section, profile, error)) {
      return std::nullopt;
    }
    if (std::find(ids.begin(), ids.end(), section.id) !=  // NOLINT(modernize-use-ranges)
        ids.end()) {  // NOLINT(modernize-use-ranges)
      error =
          ErrorAt(section, section.line, "повтор id «[" + section.id + "]»");
      return std::nullopt;
    }
    ids.push_back(section.id);
    catalog.spells.push_back(
        SpellTemplate{.id = section.id, .profile = std::move(profile)});
  }
  return catalog;
}

auto ParseSpellContent(std::string_view text, std::string& error)
    -> std::optional<SpellCatalog> {
  ContentFile file;
  if (!ParseContent(text, SpellContentSchemas(), file, error)) {
    return std::nullopt;
  }
  return ParseSpellCatalog(file, error);
}

auto DefaultSpells() -> const std::vector<SpellTemplate>& {
  // NOLINTNEXTLINE(readability-identifier-naming)
  static const std::vector<SpellTemplate> kSpells{
      // Заговор: атака 1d10 огонь, дистанция 6. Усиление по уровню заклинателя
      // (5/11/17) без ячеек — множитель костей в GameServer::CastSpellLevel.
      SpellTemplate{.id = "fire_bolt",
                    .profile = SpellProfile{.name = "Огненный снаряд",
                                            .level = 0,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 6,
                                            .damage = "1d10",
                                            .damage_type = DamageType::kFire,
                                            .attack_roll = true,
                                            .cantrip = true}},
      // Заговор: атака 1d8 холод, дистанция 3.
      SpellTemplate{.id = "ray_of_frost",
                    .profile = SpellProfile{.name = "Луч холода",
                                            .level = 0,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 3,
                                            .damage = "1d8",
                                            .damage_type = DamageType::kCold,
                                            .attack_roll = true,
                                            .cantrip = true}},
      // Заговор без урона: «рука мага», дистанция 6 — только эффект.
      SpellTemplate{.id = "mage_hand",
                    .profile = SpellProfile{.name = "Рука мага",
                                            .level = 0,
                                            .school = SpellSchool::kConjuration,
                                            .range_cells = 6,
                                            .cantrip = true}},
      // Заговор света: яркий свет на клетке (для тумана войны).
      SpellTemplate{
          .id = "light",
          .profile = SpellProfile{.name = "Свет",
                                  .level = 0,
                                  .school = SpellSchool::kEvocation,
                                  .range_cells = 6,
                                  .cantrip = true,
                                  .light_override = static_cast<std::uint8_t>(
                                      LightLevel::kBright)}},
      // 1-й уровень: 3×1d4+1 силой, без атаки и спасброска — всегда попадает.
      SpellTemplate{.id = "magic_missile",
                    .profile = SpellProfile{.name = "Магический снаряд",
                                            .level = 1,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 6,
                                            .damage = "1d4+1",
                                            .damage_type = DamageType::kForce}},
      // 1-й уровень: лечение 1d8 + мод характеристики колдовства.
      SpellTemplate{.id = "cure_wounds",
                    .profile = SpellProfile{.name = "Лечение ран",
                                            .level = 1,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 1,
                                            .damage = "1d8",
                                            .healing = true,
                                            .self_only = true}},
      // 1-й уровень: конус 2 клетки, 3d6 огонь, спас Ловкости, половина.
      SpellTemplate{.id = "burning_hands",
                    .profile = SpellProfile{.name = "Горящие руки",
                                            .level = 1,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 1,
                                            .area = SpellAreaKind::kCone,
                                            .area_size_cells = 2,
                                            .damage = "3d6",
                                            .damage_type = DamageType::kFire,
                                            .save_ability = Ability::kDexterity,
                                            .half_on_save = true}},
      // 3-й уровень: сфера радиусом 4 клетки, 8d6 огонь, спас Ловкости.
      SpellTemplate{.id = "fireball",
                    .profile = SpellProfile{.name = "Огненный шар",
                                            .level = 3,
                                            .school = SpellSchool::kEvocation,
                                            .range_cells = 6,
                                            .area = SpellAreaKind::kCircle,
                                            .area_size_cells = 4,
                                            .damage = "8d6",
                                            .damage_type = DamageType::kFire,
                                            .save_ability = Ability::kDexterity,
                                            .half_on_save = true}},
      // 3-й уровень: концентрация, «себя», 60 секунд (10 раундов), без урона.
      SpellTemplate{
          .id = "haste",
          .profile = SpellProfile{.name = "Ускорение",
                                  .level = 3,
                                  .school = SpellSchool::kTransmutation,
                                  .range_cells = 0,
                                  .duration_seconds = 60,
                                  .concentration = true,
                                  .self_only = true}},
      // 7-й уровень: 7d8+30 некротика, спас Телосложения, половина.
      SpellTemplate{
          .id = "finger_of_death",
          .profile = SpellProfile{.name = "Палец смерти",
                                  .level = 7,
                                  .school = SpellSchool::kNecromancy,
                                  .range_cells = 6,
                                  .damage = "7d8+30",
                                  .damage_type = DamageType::kNecrotic,
                                  .save_ability = Ability::kConstitution,
                                  .half_on_save = true}},
  };
  return kSpells;
}

}  // namespace dnd
