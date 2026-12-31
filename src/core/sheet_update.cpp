#include "core/sheet_update.h"

#include <string>
#include <string_view>

#include "core/damage.h"
#include "core/levels.h"
#include "core/number_input.h"
#include "core/utf8.h"

namespace dnd {
namespace {

// Ввод кости хитов: одна латинская «d» в начале и цифры, пока запись
// остаётся началом d6, d8, d10 или d12. Простое число тоже допустимо.
auto AppendHitDieText(std::string& buffer, std::string_view text) -> void {
  for (const char symbol : text) {
    const bool digit = symbol >= '0' && symbol <= '9';
    if (!digit && symbol != 'd' && symbol != 'D') {
      continue;
    }
    std::string candidate = buffer;
    candidate.push_back(symbol);
    if (IsHitDiePrefix(candidate)) {
      buffer = std::move(candidate);
    }
  }
}

auto IsFreeText(SheetField field) -> bool {
  return field == SheetField::kResist || field == SheetField::kVulnerable ||
         field == SheetField::kImmune || field == SheetField::kProficiencies ||
         field == SheetField::kSaveProficiencies || field == SheetField::kNotes;
}

}  // namespace

auto ApplySheetTextInput(SheetText& text, SheetField field,
                         std::string_view input) -> void {
  if (SheetFieldLocked(text, field)) {
    return;
  }
  std::string* buffer = SheetFieldText(text, field);
  if (buffer == nullptr) {
    // Переключатели «Авто HP» и «Считать по характеристикам» меняются
    // пробелом или стрелками.
    return;
  }
  if (field == SheetField::kHitDie) {
    AppendHitDieText(*buffer, input);
    return;
  }
  if (field == SheetField::kMaxHp &&
      (text.auto_hp == "да" || text.auto_hp == "1")) {
    return;
  }
  if (field == SheetField::kDamage) {
    std::string candidate = *buffer;
    candidate += input;
    if (IsDamageProfilePrefix(candidate) && candidate.size() <= 64) {
      *buffer = std::move(candidate);
    }
    return;
  }
  if (IsFreeText(field)) {
    AppendUtf8(*buffer, input, SheetFieldTextLimit(field));
    return;
  }
  const std::optional<SheetNumberBounds> bounds = SheetFieldBounds(field);
  if (bounds.has_value()) {
    AppendBoundedNumber(*buffer, input, bounds->minimum, bounds->maximum,
                        bounds->allow_negative);
  }
}

auto BackspaceSheetText(SheetText& text, SheetField field) -> void {
  if (SheetFieldLocked(text, field)) {
    return;
  }
  if (std::string* buffer = SheetFieldText(text, field); buffer != nullptr) {
    EraseLastCodePoint(*buffer);
  }
}

auto DeleteWordSheetText(SheetText& text, SheetField field) -> void {
  if (SheetFieldLocked(text, field)) {
    return;
  }
  if (std::string* buffer = SheetFieldText(text, field); buffer != nullptr) {
    buffer->erase(PrevWordStart(*buffer, buffer->size()));
  }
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
