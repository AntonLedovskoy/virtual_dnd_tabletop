#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/chat_command.h"
#include "core/chat_route.h"
#include "core/command.h"
#include "core/conditions.h"
#include "core/conditions_draft.h"
#include "core/damage.h"
#include "core/editor_inspector.h"
#include "core/grid_map.h"
#include "core/light.h"
#include "core/number_input.h"
#include "core/sheet.h"
#include "core/sheet_update.h"
#include "core/skills.h"
#include "core/text_edit.h"
#include "core/ui_scale.h"
#include "core/utf8.h"
#include "test_support.h"

namespace {

auto StandardIndex(std::string_view name) -> std::size_t {
  const auto& standard = dnd::DefaultConditions();
  for (std::size_t i = 0; i < standard.size(); ++i) {
    if (standard[i] == name) {
      return i;
    }
  }
  return standard.size();
}

auto FirstPlainConditionIndex() -> std::size_t {
  const auto& standard = dnd::DefaultConditions();
  for (std::size_t i = 0; i < standard.size(); ++i) {
    if (standard[i] != dnd::kExhaustion) {
      return i;
    }
  }
  return standard.size();
}

auto TestUiScaleMath() -> void {
  Expect(dnd::kUiScales.size() == 4 && dnd::kUiScales[0] == 1.0F &&
             dnd::kUiScales[1] == 1.25F && dnd::kUiScales[2] == 1.5F &&
             dnd::kUiScales[3] == 2.0F,
         "ui scale steps are 100/125/150/200%");
  Expect(dnd::UiScalePercent(0) == 100 && dnd::UiScalePercent(1) == 125 &&
             dnd::UiScalePercent(2) == 150 && dnd::UiScalePercent(3) == 200,
         "ui scale percent matches the step table");

  Expect(dnd::UiScaleFits(1.0F, 680, 720) &&
             !dnd::UiScaleFits(1.25F, 680, 720) &&
             dnd::UiScaleFits(1.25F, 850, 900) &&
             !dnd::UiScaleFits(1.25F, 849, 900) &&
             !dnd::UiScaleFits(1.25F, 850, 899),
         "the menu panel must fit the logical screen");
  Expect(dnd::EffectiveUiScale(1.5F, 1280, 720) == 1.0F,
         "a scale that does not fit falls back to 100%");
  Expect(dnd::EffectiveUiScale(1.25F, 1600, 1000) == 1.25F,
         "a scale that fits is applied");

  Expect(
      dnd::StepUiScaleIndex(0, -1) == 0 && dnd::StepUiScaleIndex(3, 1) == 3 &&
          dnd::StepUiScaleIndex(0, -4) == 0 &&
          dnd::StepUiScaleIndex(1, 2) == 3 &&
          dnd::StepUiScaleIndex(2, -1) == 1 && dnd::StepUiScaleIndex(0, 1) == 1,
      "ui scale steps clamp to the table");

  const auto [min_width, min_height] = dnd::UiScaleWindowMinimum(1.25F);
  Expect(min_width == 850 && min_height == 900,
         "window minimum grows with the scale");
  const auto [logical_width, logical_height] =
      dnd::UiScaleLogicalSize(1600, 1000, 1.25F);
  Expect(logical_width == 1280 && logical_height == 800,
         "logical size divides the window by the scale");
  const auto [tiny_width, tiny_height] = dnd::UiScaleLogicalSize(1, 1, 2.0F);
  Expect(tiny_width == 1 && tiny_height == 1,
         "logical size never drops below one pixel");
}

auto TestInspectorSteps() -> void {
  const int count = static_cast<int>(dnd::kInspectorFields);
  Expect(dnd::StepInspectorField(0, 1) == 1 &&
             dnd::StepInspectorField(count - 1, 1) == 0 &&
             dnd::StepInspectorField(0, -1) == count - 1 &&
             dnd::StepInspectorField(count - 1, -1) == count - 2,
         "inspector fields cycle with Tab and arrows");

  dnd::CellProps props;
  int cover_side = 0;
  dnd::CoverLevel cover_level = dnd::CoverLevel::kNone;

  // Вода: сухо → мелко → глубоко → сухо.
  dnd::StepInspectorValue(props, dnd::InspectorField::kWater, 1, cover_side,
                          cover_level, 4);
  Expect(props.water == dnd::WaterDepth::kShallow,
         "water steps forward to shallow");
  dnd::StepInspectorValue(props, dnd::InspectorField::kWater, 1, cover_side,
                          cover_level, 4);
  dnd::StepInspectorValue(props, dnd::InspectorField::kWater, 1, cover_side,
                          cover_level, 4);
  Expect(props.water == dnd::WaterDepth::kDry, "water wraps to dry");
  dnd::StepInspectorValue(props, dnd::InspectorField::kWater, -1, cover_side,
                          cover_level, 4);
  Expect(props.water == dnd::WaterDepth::kDeep, "water steps backward to deep");

  // Течение: направление включает силу, ноль направления её сбрасывает.
  props = dnd::CellProps{};
  dnd::StepInspectorValue(props, dnd::InspectorField::kCurrentDir, 1,
                          cover_side, cover_level, 4);
  Expect(props.current_dir == 1 && props.current_strength == 1,
         "a current direction turns strength on");
  props.current_dir = 8;
  dnd::StepInspectorValue(props, dnd::InspectorField::kCurrentDir, 1,
                          cover_side, cover_level, 4);
  Expect(props.current_dir == 0 && props.current_strength == 0,
         "wrapping the direction to none clears strength");
  props.current_strength = 0;
  dnd::StepInspectorValue(props, dnd::InspectorField::kCurrentStrength, -1,
                          cover_side, cover_level, 4);
  Expect(props.current_strength == 3, "current strength wraps to three");
  dnd::StepInspectorValue(props, dnd::InspectorField::kCurrentStrength, 1,
                          cover_side, cover_level, 4);
  Expect(props.current_strength == 0, "current strength wraps to zero");

  // Опасность: индекс в палитре карты, пустая палитра держит ноль.
  props = dnd::CellProps{};
  dnd::StepInspectorValue(props, dnd::InspectorField::kHazard, 1, cover_side,
                          cover_level, 4);
  Expect(props.hazard == 1, "hazard advances inside the palette");
  props.hazard = 3;
  dnd::StepInspectorValue(props, dnd::InspectorField::kHazard, 1, cover_side,
                          cover_level, 4);
  Expect(props.hazard == 0, "hazard wraps to none");
  dnd::StepInspectorValue(props, dnd::InspectorField::kHazard, -1, cover_side,
                          cover_level, 0);
  Expect(props.hazard == 0, "an empty hazard palette keeps index zero");

  // Дорога и лазание — независимые флаги.
  props = dnd::CellProps{};
  dnd::StepInspectorValue(props, dnd::InspectorField::kRoad, 1, cover_side,
                          cover_level, 4);
  Expect(props.flags == dnd::kCellRoad, "road toggles its own flag");
  dnd::StepInspectorValue(props, dnd::InspectorField::kClimb, 1, cover_side,
                          cover_level, 4);
  Expect(props.flags == (dnd::kCellRoad | dnd::kCellClimbable),
         "climb adds the second flag");
  dnd::StepInspectorValue(props, dnd::InspectorField::kRoad, -1, cover_side,
                          cover_level, 4);
  Expect(props.flags == dnd::kCellClimbable,
         "toggling road leaves climbing alone");

  // Скользкость: 0/10/15/20 по кругу в обе стороны.
  props = dnd::CellProps{};
  const std::array<int, 4> forward = {10, 15, 20, 0};
  for (const int expected : forward) {
    dnd::StepInspectorValue(props, dnd::InspectorField::kSlippery, 1,
                            cover_side, cover_level, 4);
    Expect(props.slippery_dc == expected,
           "slippery dc steps forward 0/10/15/20");
  }
  const std::array<int, 4> backward = {20, 15, 10, 0};
  for (const int expected : backward) {
    dnd::StepInspectorValue(props, dnd::InspectorField::kSlippery, -1,
                            cover_side, cover_level, 4);
    Expect(props.slippery_dc == expected,
           "slippery dc steps backward 0/10/15/20");
  }

  // Покрытие: сторона по кругу и уровень 0..3.
  props = dnd::CellProps{};
  dnd::SetCoverOnSide(props.cover_sides, 3, dnd::CoverLevel::kHalf);
  cover_side = 0;
  cover_level = dnd::CoverLevel::kNone;
  dnd::StepInspectorValue(props, dnd::InspectorField::kCoverSide, -1,
                          cover_side, cover_level, 4);
  Expect(cover_side == 3 && cover_level == dnd::CoverLevel::kHalf,
         "cover side wraps and reloads the level");
  dnd::StepInspectorValue(props, dnd::InspectorField::kCoverLevel, 1,
                          cover_side, cover_level, 4);
  Expect(cover_level == dnd::CoverLevel::kThreeQuarters,
         "cover level steps up");
  dnd::StepInspectorValue(props, dnd::InspectorField::kCoverLevel, 1,
                          cover_side, cover_level, 4);
  Expect(cover_level == dnd::CoverLevel::kFull, "cover level reaches full");
  dnd::StepInspectorValue(props, dnd::InspectorField::kCoverLevel, 1,
                          cover_side, cover_level, 4);
  Expect(cover_level == dnd::CoverLevel::kNone, "cover level wraps to none");
  dnd::StepInspectorValue(props, dnd::InspectorField::kCoverLevel, 1,
                          cover_side, cover_level, 4);
  Expect(cover_level == dnd::CoverLevel::kHalf, "cover level wraps around");
  dnd::ApplyInspectorCover(props, cover_side, cover_level);
  Expect(dnd::CoverOnSide(props.cover_sides, 3) == dnd::CoverLevel::kHalf &&
             dnd::CoverOnSide(props.cover_sides, 0) == dnd::CoverLevel::kNone,
         "applied cover touches only its side");

  // Свет: сцена → яркий → тусклый → тёмный → сцена.
  props = dnd::CellProps{};
  const std::array<std::uint8_t, 4> lights = {
      static_cast<std::uint8_t>(dnd::LightLevel::kBright),
      static_cast<std::uint8_t>(dnd::LightLevel::kDim),
      static_cast<std::uint8_t>(dnd::LightLevel::kDark),
      dnd::kAmbientLight,
  };
  for (const std::uint8_t expected : lights) {
    dnd::StepInspectorValue(props, dnd::InspectorField::kLight, 1, cover_side,
                            cover_level, 4);
    Expect(props.light == expected, "light cycles scene/bright/dim/dark");
  }
  dnd::StepInspectorValue(props, dnd::InspectorField::kLight, -1, cover_side,
                          cover_level, 4);
  Expect(props.light == static_cast<std::uint8_t>(dnd::LightLevel::kDark),
         "light steps backward from the scene value to dark");

  // Затемнение: нет → лёгкое → сильное → нет.
  props = dnd::CellProps{};
  dnd::StepInspectorValue(props, dnd::InspectorField::kObscurement, 1,
                          cover_side, cover_level, 4);
  Expect(props.obscurement == dnd::Obscurement::kLight,
         "obscurement becomes light");
  dnd::StepInspectorValue(props, dnd::InspectorField::kObscurement, 1,
                          cover_side, cover_level, 4);
  Expect(props.obscurement == dnd::Obscurement::kHeavy,
         "obscurement becomes heavy");
  dnd::StepInspectorValue(props, dnd::InspectorField::kObscurement, 1,
                          cover_side, cover_level, 4);
  Expect(props.obscurement == dnd::Obscurement::kNone,
         "obscurement wraps to none");
}

auto TestConditionsDraftOps() -> void {
  const std::size_t plain_index = FirstPlainConditionIndex();
  const std::size_t exhaustion_index = StandardIndex(dnd::kExhaustion);
  Expect(plain_index < dnd::DefaultConditions().size() &&
             exhaustion_index < dnd::DefaultConditions().size(),
         "the 2024 palette has plain conditions and exhaustion");
  const std::string plain = dnd::DefaultConditions()[plain_index];

  std::vector<dnd::Condition> draft;
  Expect(dnd::ToggleDraftCondition(draft, plain_index, false) ==
             dnd::DraftToggle::kAdded,
         "a plain condition is added");
  Expect(draft.size() == 1 && draft[0].name == plain &&
             draft[0].seconds == dnd::kDefaultConditionSeconds,
         "a timed condition gets the default duration");
  Expect(dnd::ToggleDraftCondition(draft, plain_index, true) ==
             dnd::DraftToggle::kRemoved,
         "toggling an active condition removes it");
  Expect(draft.empty(), "the draft is empty after removal");
  Expect(dnd::ToggleDraftCondition(draft, plain_index, true) ==
             dnd::DraftToggle::kAdded,
         "the condition adds again");
  Expect(draft.size() == 1 && draft[0].seconds == 0,
         "shift keeps the condition until removed");
  Expect(dnd::ToggleDraftCondition(draft, dnd::DefaultConditions().size(),
                                   false) == dnd::DraftToggle::kInvalid,
         "an out-of-range palette index is refused");

  draft.clear();
  for (int level = 0; level < dnd::kMaxExhaustionLevel; ++level) {
    Expect(dnd::ToggleDraftCondition(draft, exhaustion_index, false) ==
                   dnd::DraftToggle::kAdded &&
               dnd::ExhaustionLevel(draft) == level + 1,
           "each exhaustion toggle adds one level");
  }
  Expect(dnd::ToggleDraftCondition(draft, exhaustion_index, false) ==
                 dnd::DraftToggle::kExhaustionMax &&
             dnd::ExhaustionLevel(draft) == dnd::kMaxExhaustionLevel,
         "exhaustion stops at level six");
  Expect(dnd::RemoveDraftExhaustion(draft) &&
             dnd::ExhaustionLevel(draft) == dnd::kMaxExhaustionLevel - 1,
         "removing one exhaustion level lowers the count");
  draft.clear();
  Expect(!dnd::RemoveDraftExhaustion(draft),
         "removing exhaustion from an empty draft fails");

  draft.clear();
  Expect(dnd::ToggleDraftCondition(draft, plain_index, false) ==
             dnd::DraftToggle::kAdded,
         "a plain condition is added again");
  Expect(dnd::SetDraftConditionSource(draft, plain, 7) && draft.size() == 1 &&
             draft.front().name == plain && draft.front().source_id == 7,
         "a condition source is stored");
  Expect(!dnd::SetDraftConditionSource(draft, "нет такого", 7),
         "a missing condition cannot take a source");
  Expect(dnd::SetDraftConditionDc(draft, plain, "15") && draft.size() == 1 &&
             draft.front().name == plain && draft.front().save_dc == 15,
         "the dc is parsed from text");
  Expect(dnd::SetDraftConditionDc(draft, plain, "999") && draft.size() == 1 &&
             draft.front().name == plain &&
             draft.front().save_dc == dnd::kMaxSaveDc,
         "the dc is clamped to the maximum");
  Expect(dnd::SetDraftConditionDc(draft, plain, "-5") && draft.size() == 1 &&
             draft.front().name == plain && draft.front().save_dc == 0,
         "a negative dc becomes zero");
  Expect(dnd::SetDraftConditionDc(draft, plain, "abc") && draft.size() == 1 &&
             draft.front().name == plain && draft.front().save_dc == 0,
         "garbage text clears the dc");
  Expect(dnd::SetDraftConditionDc(draft, plain, "") && draft.size() == 1 &&
             draft.front().name == plain && draft.front().save_dc == 0,
         "empty text clears the dc");
  Expect(!dnd::SetDraftConditionDc(draft, "нет такого", "10"),
         "a missing condition cannot take a dc");

  Expect(dnd::NormalizeConditionName("  Сбит с ног  ") == "Сбит с ног",
         "custom names are trimmed at spaces");
  Expect(dnd::NormalizeConditionName("   ").empty(),
         "a blank custom name is empty");
  const std::string long_name = "Оглушённый до потери памяти и ещё немного";
  const std::string trimmed = dnd::NormalizeConditionName(long_name);
  Expect(trimmed.size() <= dnd::kMaxConditionNameBytes,
         "a custom name is limited in bytes");
  Expect(!trimmed.empty() && std::string_view(long_name).starts_with(trimmed),
         "a custom name is cut on a character boundary");

  draft.clear();
  dnd::AddDraftCondition(draft, "Своё", false);
  Expect(draft.size() == 1 && draft[0].name == "Своё" &&
             draft[0].seconds == dnd::kDefaultConditionSeconds,
         "a custom condition is added");
  dnd::AddDraftCondition(draft, "Своё", true);
  Expect(draft.size() == 1, "a duplicate custom condition is ignored");
  dnd::AddDraftCondition(draft, "", false);
  Expect(draft.size() == 1, "an empty custom condition is ignored");
}

auto TestSheetTextInput() -> void {
  using dnd::SheetField;

  // Пустой кандидат разрешён всегда: поле можно очистить и набрать заново.
  Expect(dnd::AcceptSheetCandidate(SheetField::kAc, ""),
         "an empty candidate is always accepted");
  Expect(dnd::AcceptSheetCandidate(SheetField::kAutoHp, ""),
         "an empty toggle field is accepted too");

  // Числовое поле: только цифры; диапазон значения проверяет коммит.
  Expect(dnd::AcceptSheetCandidate(SheetField::kAc, "1") &&
             dnd::AcceptSheetCandidate(SheetField::kAc, "105") &&
             dnd::AcceptSheetCandidate(SheetField::kAc, "1001"),
         "an ac field takes any digits");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kAc, "1x") &&
             !dnd::AcceptSheetCandidate(SheetField::kAc, "-1") &&
             !dnd::AcceptSheetCandidate(SheetField::kAc, " 1"),
         "the ac field rejects anything but digits");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kAc, "1000000000000"),
         "an over-long number is rejected by the byte limit");

  // Знаковое поле: минус только первым символом.
  Expect(dnd::AcceptSheetCandidate(SheetField::kAttack, "-2") &&
             dnd::AcceptSheetCandidate(SheetField::kAttack, "-"),
         "a signed field accepts a leading minus");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kAttack, "--2") &&
             !dnd::AcceptSheetCandidate(SheetField::kAttack, "2-") &&
             !dnd::AcceptSheetCandidate(SheetField::kAttack, "x-3"),
         "a minus anywhere else is rejected");

  // Кость хитов: начало d6/d8/d10/d12 или простое число.
  Expect(dnd::AcceptSheetCandidate(SheetField::kHitDie, "d12") &&
             dnd::AcceptSheetCandidate(SheetField::kHitDie, "d") &&
             dnd::AcceptSheetCandidate(SheetField::kHitDie, "d1") &&
             dnd::AcceptSheetCandidate(SheetField::kHitDie, "1") &&
             dnd::AcceptSheetCandidate(SheetField::kHitDie, "8"),
         "hit die takes digit prefixes and a plain number");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kHitDie, "0") &&
             !dnd::AcceptSheetCandidate(SheetField::kHitDie, "d7") &&
             !dnd::AcceptSheetCandidate(SheetField::kHitDie, "d102") &&
             !dnd::AcceptSheetCandidate(SheetField::kHitDie, "13"),
         "hit die rejects a die that does not exist");

  // Урон: начало выражения и типа урона, не длиннее 64 байт.
  Expect(dnd::AcceptSheetCandidate(SheetField::kDamage, "1d8") &&
             dnd::AcceptSheetCandidate(SheetField::kDamage, "1d8+2") &&
             dnd::AcceptSheetCandidate(SheetField::kDamage, "1d8+2 fire") &&
             dnd::AcceptSheetCandidate(SheetField::kDamage, "1d8+2 ого"),
         "a damage prefix is accepted");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kDamage, "xyz") &&
             !dnd::AcceptSheetCandidate(SheetField::kDamage, "1d8+2 qqq"),
         "garbage is rejected in the damage field");
  const std::string too_long = "1d8" + std::string(70, ' ') + "f";
  Expect(!dnd::AcceptSheetCandidate(SheetField::kDamage, too_long),
         "an over-long damage string is rejected");

  // Свободный текст: лимит байтов держит кириллицу целиком.
  std::string at_limit;
  for (int i = 0; i < 64; ++i) {
    at_limit += "а";
  }
  const std::string over_limit = at_limit + "а";
  Expect(dnd::AcceptSheetCandidate(SheetField::kResist, at_limit) &&
             dnd::AcceptSheetCandidate(SheetField::kNotes, "заметка"),
         "free text takes Cyrillic within the limit");
  Expect(at_limit.size() == 128 &&
             !dnd::AcceptSheetCandidate(SheetField::kResist, over_limit),
         "the resist field stops at its byte limit");

  // Заклинания: ячейки и id из каталога.
  Expect(dnd::AcceptSheetCandidate(SheetField::kSpellSlots, "1:4 2:3") &&
             dnd::AcceptSheetCandidate(SheetField::kSpellSlots, "1:4, 2:3"),
         "spell slots take levels and separators");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kSpellSlots, "abc") &&
             !dnd::AcceptSheetCandidate(SheetField::kSpellSlots,
                                        std::string(70, '1')),
         "spell slots reject letters and an over-long string");
  Expect(dnd::AcceptSheetCandidate(SheetField::kSpellList, "fireball") &&
             dnd::AcceptSheetCandidate(SheetField::kSpellList,
                                       "finger_of_death-2"),
         "a spell id takes letters, digits and separators");
  Expect(!dnd::AcceptSheetCandidate(SheetField::kSpellList, "fire ball") &&
             !dnd::AcceptSheetCandidate(SheetField::kSpellList, "огонь"),
         "a spell id rejects spaces and Cyrillic");

  // Переключатели и списки снаряжения текст не принимают.
  Expect(!dnd::AcceptSheetCandidate(SheetField::kAutoHp, "да") &&
             !dnd::AcceptSheetCandidate(SheetField::kAbilityMode, "нет") &&
             !dnd::AcceptSheetCandidate(SheetField::kEquipWeapon, "меч"),
         "toggles and equipment lists are not text fields");

  // Кандидат целиком: TextEdit спрашивает валидатор после вставки и удаления
  // и не пишет шаг отмены, если кандидат отклонён.
  dnd::TextEdit edit;
  edit.SetValidator([](std::string_view candidate) -> bool {
    return dnd::AcceptSheetCandidate(SheetField::kAc, candidate);
  });
  edit.SetText("15");
  edit.SetCaret(1);
  edit.Insert("0");
  Expect(edit.Text() == "105" && edit.Caret() == 2,
         "an accepted insert lands in the middle of the field");
  Expect(edit.CanUndo(), "an accepted insert writes an undo step");
  edit.Insert("-");
  Expect(edit.Text() == "105", "a minus is rejected in an unsigned field");
  Expect(edit.Undo() && edit.Text() == "15",
         "undo restores the text before the accepted insert");

  edit.SetValidator([](std::string_view candidate) -> bool {
    return dnd::AcceptSheetCandidate(SheetField::kHitDie, candidate);
  });
  edit.SetText("d12");
  edit.ClearUndo();
  edit.SetCaret(2);
  edit.DeleteBackward();
  Expect(edit.Text() == "d12" && !edit.CanUndo(),
         "a deletion that breaks the candidate is rejected");
  edit.SetCaret(3);
  edit.DeleteBackward();
  Expect(edit.Text() == "d1", "a harmless deletion goes through");

  // Переключатели «да»/«нет».
  dnd::SheetText text;
  text.auto_hp.clear();
  Expect(
      dnd::ToggleSheetFlag(text, SheetField::kAutoHp) && text.auto_hp == "да",
      "auto hp flips on");
  Expect(
      dnd::ToggleSheetFlag(text, SheetField::kAutoHp) && text.auto_hp == "нет",
      "auto hp flips off");
  text.ability_mode.clear();
  Expect(dnd::ToggleSheetFlag(text, SheetField::kAbilityMode) &&
             text.ability_mode == "да",
         "ability mode flips on");
  Expect(!dnd::ToggleSheetFlag(text, SheetField::kAc),
         "a text field is not a toggle");
}

