#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "app/app.h"
#include "app/icon_png.h"
#include "app/strings.h"
#include "app/update_service.h"
#include "core/abilities.h"
#include "core/attack.h"
#include "core/bestiary.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/damage.h"
#include "core/dice.h"
#include "core/editor_token.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/movement.h"
#include "core/navigation.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_io.h"
#include "core/scene_light.h"
#include "core/sheet_update.h"
#include "core/skills.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "net/tcp_socket.h"
#include "render/grid_renderer.h"
#include "render/menu_renderer.h"
#include "render/text_field.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

namespace {
constexpr int kWindowWidth = 1280;

constexpr int kWindowHeight = 720;

constexpr int kMapWidth = 24;

constexpr int kMapHeight = 12;
// В игре обзор не ограничен радиусом: предел есть только в тестах.

constexpr int kSightRadius = 0;

constexpr float kFontSize = 16.0F;
// Шаги масштаба интерфейса: 100%, 125%, 150%, 200%.
constexpr std::array<float, 4> kUiScales{1.0F, 1.25F, 1.5F, 2.0F};
// Логический минимум окна: панель меню 640x660 плюс поля вокруг, в единицах
// отрисовки. При масштабе интерфейса минимум растёт вместе с ним, иначе окно
// можно сузить так, что панель и подсказка обрезаются.

constexpr float kMenuMinWidthLogical = 680.0F;

constexpr float kMenuMinHeightLogical = 720.0F;
constexpr std::chrono::seconds kReconnectDelay{2};

constexpr std::size_t kUndoDepth = 10;

constexpr TokenId kHeroId = 1;

constexpr TokenId kGoblinId = 2;

constexpr TokenId kAllyId = 3;

constexpr std::array<std::uint32_t, 6> kTokenPalette{{
    0xC85046U,
    0x46A864U,
    0x507AC8U,
    0xC8A83CU,
    0x9C6CC8U,
    0x46B8B8U,
}};

constexpr std::size_t kAutoTokenColorCount = 4;
// Предел подписи броска с именем токена: совпадает с kMaxRollLabel
// в game_server.cpp.

constexpr std::size_t kMaxLabelBytes = 64;

// Следующий цвет палитры после текущего; токен без своего цвета начинает
// с автоматического цвета по id.
}  // namespace

#include "app/app_text.h"

auto App::OpenSheet() -> void {
  const Token* token =
      in_editor_ ? FindEditorToken(selected_id_) : FindSelectedToken();
  if (token == nullptr) {
    ShowStatus(std::string(strings::kSelectToken));
    return;
  }
  // Чужой лист персонажа открыт на просмотр: правит листы только DM.
  // В редакторе лист всегда правит DM.
  if (!in_editor_ && !CanOpenSheet(*token)) {
    ShowStatus(std::string(strings::kSheetNoAccess));
    return;
  }
  sheet_state_.active_ = true;
  sheet_state_.read_only_ = !in_editor_ && !IsDm();
  sheet_state_.hovered_field_.reset();
  sheet_field_dragging_ = false;
  conditions_active_ = false;
  conditions_read_only_ = false;
  bestiary_active_ = false;
  actions_active_ = false;
  combat_active_ = false;
  editor_state_.token_edit_ = false;
  editor_state_.token_edit_field_.edit.SetText(std::string_view{});
  editor_state_.token_edit_field_.ClearComposition();
  editor_state_.token_edit_field_.Blur();
  editor_state_.token_edit_ignore_text_ = false;
  sheet_state_.token_id_ = token->id;
  sheet_state_.field_ = SheetField::kAc;
  sheet_state_.weapon_row_ = 0;
  sheet_state_.armor_row_ = 0;
  sheet_state_.weapon_scroll_ = 0;
  sheet_state_.armor_scroll_ = 0;
  sheet_state_.scroll_ = 0.0F;
  LoadSheetFields(*token);
  SheetEditFromText();
}

auto App::LoadSheetFields(const Token& token) -> void {
  sheet_state_.text_ = FormatSheetText(token);
}

