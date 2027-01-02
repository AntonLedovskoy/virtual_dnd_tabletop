#pragma once
#include "core/class_catalog.h"
#include "core/token.h"

namespace dnd {
struct CharacterChoice {
  std::string action;
  std::string id;
  std::uint32_t skills = 0;
  std::string species;
  std::string background;
};

inline constexpr int kAsiPoints = 2;
inline constexpr int kAsiScoreLimit = 20;

class AsiDraft {
 public:
  [[nodiscard]] auto Remaining() const -> int;
  [[nodiscard]] auto Bonus(Ability ability) const -> int;
  [[nodiscard]] auto CanIncrease(const AbilityScores& scores,
                                 Ability ability) const -> bool;
  auto Increase(const AbilityScores& scores, Ability ability) -> void;
  auto Decrease(Ability ability) -> void;
  [[nodiscard]] auto Choice() const -> std::optional<CharacterChoice>;

 private:
  std::vector<Ability> points_;
};

[[nodiscard]] auto CanAllocateAsi(const Token& token) -> bool;
[[nodiscard]] auto ApplyChoice(Token& token, const CharacterChoice& choice,
                               const std::vector<ClassTemplate>& classes,
                               const OriginCatalog& origins) -> bool;

[[nodiscard]] auto FindClass(const Token& token,
                             const std::vector<ClassTemplate>& classes)
    -> const ClassTemplate*;
[[nodiscard]] auto FindSubclass(const Token& token, const ClassTemplate& entry)
    -> const ClassProgression*;
[[nodiscard]] auto ChooseSpecies(Token& token, const OriginCatalog& catalog,
                                 const std::string& id) -> bool;
[[nodiscard]] auto ChooseBackground(Token& token, const OriginCatalog& catalog,
                                    const std::string& id) -> bool;
[[nodiscard]] auto SpendAsi(Token& token, Ability first, Ability second)
    -> bool;
[[nodiscard]] auto TakeFeat(Token& token, const OriginCatalog& catalog,
                            const std::string& id) -> bool;
auto ApplyClass(Token& token, const ClassTemplate& entry) -> void;
[[nodiscard]] auto AsiPending(const Token& token) -> int;
[[nodiscard]] auto HasEpicBoon(const Token& token) -> bool;
[[nodiscard]] auto AttacksPerAction(const Token& token) -> int;
[[nodiscard]] auto UnarmoredAbility(const Token& token)
    -> std::optional<Ability>;
}  // namespace dnd