auto ChatCommandOf(dnd::ChatCommandKind kind) -> dnd::ChatCommand {
  dnd::ChatCommand command;
  command.kind = kind;
  return command;
}

auto RouteOf(dnd::ChatCommandKind kind, const dnd::ChatRouteContext& context)
    -> dnd::ChatRoute {
  return dnd::RouteChat(ChatCommandOf(kind), context);
}

// Копия команды нужного вида из маршрута: временный ChatRoute живёт до конца
// выражения, поэтому указатель на его вариант хранить нельзя.
template <typename T>
auto CommandIn(const dnd::ChatRoute& route) -> std::optional<T> {
  if (const auto* command = std::get_if<T>(&route.command)) {
    return *command;
  }
  return std::nullopt;
}

auto TestClassChatRouting() -> void {
  dnd::ChatRouteContext player;
  player.has_token = true;
  player.token_is_character = true;
  player.token_id = 7;
  const auto select = dnd::ParseChatCommand("/class fighter");
  Expect(dnd::RouteChat(select, player).kind == dnd::ChatRouteKind::kClass &&
             dnd::RouteChat(select, {}).notice ==
                 dnd::ChatNotice::kSelectTokenForCommand,
         "Команда класса открывает выбор навыков для выбранного токена");
  for (const auto* text : {
           "/species halfling",
           "/subclass champion",
           "/background farmer",
           "/feat resilient_wis",
       }) {
    const auto command = dnd::ParseChatCommand(text);
    const auto say = CommandIn<dnd::Say>(dnd::RouteChat(command, player));
    Expect(command.error == dnd::ChatCommandError::kNone && say &&
               say->text == std::string("/choose 7 ") + text &&
               dnd::RouteChat(command, {}).notice ==
                   dnd::ChatNotice::kSelectTokenForCommand,
           "Выбор из библиотеки адресован выбранному токену");
  }
  Expect(dnd::ParseChatCommand("/class").error ==
                 dnd::ChatCommandError::kBadChoice &&
             dnd::ParseChatCommand("/feat tough 2").error ==
                 dnd::ChatCommandError::kBadChoice,
         "Команды выбора принимают один ID");
}