auto App::CanEditSheetField() const -> bool {
  return SheetFieldEditable(sheet_state_.field_);
}

auto App::SheetFieldEditable(SheetField field) const -> bool {
  if (!sheet_state_.active_ || sheet_state_.read_only_) {
    return false;
  }
  // Переключатели и списки снаряжения правятся не текстом.
  if (field == SheetField::kAutoHp || field == SheetField::kAbilityMode ||
      field == SheetField::kEquipWeapon || field == SheetField::kEquipArmor) {
    return false;
  }
  // В режиме характеристик «Телосложение» и «Проверки» выводятся из значений.
  if (SheetFieldLocked(sheet_state_.text_, field)) {
    return false;
  }
  // Максимум HP в авто-режиме считается по костям хитов.
  if (field == SheetField::kMaxHp) {
    return sheet_state_.text_.auto_hp != "да" &&
           sheet_state_.text_.auto_hp != "1";
  }
  return true;
}

auto App::SheetEditFromText() -> void {
  const SheetField field = sheet_state_.field_;
  const std::string* buffer = SheetFieldText(sheet_state_.text_, field);
  if (buffer == nullptr || !CanEditSheetField()) {
    sheet_state_.edit_.Blur();
    sheet_state_.edit_.edit.SetValidator(nullptr);
    sheet_state_.edit_.edit.SetText(std::string_view{});
    sheet_state_.edit_.ClearComposition();
    return;
  }
  // Правила поля знает только core: TextEdit спрашивает AcceptSheetCandidate
  // перед тем, как принять кандидата после вставки или удаления.
  sheet_state_.edit_.edit.SetValidator(
      [field](std::string_view candidate) -> bool {
        return AcceptSheetCandidate(field, candidate);
      });
  sheet_state_.edit_.edit.SetText(*buffer);
  sheet_state_.edit_.scroll_x = 0.0F;
  sheet_state_.edit_.Focus(NowSeconds());
}

auto App::SheetTextFromEdit() -> void {
  if (!CanEditSheetField()) {
    return;
  }
  if (std::string* buffer =
          SheetFieldText(sheet_state_.text_, sheet_state_.field_);
      buffer != nullptr) {
    *buffer = sheet_state_.edit_.edit.Text();
  }
}

auto App::SelectSheetField(SheetField field) -> void {
  // У каждой страницы своя высота: смена страницы начинает её с начала, а
  // затем прокрутка доводит активное поле до видимой области.
  if (SheetPageOf(field) != SheetPageOf(sheet_state_.field_)) {
    sheet_state_.scroll_ = 0.0F;
  }
  sheet_state_.field_ = field;
  SheetEditFromText();
  ScrollSheetToField();
}

auto App::ClampSheetScroll() -> void {
  if (!sheet_state_.active_ || renderer_ == nullptr || text_ == nullptr) {
    sheet_state_.scroll_ = 0.0F;
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height) ||
      window_width <= 0 || window_height <= 0) {
    sheet_state_.scroll_ = 0.0F;
    return;
  }
  const SheetPanelLayout panel = ComputeSheetPanelLayout(
      static_cast<float>(window_width), static_cast<float>(window_height));
  const Token* token = SheetToken();
  const std::size_t known_spells = token != nullptr ? token->spells.size() : 0;
  const float max_scroll = SheetMaxScroll(panel, sheet_state_.field_,
                                          text_->LineHeight(), known_spells);
  sheet_state_.scroll_ = std::clamp(sheet_state_.scroll_, 0.0F, max_scroll);
}

auto App::ScrollSheetToField() -> void {
  if (!sheet_state_.active_ || renderer_ == nullptr || text_ == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height) ||
      window_width <= 0 || window_height <= 0) {
    return;
  }
  const Token* token = SheetToken();
  const std::size_t known_spells = token != nullptr ? token->spells.size() : 0;
  const SheetPanelLayout panel = ComputeSheetPanelLayout(
      static_cast<float>(window_width), static_cast<float>(window_height),
      sheet_state_.scroll_);
  sheet_state_.scroll_ =
      SheetScrollForField(panel, sheet_state_.field_, sheet_state_.field_,
                          text_->LineHeight(), known_spells);
}

