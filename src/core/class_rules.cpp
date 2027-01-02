#include "core/class_rules.h"

#include <algorithm>
#include <bit>

#include "core/hit_points.h"
#include "core/skills.h"

namespace dnd {
namespace {
// Младшие 20 бит отмечают уровни с повышением характеристик.
constexpr unsigned kAsiMask = (1U << static_cast<unsigned>(kMaxLevel)) - 1U;
constexpr unsigned kEpicTaken = 1U << 26U;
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

auto ChooseSpecies(Token& token, const OriginCatalog& catalog,
                   const std::string& id) -> bool {
  const auto found = catalog.species.find(id);
  if (token.kind != TokenKind::kPlayer || !token.species.name.empty() ||
      found == catalog.species.end()) {
    return false;
  }
  token.species = found->second;
  token.speed = token.species.speed;
  token.darkvision_cells =
      std::max(token.darkvision_cells, token.species.darkvision_cells);
  token.resist |= token.species.resist;
  token.vulnerable |= token.species.vulnerable;
  token.immune |= token.species.immune;
  return true;
}

namespace {
auto GrantEffects(Token& token, const FeatProfile& effects, int limit) -> bool {
  auto scores = token.abilities;
  for (std::size_t i = 0; i < effects.ability_bonuses.size(); ++i) {
    const auto ability = static_cast<Ability>(i);
    const int bonus = effects.ability_bonuses[i];
    if (bonus == 0) {
      continue;
    }
    const int score = AbilityScore(scores, ability) + bonus;
    if (score > limit) {
      return false;
    }
    SetAbilityScore(scores, ability, score);
  }
  token.abilities = scores;
  token.skill_proficiency |= effects.skills;
  token.save_proficiency |= effects.saves;
  return true;
}

auto GrantFeat(Token& token, const FeatProfile& feat, int limit) -> bool {
  if (token.feats.size() >= kMaxFeats ||
      std::ranges::find(token.feats, feat.name, &FeatProfile::name) !=
          token.feats.end() ||
      !GrantEffects(token, feat, limit)) {
    return false;
  }
  token.feats.push_back(feat);
  RecomputeAutoHp(token);
  return true;
}
}  // namespace

auto ChooseBackground(Token& token, const OriginCatalog& catalog,
                      const std::string& id) -> bool {
  const auto found = catalog.backgrounds.find(id);
  if (token.kind != TokenKind::kPlayer || token.ClassLevel() == 0 ||
      !token.background_name.empty() || found == catalog.backgrounds.end()) {
    return false;
  }
  const auto& background = found->second;
  const auto feat = catalog.feats.find(background.feat);
  Token next = token;
  if (feat == catalog.feats.end() ||
      feat->second.category != OriginCatalog::Category::kOrigin ||
      !GrantEffects(next, background.effects, 20) ||
      !GrantFeat(next, feat->second.effects, 20)) {
    return false;
  }
  next.background_name = background.effects.name;
  token = std::move(next);
  return true;
}

auto AsiDraft::Remaining() const -> int {
  return kAsiPoints - static_cast<int>(points_.size());
}

auto AsiDraft::Bonus(Ability ability) const -> int {
  return static_cast<int>(std::ranges::count(points_, ability));
}

auto AsiDraft::CanIncrease(const AbilityScores& scores, Ability ability) const
    -> bool {
  return Remaining() > 0 &&
         AbilityScore(scores, ability) + Bonus(ability) < kAsiScoreLimit;
}

auto AsiDraft::Increase(const AbilityScores& scores, Ability ability) -> void {
  if (CanIncrease(scores, ability)) {
    points_.push_back(ability);
  }
}

auto AsiDraft::Decrease(Ability ability) -> void {
  const auto point = std::ranges::find(points_, ability);
  if (point != points_.end()) {
    points_.erase(point);
  }
}

auto AsiDraft::Choice() const -> std::optional<CharacterChoice> {
  if (Remaining() != 0) {
    return std::nullopt;
  }
  return CharacterChoice{
      .action = "/asi",
      .id = std::to_string(static_cast<int>(points_[0])) +
            std::to_string(static_cast<int>(points_[1])),
  };
}

auto CanAllocateAsi(const Token& token) -> bool {
  if (token.kind != TokenKind::kPlayer || token.ClassLevel() == 0 ||
      AsiPending(token) == 0) {
    return false;
  }
  int capacity = 0;
  for (int i = 0; i < kAbilityCount; ++i) {
    const auto ability = static_cast<Ability>(i);
    capacity +=
        std::max(0, kAsiScoreLimit - AbilityScore(token.abilities, ability));
  }
  return capacity >= kAsiPoints;
}

auto SpendAsi(Token& token, Ability first, Ability second) -> bool {
  if (token.kind != TokenKind::kPlayer || token.ClassLevel() == 0 ||
      AsiPending(token) == 0) {
    return false;
  }
  FeatProfile effects;
  for (const auto ability : {first, second}) {
    const auto index = static_cast<std::size_t>(ability);
    if (index >= effects.ability_bonuses.size()) {
      return false;
    }
    ++effects.ability_bonuses[index];
  }
  if (!GrantEffects(token, effects, kAsiScoreLimit)) {
    return false;
  }
  ++token.asi_taken;
  RecomputeAutoHp(token);
  return true;
}

auto TakeFeat(Token& token, const OriginCatalog& catalog, const std::string& id)
    -> bool {
  const auto found = catalog.feats.find(id);
  if (token.kind != TokenKind::kPlayer || token.ClassLevel() == 0 ||
      found == catalog.feats.end()) {
    return false;
  }
  const bool epic = found->second.category == OriginCatalog::Category::kEpic;
  if (epic ? (!HasEpicBoon(token) || (token.features & kEpicTaken) != 0)
           : AsiPending(token) == 0) {
    return false;
  }
  if (!GrantFeat(token, found->second.effects, epic ? 30 : 20)) {
    return false;
  }
  if (epic) {
    token.features |= kEpicTaken;
  } else {
    ++token.asi_taken;
  }
  return true;
}

auto ApplyChoice(Token& token, const CharacterChoice& choice,
                 const std::vector<ClassTemplate>& classes,
                 const OriginCatalog& origins) -> bool {
  if (token.kind != TokenKind::kPlayer) {
    return false;
  }
  const auto& id = choice.id;
  if (choice.action == "/species") {
    return ChooseSpecies(token, origins, id);
  }
  if (choice.action == "/background") {
    return ChooseBackground(token, origins, id);
  }
  if (choice.action == "/feat") {
    return TakeFeat(token, origins, id);
  }
  if (choice.action == "/asi") {
    if (id.size() != 2 || id.find_first_not_of("012345") != std::string::npos) {
      return false;
    }
    return SpendAsi(token, static_cast<Ability>(id[0] - '0'),
                    static_cast<Ability>(id[1] - '0'));
  }
  if (choice.action == "/subclass") {
    const auto* entry = FindClass(token, classes);
    if (entry == nullptr || !token.subclass_name.empty() ||
        token.ClassLevel() < entry->subclass_level) {
      return false;
    }
    const auto child =
        std::ranges::find(entry->subclasses, id, &ClassProgression::id);
    if (child == entry->subclasses.end()) {
      return false;
    }
    token.subclass_name = child->name;
    ApplyClass(token, *entry);
    return true;
  }
  if ((choice.action != "/class" && choice.action != "/create") ||
      !token.class_name.empty()) {
    return false;
  }
  const auto entry = std::ranges::find(classes, id, &ClassTemplate::id);
  if (entry == classes.end() || (choice.skills & ~entry->skill_options) != 0 ||
      std::popcount(choice.skills) != entry->skills) {
    return false;
  }
  Token next = token;
  next.class_name = entry->name;
  ApplyClass(next, *entry);
  if (choice.action == "/create" &&
      (!ChooseSpecies(next, origins, choice.species) ||
       !ChooseBackground(next, origins, choice.background))) {
    return false;
  }
  if ((next.skill_proficiency & choice.skills) != 0) {
    return false;
  }
  next.skill_proficiency |= choice.skills;
  token = std::move(next);
  return true;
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
  token.features &= kEpicTaken;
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
