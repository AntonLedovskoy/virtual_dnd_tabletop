#include "core/class_catalog.h"

#include <algorithm>
#include <charconv>
#include <sstream>
#include <unordered_set>

#include "core/abilities.h"
#include "core/content_parser.h"

namespace dnd {
namespace {
constexpr std::array<std::string_view, 10> kKeys = {
    "name",           "hit_die", "saves",   "skills",   "spellcasting",
    "subclass_level", "armor",   "weapons", "features", "slots",
};
constexpr std::array<std::string_view, 5> kSubclassKeys = {
    "name", "class", "features", "spellcasting", "slots",
};
constexpr std::array kSchemas = {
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
    if (key != "slots" && (field == nullptr || field->value.empty())) {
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
                       std::vector<ClassTemplate> classes)
    -> std::optional<std::vector<ClassTemplate>> {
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
  return classes;
}
}  // namespace dnd