auto App::ScrollSheetPage(int direction) -> void {
  if (!sheet_state_.active_ || renderer_ == nullptr || text_ == nullptr ||
      direction == 0) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height) ||
      window_width <= 0 || window_height <= 0) {
    return;
  }
  const SheetPanelLayout panel = ComputeSheetPanelLayout(
      static_cast<float>(window_width), static_cast<float>(window_height));
  const Token* token = SheetToken();
  const std::size_t known_spells = token != nullptr ? token->spells.size() : 0;
  const float line_height = text_->LineHeight();
  const float max_scroll =
      SheetMaxScroll(panel, sheet_state_.field_, line_height, known_spells);
  if (max_scroll <= 0.0F) {
    sheet_state_.scroll_ = 0.0F;
    return;
  }
  // Шаг — две строки сетки: страница листается заметно, но не скачками.
  const float step = 2.0F * kSheetRowStep;
  sheet_state_.scroll_ = std::clamp(
      sheet_state_.scroll_ + (direction > 0 ? step : -step), 0.0F, max_scroll);
}

auto App::ShowStatus(std::string_view message) -> void {
  if (in_editor_) {
    editor_state_.status_.Set(std::string(message));
    return;
  }
  view_.AddLocalLine(std::string(message));
}

auto App::SheetToken() const -> const Token* {
  if (in_editor_) {
    return FindEditorToken(sheet_state_.token_id_);
  }
  for (const Token& candidate : view_.Tokens()) {
    if (candidate.id == sheet_state_.token_id_) {
      return &candidate;
    }
  }
  return nullptr;
}

auto App::DrawActiveSheet() -> void {
  if (!sheet_state_.active_) {
    return;
  }
  const Token* token = SheetToken();
  if (token == nullptr) {
    CloseSheet();
    return;
  }
  SheetEquipView equipment;
  if (SheetPageOf(sheet_state_.field_) == SheetPage::kEquipment) {
    equipment.weapons = &weapons_;
    equipment.armors = &armors_;
    equipment.weapon_row = sheet_state_.weapon_row_;
    equipment.armor_row = sheet_state_.armor_row_;
    equipment.weapon_scroll = sheet_state_.weapon_scroll_;
    equipment.armor_scroll = sheet_state_.armor_scroll_;
  }
  ClampSheetScroll();
  DrawSheetPanel(renderer_, text_.get(), *token, sheet_state_.field_,
                 sheet_state_.text_, sheet_state_.read_only_,
                 &sheet_state_.edit_, sheet_field_cache_, NowSeconds(),
                 sheet_state_.hovered_field_, equipment, &sheet_scrollbars_,
                 sheet_state_.scroll_, &sheet_page_scrollbar_);
}

