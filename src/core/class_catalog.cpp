#include "core/class_catalog.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <sstream>
#include <unordered_set>

#include "core/abilities.h"
#include "core/content_parser.h"
#include "core/damage.h"
#include "core/light.h"
#include "core/skills.h"

namespace dnd {
namespace {
constexpr std::array<std::string_view, 11> kKeys = {
    "name",  "hit_die", "saves",    "skills", "spellcasting",  "subclass_level",
    "armor", "weapons", "features", "slots",  "skill_options",
};
constexpr std::array<std::string_view, 5> kSubclassKeys = {
    "name", "class", "features", "spellcasting", "slots",
};
constexpr std::array<std::string_view, 7> kSpeciesKeys = {
    "name", "size", "speed", "darkvision", "resist", "vulnerable", "immune",
};
constexpr std::array<std::string_view, 4> kBackgroundKeys = {
    "name",
    "skills",
    "bonuses",
    "feat",
};
constexpr std::array<std::string_view, 6> kFeatKeys = {
    "name", "category", "skills", "saves", "hp_per_level", "bonuses",
};
constexpr std::array kSchemas = {
    ContentSchema{"species", kSpeciesKeys},
    ContentSchema{"background", kBackgroundKeys},
    ContentSchema{"feat", kFeatKeys},
    ContentSchema{"class", kKeys},
    ContentSchema{"subclass", kSubclassKeys},
};

auto Number(std::string_view text, int min, int max, int& result) -> bool {
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto parsed = std::from_chars(begin, end, result);
  return parsed.ec == std::errc{} && parsed.ptr == end && result >= min &&
         result <= max;
}

auto ReadOrigin(const ContentSection& section, OriginCatalog& catalog) -> bool {
  const auto field = [&](std::string_view key) -> std::string {
    const auto* item = section.Find(key);
    return item ? item->value : "";
  };
  const auto name = field("name");
  if (name.empty() || name.size() > 256) {
    return false;
  }
  if (section.type == "species") {
    SpeciesProfile profile;
    profile.name = name;
    constexpr std::array<std::string_view, 6> sizes = {
        "tiny", "small", "medium", "large", "huge", "gargantuan",
    };
    const auto* const size = std::ranges::find(sizes, field("size"));
    if (size == sizes.end() ||
        !Number(field("speed"), 1, 1000, profile.speed) ||
        ((section.Find("darkvision") != nullptr) &&
         !Number(field("darkvision"), 0, kMaxLightCells,
                 profile.darkvision_cells)) ||
        !ParseDamageTypeList(field("resist"), profile.resist) ||
        !ParseDamageTypeList(field("immune"), profile.immune) ||
        !ParseDamageTypeList(field("vulnerable"), profile.vulnerable)) {
      return false;
    }
    profile.size = static_cast<CreatureSize>(size - sizes.begin());
    catalog.species.insert_or_assign(section.id, profile);
    return true;
  }
  FeatProfile effects;
  effects.name = name;
  const auto skills = ParseSkillMask(field("skills"));
  const auto saves = ParseSaveMask(field("saves"));
  if (!skills || !saves ||
      ((section.Find("hp_per_level") != nullptr) &&
       !Number(field("hp_per_level"), 0, 100, effects.hp_per_level))) {
    return false;
  }
  effects.skills = *skills;
  effects.saves = *saves;
  std::istringstream input(field("bonuses"));
  std::string word;
  int total = 0;
  while (input >> word) {
    const auto split = word.find(':');
    const auto ability = ParseAbility(word.substr(0, split));
    if (!ability || split == std::string::npos) {
      return false;
    }
    auto& bonus = effects.ability_bonuses[static_cast<std::size_t>(*ability)];
    if (bonus != 0 || !Number(word.substr(split + 1), 1, 2, bonus)) {
      return false;
    }
    total += bonus;
  }
  if (section.type == "background") {
    if (total != 3 || std::popcount(*skills) != 2) {
      return false;
    }
    catalog.backgrounds.insert_or_assign(
        section.id, OriginCatalog::Background{effects, field("feat")});
    return true;
  }
  using Category = OriginCatalog::Category;
  const auto category = field("category");
  if (category != "origin" && category != "general" && category != "epic") {
    return false;
  }
  auto kind = Category::kGeneral;
  if (category == "origin") {
    kind = Category::kOrigin;
  }
  if (category == "epic") {
    kind = Category::kEpic;
  }
  catalog.feats.insert_or_assign(section.id,
                                 OriginCatalog::Feat{effects, kind});
  return true;
}

auto ReadFeature(std::string_view word) -> std::optional<ClassFeature> {
  const auto colon = word.find(':');
  int level = 0;
  if (colon == std::string_view::npos ||
      !Number(word.substr(0, colon), 1, kMaxLevel, level)) {
    return std::nullopt;
  }
  word.remove_prefix(colon + 1);
  if (word == "asi") {
    return ClassFeature{level, ClassEffect::kAsi};
  }
  if (word == "epic_boon") {
    return ClassFeature{level, ClassEffect::kEpicBoon};
  }
  if (word == "spell_slots") {
    return ClassFeature{level, ClassEffect::kSpellSlots};
  }
  constexpr std::string_view attack_prefix = "extra_attack=";
  constexpr std::string_view defense_prefix = "unarmored_ac=";
  int count = 0;
  if (word.starts_with(attack_prefix) &&
      Number(word.substr(attack_prefix.size()), 2, 4, count)) {
    return ClassFeature{level, ClassEffect::kExtraAttack, count};
  }
  if (word.starts_with(defense_prefix)) {
    const auto ability = ParseAbility(word.substr(defense_prefix.size()));
    if (ability == Ability::kConstitution || ability == Ability::kWisdom) {
      return ClassFeature{level, ClassEffect::kUnarmoredAc, 0, ability};
    }
  }
  return std::nullopt;
}

auto ReadFeatures(const std::string& value, ClassProgression& entry) -> bool {
  std::istringstream input(value);
  std::string word;
  while (input >> word) {
    const auto feature = ReadFeature(word);
    if (!feature || (!entry.features.empty() &&
                     feature->level < entry.features.back().level)) {
      return false;
    }
    for (const auto& other : entry.features) {
      if (other.effect == feature->effect &&
          (other.level == feature->level ||
           (feature->effect != ClassEffect::kAsi &&
            feature->attacks <= other.attacks))) {
        return false;
      }
    }
    entry.features.push_back(*feature);
  }
  return !entry.features.empty();
}

// Строка задаёт полную замену ячеек с указанного уровня до следующей записи.
auto ReadSlots(const std::string& value, int first_level,
               ClassProgression& entry) -> bool {
  if (value.empty() || value.back() == ';') {
    return false;
  }
  std::istringstream rows(value);
  std::string row;
  int previous = 0;
  while (std::getline(rows, row, ';')) {
    std::istringstream input(row);
    std::string word;
    int level = 0;
    if (!(input >> word) || !Number(word, previous + 1, kMaxLevel, level) ||
        (previous == 0 && level != first_level)) {
      return false;
    }
    std::array<int, kMaxSpellSlots> slots{};
    int circle = 0;
    while (input >> word) {
      const auto colon = word.find(':');
      int index = 0;
      if (colon == std::string_view::npos ||
          !Number(word.substr(0, colon), 1, kMaxSpellSlots, index) ||
          index != circle + 1 ||
          !Number(word.substr(colon + 1), 1, 99, slots[circle])) {
        return false;
      }
      ++circle;
    }
    if (circle == 0) {
      return false;
    }
    std::fill(entry.slots.begin() + level - 1, entry.slots.end(), slots);
    previous = level;
  }
  return previous != 0;
}

auto ReadEntry(const ContentSection& section, ClassProgression& entry,
               std::string& error) -> bool {
  const auto fail = [&](std::string_view key) -> bool {
    const auto* field = section.Find(key);
    error = "строка " + std::to_string(field ? field->line : section.line) +
            ", " + section.type + " " + section.id + ": проверьте поле " +
            std::string(key);
    return false;
  };
  if (section.Find("name") == nullptr || section.Find("name")->value.empty()) {
    return fail("name");
  }
  entry.id = section.id;
  entry.name = section.Find("name")->value;
  const auto* casting_field = section.Find("spellcasting");
  if (casting_field != nullptr && casting_field->value != "none") {
    entry.spellcasting = ParseAbility(casting_field->value);
    if (!entry.spellcasting) {
      return fail("spellcasting");
    }
  }
  const auto* features = section.Find("features");
  if (features != nullptr && !ReadFeatures(features->value, entry)) {
    return fail("features");
  }
  const auto feature = std::ranges::find(
      entry.features, ClassEffect::kSpellSlots, &ClassFeature::effect);
  if ((feature != entry.features.end()) != entry.spellcasting.has_value()) {
    return fail("features");
  }
  const auto* slots = section.Find("slots");
  if (entry.spellcasting) {
    if (slots == nullptr || !ReadSlots(slots->value, feature->level, entry)) {
      return fail("slots");
    }
  } else if (slots != nullptr) {
    return fail("slots");
  }
  return true;
}

auto ReadClass(const ContentSection& section, ClassTemplate& entry,
               std::string& error) -> bool {
  const auto fail = [&](std::string_view key) -> bool {
    const auto* field = section.Find(key);
    error = "строка " + std::to_string(field ? field->line : section.line) +
            ", класс " + section.id + ": проверьте поле " + std::string(key);
    return false;
  };
  for (const auto key : kKeys) {
    const auto* field = section.Find(key);
    if (key != "slots" && key != "skill_options" &&
        (field == nullptr || field->value.empty())) {
      return fail(key);
    }
  }
  entry.armor = section.Find("armor")->value;
  entry.weapons = section.Find("weapons")->value;
  const auto die = ParseHitDie(section.Find("hit_die")->value);
  if (!die) {
    return fail("hit_die");
  }
  entry.hit_die = *die;
  if (!Number(section.Find("skills")->value, 1, 18, entry.skills)) {
    return fail("skills");
  }
  if (const auto* field = section.Find("skill_options")) {
    const auto mask = ParseSkillMask(field->value);
    if (!mask || std::popcount(*mask) < entry.skills) {
      return fail("skill_options");
    }
    entry.skill_options = *mask;
  }
  if (!Number(section.Find("subclass_level")->value, 1, kMaxLevel,
              entry.subclass_level)) {
    return fail("subclass_level");
  }
  std::istringstream saves(section.Find("saves")->value);
  std::string word;
  for (int i = 0; i < 2; ++i) {
    if (!(saves >> word)) {
      return fail("saves");
    }
    const auto ability = ParseAbility(word);
    if (!ability || (entry.saves & AbilitySaveBit(*ability)) != 0) {
      return fail("saves");
    }
    entry.saves |= AbilitySaveBit(*ability);
  }
  if (saves >> word) {
    return fail("saves");
  }
  return ReadEntry(section, entry, error);
}

auto Compatible(const ClassTemplate& parent, const ClassProgression& child)
    -> bool {
  for (const auto& feature : child.features) {
    if (feature.level < parent.subclass_level) {
      return false;
    }
    for (const auto& other : parent.features) {
      if (other.effect == feature.effect &&
          (feature.effect != ClassEffect::kAsi ||
           feature.level == other.level) &&
          feature.effect != ClassEffect::kExtraAttack) {
        return false;
      }
    }
  }
  return true;
}
}  // namespace

auto ParseClassContent(std::string_view text, std::string& error,
                       std::vector<ClassTemplate> classes,
                       OriginCatalog* origins)
    -> std::optional<std::vector<ClassTemplate>> {
  OriginCatalog merged = (origins != nullptr) ? *origins : OriginCatalog{};
  ContentFile file;
  error.clear();
  if (!ParseContent(text, kSchemas, file, error)) {
    return std::nullopt;
  }
  if (file.sections.empty()) {
    error = "Нет секций class";
    return std::nullopt;
  }

  std::unordered_set<std::string> ids;
  for (const auto& section : file.sections) {
    if (!ids.insert(section.type + ":" + section.id).second) {
      error =
          "строка " + std::to_string(section.line) + ": повтор " + section.id;
      return std::nullopt;
    }
    if (section.type != "class") {
      if (section.type != "subclass" && !ReadOrigin(section, merged)) {
        error = "строка " + std::to_string(section.line) + ": проверьте " +
                section.type + " " + section.id;
        return std::nullopt;
      }
      continue;
    }
    ClassTemplate entry;
    if (!ReadClass(section, entry, error)) {
      return std::nullopt;
    }
    const auto existing =
        std::ranges::find(classes, entry.id, &ClassTemplate::id);
    if (existing == classes.end()) {
      classes.push_back(std::move(entry));
    } else {
      entry.subclasses = std::move(existing->subclasses);
      *existing = std::move(entry);
    }
  }
  for (const auto& section : file.sections) {
    if (section.type != "subclass") {
      continue;
    }
    const auto* ref = section.Find("class");
    const auto parent = ref != nullptr ? std::ranges::find(classes, ref->value,
                                                           &ClassTemplate::id)
                                       : classes.end();
    if (parent == classes.end()) {
      error = "строка " +
              std::to_string(ref != nullptr ? ref->line : section.line) +
              ": неизвестный класс подкласса " + section.id;
      return std::nullopt;
    }
    ClassProgression child;
    if (!ReadEntry(section, child, error)) {
      return std::nullopt;
    }
    for (auto& entry : classes) {
      std::erase_if(entry.subclasses, [&](const auto& old) -> bool {
        return old.id == child.id;
      });
    }
    parent->subclasses.push_back(std::move(child));
  }
  std::unordered_set<std::string> names;
  for (const auto& entry : classes) {
    if (!names.insert(entry.name).second) {
      error = "Повтор имени класса " + entry.name;
      return std::nullopt;
    }
    std::unordered_set<std::string> children;
    for (const auto& child : entry.subclasses) {
      if (!children.insert(child.name).second || !Compatible(entry, child)) {
        error = "Проверьте имя и эффекты подкласса " + child.id +
                " для класса " + entry.id;
        return std::nullopt;
      }
    }
  }
  for (const auto& [id, background] : merged.backgrounds) {
    const auto feat = merged.feats.find(background.feat);
    if (feat == merged.feats.end() ||
        feat->second.category != OriginCatalog::Category::kOrigin) {
      error = "Предыстория " + id + ": нужна черта происхождения " +
              background.feat;
      return std::nullopt;
    }
  }
  std::unordered_set<std::string> feat_names;
  for (const auto& [id, feat] : merged.feats) {
    if (!feat_names.insert(feat.effects.name).second) {
      error = "Повтор имени черты " + id;
      return std::nullopt;
    }
  }
  if (origins != nullptr) {
    *origins = std::move(merged);
  }
  return classes;
}
}  // namespace dnd
