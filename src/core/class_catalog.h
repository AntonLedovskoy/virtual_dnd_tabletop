#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/ability.h"
#include "core/levels.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/token.h"

namespace dnd {
struct OriginCatalog {
  std::unordered_map<std::string, SpeciesProfile> species;
  struct Background {
    FeatProfile effects;
    std::string feat;
  };
  std::unordered_map<std::string, Background> backgrounds;
  enum class Category : std::uint8_t { kOrigin, kGeneral, kEpic };
  struct Feat {
    FeatProfile effects;
    Category category = Category::kGeneral;
  };
  std::unordered_map<std::string, Feat> feats;
};

enum class ClassEffect : std::uint8_t {
  kAsi,
  kEpicBoon,
  kExtraAttack,
  kUnarmoredAc,
  kSpellSlots,
};

struct ClassFeature {
  int level;
  ClassEffect effect;
  int attacks = 0;
  std::optional<Ability> ability = std::nullopt;
};

struct ClassProgression {
  std::string id;
  std::string name;
  std::optional<Ability> spellcasting;
  std::vector<ClassFeature> features;
  // Индексы — уровень класса минус один и круг заклинания минус один.
  std::array<std::array<int, kMaxSpellSlots>, kMaxLevel> slots{};
};

struct ClassTemplate : ClassProgression {
  int hit_die = 0;
  std::uint32_t saves = 0;
  int skills = 0;
  std::uint32_t skill_options = kAllSkills;
  int subclass_level = 0;
  std::string armor;
  std::string weapons;
  std::vector<ClassProgression> subclasses;
};

[[nodiscard]] auto ParseClassContent(std::string_view text, std::string& error,
                                     std::vector<ClassTemplate> classes = {},
                                     OriginCatalog* origins = nullptr)
    -> std::optional<std::vector<ClassTemplate>>;
}  // namespace dnd