auto App::HandleSheetMouseDown(const SDL_MouseButtonEvent& button) -> void {
  if (button.button != SDL_BUTTON_LEFT || !sheet_state_.active_ ||
      renderer_ == nullptr || text_ == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height) ||
      window_width <= 0 || window_height <= 0) {
    return;
  }
  const auto width = static_cast<float>(window_width);
  const auto height = static_cast<float>(window_height);
  const SheetPanelLayout panel =
      ComputeSheetPanelLayout(width, height, sheet_state_.scroll_);
  if (button.x < panel.x || button.x > panel.x + panel.width ||
      button.y < panel.y || button.y > panel.y + panel.height) {
    // Клик мимо панели закрывает лист, как Esc, и не сохраняет правки.
    CloseSheet();
    return;
  }
  const float line_height = text_->LineHeight();
  const SheetPage page = SheetPageOf(sheet_state_.field_);
  if (page == SheetPage::kEquipment) {
    const SheetEquipLayout equip = ComputeSheetEquipLayout(panel, line_height);
    const std::optional<SheetEquipHit> hit = SheetEquipRowAt(
        equip, weapons_.size(), armors_.size(), sheet_state_.weapon_scroll_,
        sheet_state_.armor_scroll_, button.x, button.y);
    if (hit.has_value()) {
      sheet_state_.field_ =
          hit->armor ? SheetField::kEquipArmor : SheetField::kEquipWeapon;
      if (hit->armor) {
        sheet_state_.armor_row_ = hit->row;
        sheet_state_.armor_scroll_ =
            FollowRow(sheet_state_.armor_row_, sheet_state_.armor_scroll_,
                      armors_.size(), kEquipmentVisibleRows);
      } else {
        sheet_state_.weapon_row_ = hit->row;
        sheet_state_.weapon_scroll_ =
            FollowRow(sheet_state_.weapon_row_, sheet_state_.weapon_scroll_,
                      weapons_.size(), kEquipmentVisibleRows);
      }
      // Строка каталога — не текстовое поле, каретку снимаем.
      SheetEditFromText();
      return;
    }
    if (sheet_state_.read_only_) {
      SelectSheetField(FirstSheetField(NextSheetPage(page, 1)));
    }
    return;
  }
  if (sheet_state_.read_only_) {
    // Просмотр: клик по панели листает страницы вперёд, поле не выбирается.
    SelectSheetField(FirstSheetField(NextSheetPage(page, 1)));
    return;
  }
  const Token* token = SheetToken();
  const std::size_t known_spells = token != nullptr ? token->spells.size() : 0;
  const std::optional<SheetFieldHit> hit =
      SheetFieldAt(width, height, line_height, sheet_state_.field_,
                   known_spells, sheet_state_.scroll_, button.x, button.y);
  if (!hit.has_value()) {
    // Клик по пустому месту ничего не делает и фокус не сбрасывает.
    return;
  }
  if (hit->field != sheet_state_.field_) {
    SelectSheetField(hit->field);
  }
  if (!CanEditSheetField()) {
    return;
  }
  const bool word = button.clicks >= 2;
  PlaceSheetCaret(hit->rect, button.x,
                  (SDL_GetModState() & SDL_KMOD_SHIFT) != 0, word);
  sheet_field_dragging_ = !word;
}

auto App::HandleSheetMouseMotion(const SDL_MouseMotionEvent& motion) -> void {
  if (!sheet_state_.active_ || renderer_ == nullptr || text_ == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height) ||
      window_width <= 0 || window_height <= 0) {
    return;
  }
  mouse_x_ = motion.x;
  mouse_y_ = motion.y;
  const float line_height = text_->LineHeight();
  const Token* token = SheetToken();
  const std::size_t known_spells = token != nullptr ? token->spells.size() : 0;
  // Hover: поле под курсором на текущей странице. В просмотре и на странице
  // снаряжения текстовых полей нет — строки списков ловят клик сами.
  sheet_state_.hovered_field_.reset();
  if (!sheet_state_.read_only_ &&
      SheetPageOf(sheet_state_.field_) != SheetPage::kEquipment) {
    const std::optional<SheetFieldHit> hit = SheetFieldAt(
        static_cast<float>(window_width), static_cast<float>(window_height),
        line_height, sheet_state_.field_, known_spells, sheet_state_.scroll_,
        motion.x, motion.y);
    if (hit.has_value()) {
      sheet_state_.hovered_field_ = hit->field;
    }
  }
  UpdateTextCursor(sheet_state_.hovered_field_.has_value() &&
                   SheetFieldEditable(*sheet_state_.hovered_field_));
  if (!sheet_field_dragging_ || !CanEditSheetField()) {
    return;
  }
  const SheetPanelLayout panel = ComputeSheetPanelLayout(
      static_cast<float>(window_width), static_cast<float>(window_height),
      sheet_state_.scroll_);
  const std::optional<SheetRect> rect =
      SheetFieldRect(panel, sheet_state_.field_, sheet_state_.field_,
                     line_height, known_spells);
  if (!rect.has_value()) {
    return;
  }
  PlaceSheetCaret(*rect, motion.x, true, false);
}

