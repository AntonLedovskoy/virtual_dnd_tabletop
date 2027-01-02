#include "core/class_rules.h"

#include <algorithm>
#include <bit>

#include "core/hit_points.h"

namespace dnd {
namespace {
// Младшие 20 бит отмечают уровни с повышением характеристик.
constexpr unsigned kAsiMask = (1U << static_cast<unsigned>(kMaxLevel)) - 1U;
constexpr unsigned kEpic = 1U << 20U;
constexpr unsigned kCon = 1U << 21U;
constexpr unsigned kWis = 1U << 22U;
constexpr unsigned kSlots = 1U << 23U;
constexpr unsigned kAttackShift = 24;
constexpr unsigned kAttackMask = 3U << kAttackShift;

auto ApplyProgression(Token& token, const ClassProgression& profile) -> void {
  const int level = token.ClassLevel();
  for (const auto& feature : profile.features) {
    if (feature.level > level) {
      break;
    }
    switch (feature.effect) {
      case ClassEffect::kAsi:
        token.features |= 1U << static_cast<unsigned>(feature.level - 1);
        break;
      case ClassEffect::kEpicBoon:
        token.features |= kEpic;
        break;
      case ClassEffect::kExtraAttack:
        if (feature.attacks > AttacksPerAction(token)) {
          token.features =
              (token.features & ~kAttackMask) |
              (static_cast<unsigned>(feature.attacks - 1) << kAttackShift);
        }
        break;
      case ClassEffect::kUnarmoredAc:
        token.features |= feature.ability == Ability::kWisdom ? kWis : kCon;
        token.auto_ac = true;
        break;
      case ClassEffect::kSpellSlots:
        if (!profile.spellcasting) {
          break;
        }
        token.features |= kSlots;
        token.casting_ability = *profile.spellcasting;
        token.slots_max = profile.slots[level - 1];
        for (std::size_t i = 0; i < token.slots_used.size(); ++i) {
          token.slots_used[i] =
              std::min(token.slots_used[i], token.slots_max[i]);
        }
        break;
    }
  }
}
}  // namespace

auto FindClass(const Token& token, const std::vector<ClassTemplate>& classes)
    -> const ClassTemplate* {
  if (token.kind != TokenKind::kPlayer || token.class_name.empty()) {
    return nullptr;
  }
  const auto it =
      std::ranges::find(classes, token.class_name, &ClassTemplate::name);
  return it == classes.end() ? nullptr : &*it;
}

auto FindSubclass(const Token& token, const ClassTemplate& entry)
    -> const ClassProgression* {
  if (token.ClassLevel() < entry.subclass_level ||
      token.subclass_name.empty()) {
    return nullptr;
  }
  const auto it = std::ranges::find(entry.subclasses, token.subclass_name,
                                    &ClassProgression::name);
  return it == entry.subclasses.end() ? nullptr : &*it;
}

auto ApplyClass(Token& token, const ClassTemplate& entry) -> void {
  if (token.kind != TokenKind::kPlayer || token.class_name != entry.name) {
    return;
  }
  token.hit_die = entry.hit_die;
  token.auto_hp = true;
  token.ability_mode = true;
  token.save_proficiency |= entry.saves;
  RecomputeAutoHp(token);
  token.features = 0;
  ApplyProgression(token, entry);
  if (const auto* child = FindSubclass(token, entry)) {
    ApplyProgression(token, *child);
  }
}

auto AsiPending(const Token& token) -> int {
  return std::max(0,
                  std::popcount(token.features & kAsiMask) - token.asi_taken);
}

auto HasEpicBoon(const Token& token) -> bool {
  return (token.features & kEpic) != 0;
}

auto AttacksPerAction(const Token& token) -> int {
  return 1 + static_cast<int>((token.features & kAttackMask) >> kAttackShift);
}

auto UnarmoredAbility(const Token& token) -> std::optional<Ability> {
  if ((token.features & kCon) != 0) {
    return Ability::kConstitution;
  }
  if ((token.features & kWis) != 0 && !token.shield) {
    return Ability::kWisdom;
  }
  return std::nullopt;
}
}  // namespace dnd
