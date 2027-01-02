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
constexpr std::array kSchemas = {ContentSchema{"class", kKeys}};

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

auto ReadFeatures(const std::string& value, ClassTemplate& entry) -> bool {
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
auto ReadSlots(const std::string& value, int first_level, ClassTemplate& entry)
    -> bool {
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

auto ReadEntry(const ContentSection& section, ClassTemplate& entry,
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
  entry.id = section.id;
  entry.name = section.Find("name")->value;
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
  const auto& casting = section.Find("spellcasting")->value;
  if (casting != "none") {
    entry.spellcasting = ParseAbility(casting);
    if (!entry.spellcasting) {
      return fail("spellcasting");
    }
  }
  if (!ReadFeatures(section.Find("features")->value, entry)) {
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
}  // namespace

auto ParseClassContent(std::string_view text, std::string& error)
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
  std::vector<ClassTemplate> classes;
  for (const auto& section : file.sections) {
    if (!ids.insert(section.id).second) {
      error = "строка " + std::to_string(section.line) + ": повтор класса " +
              section.id;
      return std::nullopt;
    }
    if (!ReadEntry(section, classes.emplace_back(), error)) {
      return std::nullopt;
    }
  }
  return classes;
}
}  // namespace dnd