auto App::PlaceSheetCaret(const SheetRect& rect, float x, bool extend,
                          bool select_word) -> void {
  if (!CanEditSheetField() || text_ == nullptr) {
    return;
  }
  const SDL_FRect field_rect{rect.x, rect.y, rect.w, rect.h};
  const TextFieldView view{
      .text = sheet_state_.edit_.edit.Text(),
      .caret = sheet_state_.edit_.edit.Caret(),
      .anchor = sheet_state_.edit_.edit.Anchor(),
      .scroll_x = sheet_state_.edit_.scroll_x,
      .focused = true,
  };
  const std::size_t caret =
      CaretByteAt(sheet_field_cache_, *text_, field_rect, view, x);
  if (select_word) {
    sheet_state_.edit_.edit.SelectWordAt(caret);
  } else {
    sheet_state_.edit_.edit.PlaceCaret(caret, extend);
  }
  sheet_state_.edit_.Touch(NowSeconds());
}

auto App::CloseSheet() -> void {
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  sheet_state_.token_id_ = 0;
  sheet_state_.hovered_field_.reset();
  sheet_field_dragging_ = false;
  sheet_state_.edit_.Blur();
  sheet_state_.edit_.edit.SetValidator(nullptr);
  sheet_state_.edit_.edit.SetText(std::string_view{});
  sheet_state_.edit_.ClearComposition();
}

auto App::SaveSheet() -> void {
  if (sheet_state_.read_only_) {
    CloseSheet();
    return;
  }
  SheetValues values;
  if (!ReadSheetValues(values)) {
    return;
  }
  if (in_editor_) {
    Token* token = FindEditorToken(sheet_state_.token_id_);
    if (token == nullptr) {
      CloseSheet();
      return;
    }
    ApplySheetValues(*token, values);
    editor_state_.status_.Set(std::string(strings::kEditorSheetSaved) +
                              token->name);
    CloseSheet();
    return;
  }
  const Token* token = SheetToken();
  if (token == nullptr) {
    CloseSheet();
    return;
  }
  SendCommand(UpdateTokenSheet{
      .id = token->id,
      .ac = values.ac,
      .speed = values.speed,
      .notes = std::move(values.notes),
      .attack_bonus = values.attack,
      .save_bonus = values.save,
      .initiative_bonus = values.initiative,
      .damage = std::move(values.damage),
      .temp_hp = values.temp_hp,
      .hit_die = values.hit_die,
      .con_modifier = values.con,
      .max_hp = values.max_hp,
      .auto_hp = values.auto_hp,
      .hit_dice_count = values.hit_dice_count,
      .attack_range = values.attack_range,
      .resist = values.resist,
      .vulnerable = values.vulnerable,
      .immune = values.immune,
      .swim_speed = values.swim,
      .climb_speed = values.climb,
      .darkvision_cells = LightCellsFromMeters(values.darkvision),
      .skill_bonus = values.skill,
      .skill_proficiency = values.proficiencies,
      .abilities = values.abilities,
      .ability_mode = values.ability_mode,
      .save_proficiency = values.save_proficiencies});
  CloseSheet();
}

