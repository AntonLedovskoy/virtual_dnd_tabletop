#include "core/conditions_draft.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "core/number_input.h"
#include "core/utf8.h"

namespace dnd {

auto ToggleDraftCondition(std::vector<Condition>& draft,
                          std::size_t standard_index, bool until_removed)
    -> DraftToggle {
  const auto& standard = DefaultConditions();
  if (standard_index >= standard.size()) {
    return DraftToggle::kInvalid;
  }
  const std::string& condition = standard[standard_index];
  if (condition == kExhaustion) {
    // Каждое включение истощения добавляет уровень, выше шестого нельзя.
    if (ExhaustionLevel(draft) >= kMaxExhaustionLevel) {
      return DraftToggle::kExhaustionMax;
    }
    draft.emplace_back(condition);
    return DraftToggle::kAdded;
  }
  const auto it =
      std::ranges::find_if(draft, [&condition](const Condition& item) -> bool {
        return item.name == condition;
      });
  if (it == draft.end()) {
    draft.emplace_back(condition, until_removed ? 0 : kDefaultConditionSeconds);
    return DraftToggle::kAdded;
  }
  draft.erase(it);
  return DraftToggle::kRemoved;
}

auto RemoveDraftExhaustion(std::vector<Condition>& draft) -> bool {
  const auto it = std::ranges::find_if(
      draft,
      [](const Condition& item) -> bool { return item.name == kExhaustion; });
  if (it == draft.end()) {
    return false;
  }
  draft.erase(it);
  return true;
}

auto SetDraftConditionSource(std::vector<Condition>& draft,
                             std::string_view name, TokenId source) -> bool {
  const auto it = std::ranges::find_if(
      draft,
      [name](const Condition& item) -> bool { return item.name == name; });
  if (it == draft.end()) {
    return false;
  }
  it->source_id = source;
  return true;
}

auto SetDraftConditionDc(std::vector<Condition>& draft, std::string_view name,
                         std::string_view text) -> bool {
  const auto it = std::ranges::find_if(
      draft,
      [name](const Condition& item) -> bool { return item.name == name; });
  if (it == draft.end()) {
    return false;
  }
  int dc = 0;
  if (!text.empty()) {
    int parsed = 0;
    if (ParseSignedNumber(text, parsed)) {
      dc = parsed;
    }
  }
  it->save_dc = std::clamp(dc, 0, kMaxSaveDc);
  return true;
}

auto NormalizeConditionName(std::string_view raw) -> std::string {
  while (!raw.empty() && raw.front() == ' ') {
    raw.remove_prefix(1);
  }
  while (!raw.empty() && raw.back() == ' ') {
    raw.remove_suffix(1);
  }
  std::string name(raw);
  TruncateUtf8(name, kMaxConditionNameBytes);
  return name;
}

auto AddDraftCondition(std::vector<Condition>& draft, std::string_view name,
                       bool until_removed) -> void {
  if (name.empty()) {
    return;
  }
  const bool exists = std::ranges::any_of(
      draft,
      [name](const Condition& item) -> bool { return item.name == name; });
  if (exists) {
    return;
  }
  draft.emplace_back(std::string(name),
                     until_removed ? 0 : kDefaultConditionSeconds);
}

}  // namespace dnd
