#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/conditions.h"
#include "core/token.h"

namespace dnd {

// Итог переключения состояния в черновике панели K.
enum class DraftToggle : std::uint8_t {
  kAdded = 0,
  kRemoved,
  kExhaustionMax,
  kInvalid,
};

// Включает или выключает состояние палитры 2024 по индексу в
// DefaultConditions(). Истощение добавляет уровень, выше шестого — отказ.
[[nodiscard]] auto ToggleDraftCondition(std::vector<Condition>& draft,
                                        std::size_t standard_index,
                                        bool until_removed) -> DraftToggle;

// Снимает один уровень истощения из черновика; false — истощения нет.
[[nodiscard]] auto RemoveDraftExhaustion(std::vector<Condition>& draft) -> bool;

// Назначает или очищает (source == 0) источник состояния по имени; false —
// такого состояния в черновике нет.
[[nodiscard]] auto SetDraftConditionSource(std::vector<Condition>& draft,
                                           std::string_view name,
                                           TokenId source) -> bool;

// Записывает КС из строки ввода (пусто или не число — 0, выше предела —
// предел); false — состояния нет с таким именем.
[[nodiscard]] auto SetDraftConditionDc(std::vector<Condition>& draft,
                                       std::string_view name,
                                       std::string_view text) -> bool;

// Имя своего состояния: обрезка пробелов по краям и лимит байтов UTF-8.
[[nodiscard]] auto NormalizeConditionName(std::string_view raw) -> std::string;

// Добавляет своё состояние в черновик, если такого имени ещё нет.
auto AddDraftCondition(std::vector<Condition>& draft, std::string_view name,
                       bool until_removed) -> void;

}  // namespace dnd