auto App::ReadSheetValues(SheetValues& values) -> bool {
  const SheetError error = ParseSheetValues(sheet_state_.text_, values);
  switch (error) {
    case SheetError::kNone:
      return true;
    case SheetError::kNumber:
      ShowStatus(std::string(strings::kSheetBadNumber));
      return false;
    case SheetError::kHitDie:
      ShowStatus(std::string(strings::kSheetBadHitDie));
      return false;
    case SheetError::kCon:
      ShowStatus(std::string(strings::kSheetBadCon));
      return false;
    case SheetError::kRange:
      ShowStatus(std::string(strings::kSheetBadRange));
      return false;
    case SheetError::kDarkvision:
      ShowStatus(std::string(strings::kSheetBadDarkvision));
      return false;
    case SheetError::kMaxHp:
      ShowStatus(std::string(strings::kSheetBadMaxHp));
      return false;
    case SheetError::kAutoHp:
      ShowStatus(std::string(strings::kSheetBadAutoHp));
      return false;
    case SheetError::kHitDiceCount:
      ShowStatus(std::string(strings::kSheetBadHitDiceCount));
      return false;
    case SheetError::kDamage:
      ShowStatus(std::string(strings::kSheetBadDamage));
      return false;
    case SheetError::kDamageType:
      ShowStatus(std::string(strings::kSheetBadDamageType));
      return false;
    case SheetError::kSkill:
      ShowStatus(std::string(strings::kSheetBadSkill));
      return false;
    case SheetError::kProficiency:
      ShowStatus(std::string(strings::kSheetBadProficiency));
      return false;
    case SheetError::kAbilityScore:
      ShowStatus(std::string(strings::kSheetBadAbilityScore));
      return false;
    case SheetError::kAbilityMode:
      ShowStatus(std::string(strings::kSheetBadAbilityMode));
      return false;
    case SheetError::kSaveProficiency:
      ShowStatus(std::string(strings::kSheetBadSaveProficiency));
      return false;
    case SheetError::kSpellSlots:
      ShowStatus(std::string(strings::kSheetBadSpellSlots));
      return false;
  }
  return false;
}

auto App::AttackTarget(bool advantage, bool disadvantage, bool knockout)
    -> void {
  const Token* attacker = FindSelectedToken();
  if (attacker == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (advantage && disadvantage) {
    view_.AddLocalLine(std::string(strings::kAttackModes));
    return;
  }
  // Нокаут 2024 — только удар в ближнем бою: дальнобойный профиль не годится.
  if (knockout && AttackNormalRangeCells(*attacker) > 0) {
    view_.AddLocalLine(std::string(strings::kKnockoutMeleeOnly));
    return;
  }
  const Cell cell = CellFromPixel(mouse_x_, mouse_y_);
  const TokenId target_id = TokenAt(cell);
  if (target_id == 0) {
    view_.AddLocalLine(std::string(strings::kAttackNoTarget));
    return;
  }
  if (target_id == attacker->id) {
    view_.AddLocalLine(std::string(strings::kAttackSelf));
    return;
  }
  // Клиент и взятый DM-ом персонаж в чужой ход отправляют атаку как реакцию:
  // сервер проверит запас реакции и соседнюю цель. Мастерские токены DM
  // (монстры, NPC, свободные персонажи) ход не соблюдают.
  const Encounter& encounter = view_.EncounterState();
  const bool own_turn = !encounter.active ||
                        (encounter.turn_index < encounter.order.size() &&
                         encounter.order[encounter.turn_index] == attacker->id);
  const bool opponent_turn = encounter.active && !own_turn;
  const bool reaction = FollowsPlayerRules(*attacker, IsDm()) && opponent_turn;
  // Клиент проверяет досягаемость сам, чтобы не гонять команду впустую;
  // сервер проверяет ещё раз. Правило одно: профиль оружия (Reach, дистанции)
  // или ручная дальность старого листа. В чужой ход дистанцию решает сервер:
  // атака по возможности бьёт по оставленной клетке, и мастерский токен DM
  // (монстр, NPC, свободный персонаж) тоже бьёт реакцией.
  const int distance_cells = std::max(std::abs(attacker->cell.x - cell.x),
                                      std::abs(attacker->cell.y - cell.y));
  if (!opponent_turn && !IsAttackInReach(*attacker, distance_cells)) {
    view_.AddLocalLine(std::string(strings::kAttackOutOfReach));
    return;
  }
  SendCommand(AttackToken{.attacker = attacker->id,
                          .target = target_id,
                          .advantage = advantage,
                          .disadvantage = disadvantage,
                          .reaction = reaction,
                          .knockout = knockout});
}

auto App::UseInspiration() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (!token->heroic_inspiration) {
    view_.AddLocalLine(std::string(strings::kNoInspiration));
    return;
  }
  if (token->inspiration_armed) {
    view_.AddLocalLine(std::string(strings::kInspirationArmed));
    return;
  }
  SendCommand(SpendInspiration{.id = token->id});
}

