#pragma once
#include "core/class_catalog.h"
#include "core/token.h"

namespace dnd {
[[nodiscard]] auto FindClass(const Token& token,
                             const std::vector<ClassTemplate>& classes)
    -> const ClassTemplate*;
[[nodiscard]] auto FindSubclass(const Token& token, const ClassTemplate& entry)
    -> const ClassProgression*;
auto ApplyClass(Token& token, const ClassTemplate& entry) -> void;
[[nodiscard]] auto AsiPending(const Token& token) -> int;
[[nodiscard]] auto HasEpicBoon(const Token& token) -> bool;
[[nodiscard]] auto AttacksPerAction(const Token& token) -> int;
[[nodiscard]] auto UnarmoredAbility(const Token& token)
    -> std::optional<Ability>;
}  // namespace dnd
