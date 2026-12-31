#include "core/sheet_update.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>

#include "core/damage.h"
#include "core/levels.h"

namespace dnd {
namespace {

auto IsFreeText(SheetField field) -> bool {
  return field == SheetField::kResist || field == SheetField::kVulnerable ||
         field == SheetField::kImmune || field == SheetField::kProficiencies ||
         field == SheetField::kSaveProficiencies || field == SheetField::kNotes;
}

// Текст ячеек «1:4 2:3»: цифры, двоеточие и разделители, которые понимает
// ParseSpellSlots. Пары «уровень:максимум» проверяет коммит.
auto IsSpellSlotsText(std::string_view text) -> bool {
  return std::ranges::all_of(text, [](char symbol) -> bool {
    const bool digit = symbol >= '0' && symbol <= '9';
    return digit || symbol == ':' || symbol == ' ' || symbol == ',' ||
           symbol == ';';
  });
}

// Id заклинания из content: буквы, цифры, «_» и «-».
auto IsSpellIdText(std::string_view text) -> bool {
  return std::ranges::all_of(text, [](char symbol) -> bool {
    const bool letter =
        (symbol >= 'a' && symbol <= 'z') || (symbol >= 'A' && symbol <= 'Z');
    const bool digit = symbol >= '0' && symbol <= '9';
    return letter || digit || symbol == '_' || symbol == '-';
  });
}

// Запись числа до разбора: только цифры и, если поле знаковое, минус
// первым символом. Диапазон значения проверяет ParseSheetValues на коммите,
// поэтому «10001» в КД набрать можно, а Enter его отвергнет.
auto IsNumberText(std::string_view text, bool allow_negative) -> bool {
  for (std::size_t index = 0; index < text.size(); ++index) {
    const char symbol = text[index];
    if (symbol >= '0' && symbol <= '9') {
      continue;
    }
    if (symbol == '-' && allow_negative && index == 0) {
      continue;
    }
    return false;
  }
  return true;
}

}  // namespace

auto AcceptSheetCandidate(SheetField field, std::string_view candidate)
    -> bool {
  if (candidate.empty()) {
    return true;
  }
  const std::size_t limit = SheetFieldTextLimit(field);
  if (limit == 0 || candidate.size() > limit) {
    return false;
  }
  if (field == SheetField::kHitDie) {
    return IsHitDiePrefix(candidate);
  }
  if (field == SheetField::kDamage) {
    return IsDamageProfilePrefix(candidate);
  }
  if (IsFreeText(field)) {
    return true;
  }
  if (field == SheetField::kSpellSlots) {
    return IsSpellSlotsText(candidate);
  }
  if (field == SheetField::kSpellList) {
    return IsSpellIdText(candidate);
  }
  const std::optional<SheetNumberBounds> bounds = SheetFieldBounds(field);
  if (!bounds.has_value()) {
    return false;
  }
  return IsNumberText(candidate, bounds->allow_negative);
}

auto ToggleSheetFlag(SheetText& text, SheetField field) -> bool {
  if (field != SheetField::kAutoHp && field != SheetField::kAbilityMode) {
    return false;
  }
  std::string& toggle =
      field == SheetField::kAutoHp ? text.auto_hp : text.ability_mode;
  toggle = toggle == "да" ? "нет" : "да";
  return true;
}

}  // namespace dnd