auto App::CycleAttackProfile(int delta) -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (token->attacks.size() < 2) {
    view_.AddLocalLine(std::string(strings::kOneWeaponInHands));
    return;
  }
  const int count = static_cast<int>(token->attacks.size());
  int index = (token->attack_index + delta) % count;
  if (index < 0) {
    index += count;
  }
  // В редакторе лист правится на месте, в игре профиль выбирает сервер.
  if (in_editor_) {
    Token* edited = FindEditorToken(token->id);
    if (edited == nullptr) {
      return;
    }
    edited->attack_index = index;
    return;
  }
  SendCommand(SelectAttack{.id = token->id, .index = index});
}

auto App::RollSave() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  SendCommand(RollExpression{
      .expression =
          "d20" + FormatBonus(SaveBonus(*token, Ability::kConstitution)),
      .label = RollLabel(token->ability_mode ? "Спасбросок Тел" : "Спасбросок",
                         token->name),
  });
}

auto App::RollInitiative() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  SendCommand(
      RollExpression{.expression = "d20" + FormatBonus(InitiativeBonus(*token)),
                     .label = RollLabel("Инициатива", token->name)});
}

auto App::HandleSheetTextInput(const char* text) -> void {
  if (text == nullptr || !CanEditSheetField()) {
    return;
  }
  sheet_state_.edit_.edit.Insert(text);
  sheet_state_.edit_.Touch(NowSeconds());
  SheetTextFromEdit();
}

auto App::HandleSheetKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.key == SDLK_ESCAPE) {
    CloseSheet();
    return;
  }
  // Листать страницы и ходить по полям можно и в режиме просмотра: клиент
  // открывает чужой лист только для чтения, но характеристики ему видны.
  if (key.key == SDLK_TAB) {
    const bool back = (key.mod & SDL_KMOD_SHIFT) != 0;
    SelectSheetField(StepSheetField(sheet_state_.field_, back ? -1 : 1));
    return;
  }
  if (key.key == SDLK_PAGEDOWN || key.key == SDLK_PAGEUP) {
    const int delta = key.key == SDLK_PAGEDOWN ? 1 : -1;
    SelectSheetField(FirstSheetField(
        NextSheetPage(SheetPageOf(sheet_state_.field_), delta)));
    return;
  }
  if (HandleSheetEquipmentKey(key)) {
    return;
  }
  if (sheet_state_.read_only_) {
    return;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    if (sheet_state_.field_ == SheetField::kSpellList) {
      const Token* token = FindSelectedToken();
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectToken));
        return;
      }
      if (!sheet_state_.text_.spell_list_raw.empty()) {
        SendCommand(
            AddSpell{.id = token->id,
                     .spell_id = std::move(sheet_state_.text_.spell_list_raw)});
        sheet_state_.text_.spell_list_raw.clear();
        sheet_state_.edit_.edit.SetText(std::string_view{});
      }
      return;
    }
    SaveSheet();
    return;
  }
  if ((sheet_state_.field_ == SheetField::kAutoHp ||
       sheet_state_.field_ == SheetField::kAbilityMode) &&
      (key.key == SDLK_SPACE || key.key == SDLK_LEFT ||
       key.key == SDLK_RIGHT)) {
    ToggleSheetFlag(sheet_state_.text_, sheet_state_.field_);
    return;
  }
  // Каретка, выделение, буфер обмена, Ctrl+Backspace и Ctrl+Z (только текст
  // поля): общий путь поля, как у меню, чата и условий.
  if (CanEditSheetField() && HandleFieldKey(sheet_state_.edit_, key)) {
    SheetTextFromEdit();
    return;
  }
}