auto TestChatRouting() -> void {
  dnd::ChatRouteContext host;
  host.is_host = true;
  host.is_dm = true;
  host.has_token = true;
  host.token_is_character = true;
  host.token_hp = 10;
  host.token_id = 5;
  host.cursor_on_map = true;
  host.cursor = CellAt(3, 4);

  dnd::ChatRouteContext player;
  player.has_token = true;
  player.token_is_character = true;
  player.token_hp = 10;
  player.token_id = 9;
  player.cursor = CellAt(1, 1);

  dnd::ChatRouteContext no_token = host;
  no_token.has_token = false;

  // Простые команды и сообщение.
  dnd::ChatCommand say = ChatCommandOf(dnd::ChatCommandKind::kSay);
  say.text = "привет";
  const dnd::ChatRoute say_route = dnd::RouteChat(say, player);
  Expect(say_route.kind == dnd::ChatRouteKind::kCommand,
         "say becomes a command");
  const auto say_command = CommandIn<dnd::Say>(say_route);
  Expect(say_command.has_value() && say_command->text == "привет",
         "say carries the message text");

  dnd::ChatCommand roll = ChatCommandOf(dnd::ChatCommandKind::kRoll);
  roll.text = "d20+5";
  const auto roll_command =
      CommandIn<dnd::RollExpression>(dnd::RouteChat(roll, player));
  Expect(roll_command.has_value() && roll_command->expression == "d20+5",
         "roll carries the expression");

  Expect(RouteOf(dnd::ChatCommandKind::kClaim, player).kind ==
             dnd::ChatRouteKind::kClaim,
         "claim is routed to the claim action");
  Expect(RouteOf(dnd::ChatCommandKind::kPing, player).kind ==
             dnd::ChatRouteKind::kPing,
         "ping is routed to the ping action");

  // Подложка: всегда отказ с пояснением.
  for (const dnd::ChatCommandKind kind : {
           dnd::ChatCommandKind::kMapOff,
           dnd::ChatCommandKind::kMapOpacity,
           dnd::ChatCommandKind::kMapScale,
           dnd::ChatCommandKind::kMapImage,
       }) {
    const dnd::ChatRoute route = RouteOf(kind, host);
    Expect(route.kind == dnd::ChatRouteKind::kMessage &&
               route.notice == dnd::ChatNotice::kMapEditorOnly,
           "the map backdrop is editor-only in game");
  }

  // Кик: только хост.
  Expect(RouteOf(dnd::ChatCommandKind::kKick, player).kind ==
                 dnd::ChatRouteKind::kMessage &&
             RouteOf(dnd::ChatCommandKind::kKick, player).notice ==
                 dnd::ChatNotice::kKickDmOnly,
         "a player cannot kick");
  Expect(RouteOf(dnd::ChatCommandKind::kKick, host).kind ==
             dnd::ChatRouteKind::kKick,
         "the host kicks through the server");

  // Сцены: список и загрузка хосту, создание и переименование — редактору.
  Expect(RouteOf(dnd::ChatCommandKind::kSceneList, player).notice ==
             dnd::ChatNotice::kScenesDmOnly,
         "scenes are dm-only for a player");
  Expect(RouteOf(dnd::ChatCommandKind::kSceneList, host).kind ==
             dnd::ChatRouteKind::kOpenScenes,
         "scene list opens the panel");
  Expect(RouteOf(dnd::ChatCommandKind::kSceneSwitch, host).kind ==
             dnd::ChatRouteKind::kSceneSwitch,
         "scene switch loads by name");
  Expect(RouteOf(dnd::ChatCommandKind::kSceneNew, host).notice ==
                 dnd::ChatNotice::kScenesEditorOnly &&
             RouteOf(dnd::ChatCommandKind::kSceneRename, host).notice ==
                 dnd::ChatNotice::kScenesEditorOnly,
         "the game refuses scene creation and rename");

  // Область: только хост.
  Expect(RouteOf(dnd::ChatCommandKind::kAoe, player).notice ==
             dnd::ChatNotice::kAoeDmOnly,
         "a player cannot deal area damage");
  dnd::ChatCommand aoe = ChatCommandOf(dnd::ChatCommandKind::kAoe);
  aoe.text = "2d6";
  aoe.save_dc = 15;
  const auto aoe_command = CommandIn<dnd::AoeDamage>(dnd::RouteChat(aoe, host));
  Expect(aoe_command.has_value() && aoe_command->expression == "2d6" &&
             aoe_command->save_dc == 15,
         "area damage carries expression and dc");

  // Владелец: монстр остаётся за DM.
  Expect(RouteOf(dnd::ChatCommandKind::kOwner, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "owner needs a selected token");
  dnd::ChatCommand owner = ChatCommandOf(dnd::ChatCommandKind::kOwner);
  owner.text = "alice";
  dnd::ChatRouteContext monster = host;
  monster.token_is_character = false;
  Expect(
      dnd::RouteChat(owner, monster).notice == dnd::ChatNotice::kMonsterOwnerDm,
      "a monster cannot be handed to a player");
  owner.text = "dm";
  const auto monster_owner =
      CommandIn<dnd::SetTokenOwner>(dnd::RouteChat(owner, monster));
  Expect(monster_owner.has_value() && monster_owner->id == 5 &&
             monster_owner->owner == "dm",
         "dm in any case can own a monster");
  owner.text = "alice";
  const auto char_owner =
      CommandIn<dnd::SetTokenOwner>(dnd::RouteChat(owner, host));
  Expect(char_owner.has_value() && char_owner->owner == "alice",
         "a character can be handed to a player");

  // Переименование: только DM.
  dnd::ChatRouteContext client_dm = player;
  client_dm.is_dm = true;
  client_dm.has_token = false;
  Expect(RouteOf(dnd::ChatCommandKind::kRename, player).notice ==
             dnd::ChatNotice::kRenameDmOnly,
         "a player cannot rename tokens");
  Expect(RouteOf(dnd::ChatCommandKind::kRename, client_dm).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "rename still needs a token");
  dnd::ChatCommand rename = ChatCommandOf(dnd::ChatCommandKind::kRename);
  rename.text = "Герой";
  const auto rename_command =
      CommandIn<dnd::RenameToken>(dnd::RouteChat(rename, host));
  Expect(rename_command.has_value() && rename_command->id == 5 &&
             rename_command->name == "Герой",
         "rename carries id and name");

  // Портрет и максимум HP.
  dnd::ChatCommand portrait = ChatCommandOf(dnd::ChatCommandKind::kPortrait);
  portrait.text = "face.png";
  const auto portrait_command =
      CommandIn<dnd::SetTokenPortrait>(dnd::RouteChat(portrait, host));
  Expect(
      portrait_command.has_value() && portrait_command->portrait == "face.png",
      "portrait carries the file name");
  Expect(RouteOf(dnd::ChatCommandKind::kPortrait, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "portrait needs a selected token");
  dnd::ChatCommand max_hp = ChatCommandOf(dnd::ChatCommandKind::kMaxHp);
  max_hp.value = 30;
  const auto max_hp_command =
      CommandIn<dnd::SetTokenMaxHp>(dnd::RouteChat(max_hp, host));
  Expect(max_hp_command.has_value() && max_hp_command->max_hp == 30,
         "max hp carries the new value");

  // Урон и лечение.
  dnd::ChatCommand damage = ChatCommandOf(dnd::ChatCommandKind::kDamage);
  damage.value = 7;
  damage.damage_type = dnd::DamageType::kFire;
  const auto damage_command =
      CommandIn<dnd::DamageToken>(dnd::RouteChat(damage, player));
  Expect(damage_command.has_value() && damage_command->id == 9 &&
             damage_command->amount == 7 &&
             damage_command->damage_type == dnd::DamageType::kFire,
         "damage carries type and amount");
  dnd::ChatCommand heal = ChatCommandOf(dnd::ChatCommandKind::kHeal);
  heal.value = 4;
  const auto heal_command =
      CommandIn<dnd::HealToken>(dnd::RouteChat(heal, player));
  Expect(heal_command.has_value() && heal_command->amount == 4,
         "heal carries the amount");
  Expect(RouteOf(dnd::ChatCommandKind::kDamage, host).kind ==
             dnd::ChatRouteKind::kCommand,
         "the host can damage through the route");

  // Спасбросок от смерти и стабилизация.
  dnd::ChatRouteContext down = host;
  down.token_hp = 0;
  Expect(RouteOf(dnd::ChatCommandKind::kDeathSave, host).notice ==
             dnd::ChatNotice::kDeathSaveZeroHp,
         "death saves need 0 hp");
  Expect(RouteOf(dnd::ChatCommandKind::kDeathSave, down).kind ==
             dnd::ChatRouteKind::kCommand,
         "a downed token rolls a death save");
  Expect(RouteOf(dnd::ChatCommandKind::kStabilize, player).notice ==
             dnd::ChatNotice::kStabilizeDmOnly,
         "only the dm stabilizes");
  Expect(RouteOf(dnd::ChatCommandKind::kStabilize, host).notice ==
             dnd::ChatNotice::kStabilizeZeroHp,
         "stabilize needs 0 hp");
  Expect(RouteOf(dnd::ChatCommandKind::kStabilize, down).kind ==
             dnd::ChatRouteKind::kCommand,
         "a downed token can be stabilized");

  // Отдых и падение — только хост.
  Expect(RouteOf(dnd::ChatCommandKind::kRest, player).notice ==
             dnd::ChatNotice::kRestDmOnly,
         "a player cannot call a rest");
  dnd::ChatCommand rest = ChatCommandOf(dnd::ChatCommandKind::kRest);
  rest.long_rest = true;
  rest.value = 2;
  const auto rest_command =
      CommandIn<dnd::RestParty>(dnd::RouteChat(rest, host));
  Expect(rest_command.has_value() && rest_command->long_rest &&
             rest_command->hit_dice == 2,
         "rest carries the long rest flag and hit dice");
  Expect(RouteOf(dnd::ChatCommandKind::kFall, player).notice ==
             dnd::ChatNotice::kFallDmOnly,
         "a player cannot fall a token");
  dnd::ChatCommand fall = ChatCommandOf(dnd::ChatCommandKind::kFall);
  fall.value = 30;
  const auto fall_command =
      CommandIn<dnd::FallToken>(dnd::RouteChat(fall, host));
  Expect(fall_command.has_value() && fall_command->feet == 30,
         "falling carries the height");

  // Время.
  Expect(RouteOf(dnd::ChatCommandKind::kTime, player).notice ==
             dnd::ChatNotice::kTimeDmOnly,
         "a player cannot move time");
  dnd::ChatCommand time = ChatCommandOf(dnd::ChatCommandKind::kTime);
  time.value = 600;
  const auto time_command =
      CommandIn<dnd::AdvanceTime>(dnd::RouteChat(time, host));
  Expect(time_command.has_value() && time_command->seconds == 600,
         "advance time carries seconds");

  // Области обзора.
  Expect(RouteOf(dnd::ChatCommandKind::kReveal, player).notice ==
             dnd::ChatNotice::kRevealDmOnly,
         "a player cannot reveal");
  Expect(RouteOf(dnd::ChatCommandKind::kRevealOff, player).notice ==
             dnd::ChatNotice::kRevealDmOnly,
         "a player cannot clear reveals");
  Expect(RouteOf(dnd::ChatCommandKind::kRevealOff, host).kind ==
             dnd::ChatRouteKind::kCommand,
         "clear reveals needs no cursor");
  dnd::ChatRouteContext off_map = host;
  off_map.cursor_on_map = false;
  Expect(RouteOf(dnd::ChatCommandKind::kReveal, off_map).notice ==
             dnd::ChatNotice::kRevealOffMap,
         "reveal needs the cursor on the map");
  const auto reveal_command =
      CommandIn<dnd::RevealArea>(RouteOf(dnd::ChatCommandKind::kReveal, host));
  Expect(reveal_command.has_value() && reveal_command->cell.x == 3 &&
             reveal_command->cell.y == 4 &&
             reveal_command->radius == dnd::kRevealRadiusCells,
         "reveal uses the cursor cell and radius");
  const auto hide_command =
      CommandIn<dnd::HideArea>(RouteOf(dnd::ChatCommandKind::kUnreveal, host));
  Expect(hide_command.has_value() &&
             hide_command->radius == dnd::kRevealRadiusCells,
         "unreveal closes the same circle");

  // Опыт.
  Expect(RouteOf(dnd::ChatCommandKind::kXp, player).notice ==
             dnd::ChatNotice::kXpDmOnly,
         "a player cannot award xp");
  dnd::ChatCommand xp_party = ChatCommandOf(dnd::ChatCommandKind::kXp);
  xp_party.value = 300;
  xp_party.party = true;
  const auto xp_party_command =
      CommandIn<dnd::AwardXp>(dnd::RouteChat(xp_party, host));
  Expect(xp_party_command.has_value() && xp_party_command->party &&
             xp_party_command->amount == 300,
         "party xp needs no selected token");
  dnd::ChatCommand xp_one = ChatCommandOf(dnd::ChatCommandKind::kXp);
  xp_one.value = 50;
  Expect(dnd::RouteChat(xp_one, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "single xp needs a selected token");
  const auto xp_one_command =
      CommandIn<dnd::AwardXp>(dnd::RouteChat(xp_one, host));
  Expect(xp_one_command.has_value() && xp_one_command->id == 5 &&
             xp_one_command->amount == 50 && !xp_one_command->party,
         "single xp carries the token id");

  // Свет: метры превращаются в клетки.
  Expect(RouteOf(dnd::ChatCommandKind::kLight, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "light needs a selected token");
  dnd::ChatCommand light = ChatCommandOf(dnd::ChatCommandKind::kLight);
  light.light_bright_meters = 6;
  light.light_dim_meters = 12;
  const auto light_command =
      CommandIn<dnd::SetTokenLight>(dnd::RouteChat(light, player));
  Expect(light_command.has_value() && light_command->bright_cells == 4 &&
             light_command->dim_cells == 8,
         "light converts meters to cells");

  // Проверка навыка.
  Expect(RouteOf(dnd::ChatCommandKind::kCheck, player).notice ==
             dnd::ChatNotice::kCheckDmOnly,
         "a player cannot roll skill checks");
  dnd::ChatCommand check = ChatCommandOf(dnd::ChatCommandKind::kCheck);
  check.skill = dnd::Skill::kStealth;
  check.save_dc = 15;
  const auto check_command =
      CommandIn<dnd::SkillCheck>(dnd::RouteChat(check, host));
  Expect(check_command.has_value() &&
             check_command->skill == dnd::Skill::kStealth &&
             check_command->dc == 15 && check_command->id == 5,
         "skill check carries skill and dc");

  // Снаряжение.
  dnd::ChatCommand equip = ChatCommandOf(dnd::ChatCommandKind::kEquip);
  equip.text = "longsword";
  const auto equip_command =
      CommandIn<dnd::EquipWeapon>(dnd::RouteChat(equip, player));
  Expect(equip_command.has_value() && equip_command->item_id == "longsword",
         "equip carries the item id");
  const auto unequip_command = CommandIn<dnd::EquipWeapon>(
      RouteOf(dnd::ChatCommandKind::kUnequip, player));
  Expect(unequip_command.has_value() && unequip_command->item_id.empty(),
         "unequip clears the item id");
  dnd::ChatCommand armor = ChatCommandOf(dnd::ChatCommandKind::kArmor);
  armor.text = "chain";
  const auto armor_command =
      CommandIn<dnd::SetArmor>(dnd::RouteChat(armor, player));
  Expect(armor_command.has_value() && armor_command->item_id == "chain" &&
             !armor_command->shield,
         "armor carries the item id");
  dnd::ChatCommand shield = ChatCommandOf(dnd::ChatCommandKind::kShield);
  shield.shield = true;
  const auto shield_command =
      CommandIn<dnd::SetShield>(dnd::RouteChat(shield, player));
  Expect(shield_command.has_value() && shield_command->on,
         "shield carries the on flag");

  // Заклинание.
  dnd::ChatCommand cast = ChatCommandOf(dnd::ChatCommandKind::kCast);
  cast.cast_spell_id = "fire_bolt";
  cast.cast_slot_level = 1;
  const auto cast_command =
      CommandIn<dnd::CastSpell>(dnd::RouteChat(cast, player));
  Expect(cast_command.has_value() && cast_command->token == 9 &&
             cast_command->spell_index == -1 && cast_command->slot_level == 1 &&
             cast_command->spell_id == "fire_bolt" &&
             cast_command->target == 0 && cast_command->cell.x == 1 &&
             cast_command->cell.y == 1,
         "cast uses the token, slot, spell id and cursor cell");
  Expect(RouteOf(dnd::ChatCommandKind::kCast, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "cast needs a selected token");

  // Вдохновение героя: выдаёт только DM и только выбранному токену.
  Expect(RouteOf(dnd::ChatCommandKind::kInspiration, player).notice ==
             dnd::ChatNotice::kInspirationDmOnly,
         "a player cannot grant heroic inspiration");
  const auto inspiration_grant = CommandIn<dnd::SetInspiration>(
      RouteOf(dnd::ChatCommandKind::kInspiration, host));
  Expect(inspiration_grant.has_value() && inspiration_grant->id == 5 &&
             inspiration_grant->on,
         "grant carries the selected token");
  dnd::ChatCommand inspiration_off =
      ChatCommandOf(dnd::ChatCommandKind::kInspiration);
  inspiration_off.inspiration_off = true;
  const auto inspiration_remove =
      CommandIn<dnd::SetInspiration>(dnd::RouteChat(inspiration_off, host));
  Expect(inspiration_remove.has_value() && !inspiration_remove->on,
         "off removes the inspiration");
  Expect(RouteOf(dnd::ChatCommandKind::kInspiration, no_token).notice ==
             dnd::ChatNotice::kSelectTokenForCommand,
         "inspiration needs a selected token");
}

auto TestNumberInput() -> void {
  int value = 0;
  Expect(dnd::ParseSignedNumber("42", value) && value == 42,
         "a plain integer parses");
  Expect(dnd::ParseSignedNumber("-7", value) && value == -7,
         "a negative integer parses");
  Expect(!dnd::ParseSignedNumber("", value), "an empty number is refused");
  Expect(!dnd::ParseSignedNumber("12x", value), "a trailing letter is refused");
  Expect(!dnd::ParseSignedNumber(" 5", value), "a leading space is refused");
  Expect(!dnd::ParseSignedNumber("99999999999999", value),
         "an over-range number is refused");

  std::string buffer;
  dnd::AppendBoundedNumber(buffer, "1x5", 0, 200, false);
  Expect(buffer == "15", "letters are skipped inside a bounded number");
  dnd::AppendBoundedNumber(buffer, "0", 0, 200, false);
  Expect(buffer == "150", "an in-range value is accepted");
  dnd::AppendBoundedNumber(buffer, "0", 0, 200, false);
  Expect(buffer == "150", "a digit above the maximum is refused");
  buffer.clear();
  dnd::AppendBoundedNumber(buffer, "-5", 0, 10, false);
  Expect(buffer == "5", "a minus is ignored when negatives are off");
  buffer.clear();
  dnd::AppendBoundedNumber(buffer, "-5", -10, 10, true);
  Expect(buffer == "-5", "a leading minus is accepted when allowed");
  dnd::AppendBoundedNumber(buffer, "-3", -10, 10, true);
  Expect(buffer == "-5", "a minus in the middle is ignored");
  buffer.clear();
  dnd::AppendBoundedNumber(buffer, "-20", -10, 10, true);
  Expect(buffer == "-2", "an out-of-range signed digit is refused");
  buffer.clear();
  dnd::AppendBoundedNumber(buffer, "-", 0, 10, true);
  Expect(buffer == "-", "a lone minus can be typed");

  // Проверка кандидата целиком: то же правило для вставки в середину.
  Expect(dnd::AcceptBoundedNumber("", 0, 30, false),
         "an empty number is a valid draft");
  Expect(dnd::AcceptBoundedNumber("30", 0, 30, false),
         "the upper bound is accepted");
  Expect(!dnd::AcceptBoundedNumber("31", 0, 30, false),
         "a number above the bound is refused");
  Expect(!dnd::AcceptBoundedNumber("-1", 0, 30, false),
         "a minus is refused when negatives are off");
  Expect(dnd::AcceptBoundedNumber("-", -10, 10, true),
         "a lone minus is a valid draft when allowed");
  Expect(!dnd::AcceptBoundedNumber("1x", 0, 30, false),
         "a letter inside the candidate is refused");
}

}  // namespace

auto RunAppLogicTests() -> void {
  TestUiScaleMath();
  TestInspectorSteps();
  TestConditionsDraftOps();
  TestSheetTextInput();
  TestClassChatRouting();
  TestChatRouting();
  TestNumberInput();
}