auto App::ScrollSheetEquipment(int delta) -> void {
  if (sheet_state_.field_ == SheetField::kEquipWeapon) {
    sheet_state_.weapon_scroll_ =
        ScrollWindow(sheet_state_.weapon_scroll_, delta, weapons_.size(),
                     kEquipmentVisibleRows);
    return;
  }
  sheet_state_.armor_scroll_ = ScrollWindow(
      sheet_state_.armor_scroll_, delta, armors_.size(), kEquipmentVisibleRows);
}

auto App::HandleSheetEquipmentKey(const SDL_KeyboardEvent& key) -> bool {
  if (SheetPageOf(sheet_state_.field_) != SheetPage::kEquipment) {
    return false;
  }
  const Token* token = SheetToken();
  if (token == nullptr) {
    return false;
  }
  // Список листается и в режиме просмотра: чужое снаряжение видно всем.
  // PgUp/PgDn заняты сменой страницы, поэтому строки ходят только ↑/↓.
  if (key.key == SDLK_UP || key.key == SDLK_DOWN) {
    const int delta = key.key == SDLK_UP ? -1 : 1;
    if (sheet_state_.field_ == SheetField::kEquipWeapon) {
      sheet_state_.weapon_row_ =
          StepIndex(sheet_state_.weapon_row_, delta, weapons_.size());
      sheet_state_.weapon_scroll_ =
          FollowRow(sheet_state_.weapon_row_, sheet_state_.weapon_scroll_,
                    weapons_.size(), kEquipmentVisibleRows);
    } else {
      sheet_state_.armor_row_ =
          StepIndex(sheet_state_.armor_row_, delta, armors_.size());
      sheet_state_.armor_scroll_ =
          FollowRow(sheet_state_.armor_row_, sheet_state_.armor_scroll_,
                    armors_.size(), kEquipmentVisibleRows);
    }
    return true;
  }
  if (sheet_state_.read_only_) {
    return true;
  }
  // U снимает оружие: в режиме характеристик остаётся безоружный удар.
  if (key.key == SDLK_U && sheet_state_.field_ == SheetField::kEquipWeapon) {
    SendCommand(EquipWeapon{.id = token->id, .item_id = std::string{}});
    return true;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    ApplySheetEquipmentRow();
    return true;
  }
  return false;
}

auto App::ApplySheetEquipmentRow() -> void {
  const Token* token = SheetToken();
  if (token == nullptr || sheet_state_.read_only_) {
    return;
  }
  if (in_editor_) {
    // В редакторе токен правится на месте: команды отправлять некуда.
    Token* edited = FindEditorToken(sheet_state_.token_id_);
    if (edited == nullptr) {
      return;
    }
    if (sheet_state_.field_ == SheetField::kEquipWeapon) {
      if (sheet_state_.weapon_row_ >= weapons_.size()) {
        return;
      }
      ApplyWeaponTemplate(*edited, weapons_[sheet_state_.weapon_row_]);
      return;
    }
    if (sheet_state_.armor_row_ >= armors_.size()) {
      return;
    }
    ApplyArmorTemplate(*edited, armors_[sheet_state_.armor_row_]);
    return;
  }
  if (sheet_state_.field_ == SheetField::kEquipWeapon) {
    if (sheet_state_.weapon_row_ >= weapons_.size()) {
      return;
    }
    SendCommand(EquipWeapon{.id = token->id,
                            .item_id = weapons_[sheet_state_.weapon_row_].id});
    return;
  }
  if (sheet_state_.armor_row_ >= armors_.size()) {
    return;
  }
  const ArmorTemplate& armor = armors_[sheet_state_.armor_row_];
  // Повторный Enter на надетом доспехе снимает его: возвращается ручной КД.
  if (HasArmorEquipped(*token, armor)) {
    SendCommand(SetArmor{.id = token->id,
                         .item_id = std::string{},
                         .shield = armor.profile.shield});
    return;
  }
  SendCommand(SetArmor{
      .id = token->id, .item_id = armor.id, .shield = armor.profile.shield});
}

}  // namespace dnd
