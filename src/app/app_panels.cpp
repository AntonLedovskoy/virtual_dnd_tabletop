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
#include "core/conditions_draft.h"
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
#include "core/skills.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "net/tcp_socket.h"
#include "render/grid_renderer.h"
#include "render/menu_renderer.h"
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

auto App::FindSelectedToken() const -> const Token* {
  if (selected_id_ == 0) {
    return nullptr;
  }
  for (const Token& token : view_.Tokens()) {
    if (token.id == selected_id_) {
      return &token;
    }
  }
  return nullptr;
}

auto App::PlayerHasCharacter() const -> bool {
  return std::ranges::any_of(
      view_.Tokens(), [this](const Token& token) -> bool {
        return token.kind == TokenKind::kPlayer &&
               SamePlayerName(token.owner, options_.player_name);
      });
}

auto App::ClaimSelectedToken() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (options_.mode == AppMode::kHost) {
    // DM ведёт персонажей без игрока: C берёт свободного, повторный C
    // отпускает. Занятого игроком персонажа отдаёт только /owner.
    if (token->kind != TokenKind::kPlayer) {
      view_.AddLocalLine(std::string(strings::kDmControlsMonsters));
      return;
    }
    if (IsDmOwnedCharacter(*token)) {
      SendCommand(ReleaseToken{.id = token->id});
      return;
    }
    if (!token->owner.empty()) {
      view_.AddLocalLine(std::string(strings::kOwnerPlayerOnly));
      return;
    }
    SendCommand(SetTokenOwner{.id = token->id, .owner = std::string(kDmOwner)});
    return;
  }
  if (token->kind != TokenKind::kPlayer) {
    view_.AddLocalLine("Забрать можно только персонажа");
    return;
  }
  if (!token->owner.empty() &&
      !SamePlayerName(token->owner, options_.player_name)) {
    view_.AddLocalLine("Этот персонаж уже занят другим игроком");
    return;
  }
  if (!SamePlayerName(token->owner, options_.player_name) &&
      PlayerHasCharacter()) {
    view_.AddLocalLine("У вас уже есть персонаж");
    return;
  }
  // Выбор даётся один раз: после /owner прежний игрок сам не забирает.
  if (!SamePlayerName(token->owner, options_.player_name) && claimed_once_) {
    view_.AddLocalLine(std::string(strings::kClaimOnce));
    return;
  }
  SendCommand(ClaimToken{.id = token->id});
}

auto App::ReleaseSelectedToken() -> void {
  // Освобождать персонажа может только DM: у игрока от этого пропадал обзор.
  if (!IsDm()) {
    view_.AddLocalLine(std::string(strings::kReleaseDmOnly));
    return;
  }
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  // Монстры и NPC всегда принадлежат DM: отвязать их от ведущего нельзя.
  if (token->kind != TokenKind::kPlayer) {
    view_.AddLocalLine(std::string(strings::kMonsterOwnerDm));
    return;
  }
  SendCommand(ReleaseToken{.id = token->id});
}

auto App::CanEditToken(const Token& token) const -> bool {
  if (options_.mode == AppMode::kHost) {
    return true;
  }
  if (token.kind == TokenKind::kPlayer &&
      !SamePlayerName(token.owner, options_.player_name)) {
    return false;
  }
  return token.owner.empty() ||
         SamePlayerName(token.owner, options_.player_name);
}

auto App::CanOpenSheet(const Token& token) const -> bool {
  return token.kind == TokenKind::kPlayer || CanEditToken(token);
}

auto App::IsDm() const -> bool {
  return options_.mode == AppMode::kHost || client_is_dm_;
}

auto App::OpenBestiary() -> void {
  if (!in_editor_ && options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kBestiaryDmOnly));
    return;
  }
  bestiary_active_ = true;
  bestiary_first_row_ = 0;
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  conditions_read_only_ = false;
  actions_active_ = false;
  combat_active_ = false;
}

auto App::ScrollBestiary(int delta) -> void {
  bestiary_first_row_ = ScrollWindow(bestiary_first_row_, delta,
                                     bestiary_.size(), kBestiaryVisibleRows);
}

auto App::HandleBestiaryKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.key == SDLK_ESCAPE || key.key == SDLK_B) {
    bestiary_active_ = false;
    return;
  }
  const auto page = static_cast<int>(kBestiaryVisibleRows);
  switch (key.key) {
    case SDLK_UP:
      ScrollBestiary(-1);
      return;
    case SDLK_DOWN:
      ScrollBestiary(1);
      return;
    case SDLK_PAGEUP:
      ScrollBestiary(-page);
      return;
    case SDLK_PAGEDOWN:
      ScrollBestiary(page);
      return;
    default:
      break;
  }
  if (key.key >= SDLK_1 && key.key <= SDLK_9) {
    const bool group = (key.mod & SDL_KMOD_SHIFT) != 0;
    // Цифра — строка окна: после прокрутки единица ставит верхнюю видимую
    // запись, а не первую в файле.
    const auto offset = static_cast<int>(key.key - SDLK_1);
    SpawnBestiary(static_cast<int>(bestiary_first_row_) + offset, group);
  }
}

auto App::ScrollSpellbook(int delta) -> void {
  const std::size_t total = SpellbookEntries().size();
  spellbook_first_row_ =
      ScrollWindow(spellbook_first_row_, delta, total, kSpellbookVisibleRows);
  spellbook_selected_ = ClampRowToWindow(
      spellbook_selected_, spellbook_first_row_, total, kSpellbookVisibleRows);
}

auto App::SpellbookEntries() const -> std::vector<SpellProfile> {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    return {};
  }
  return token->spells;
}

auto App::OpenSpellbook() -> void {
  if (options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kBestiaryDmOnly));
    return;
  }
  if (FindSelectedToken() == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  spellbook_active_ = true;
  spellbook_selected_ = 0;
  spellbook_first_row_ = 0;
  spellbook_slot_level_ = 0;
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  conditions_read_only_ = false;
  actions_active_ = false;
  combat_active_ = false;
}

auto App::HandleSpellbookKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.key == SDLK_ESCAPE || key.key == SDLK_U) {
    spellbook_active_ = false;
    return;
  }
  const std::vector<SpellProfile> spells = SpellbookEntries();
  const auto total = static_cast<int>(spells.size());
  constexpr int page = kSpellbookVisibleRows;
  switch (key.key) {
    case SDLK_UP:
      if (spellbook_selected_ > 0) {
        --spellbook_selected_;
      }
      spellbook_first_row_ =
          FollowRow(spellbook_selected_, spellbook_first_row_, spells.size(),
                    kSpellbookVisibleRows);
      return;
    case SDLK_DOWN:
      if (total > 0 &&
          spellbook_selected_ < static_cast<std::size_t>(total) - 1) {
        ++spellbook_selected_;
      }
      spellbook_first_row_ =
          FollowRow(spellbook_selected_, spellbook_first_row_, spells.size(),
                    kSpellbookVisibleRows);
      return;
    case SDLK_PAGEUP:
      ScrollSpellbook(-page);
      return;
    case SDLK_PAGEDOWN:
      ScrollSpellbook(page);
      return;
    default:
      break;
  }
  if (key.key >= SDLK_0 && key.key <= SDLK_9) {
    spellbook_slot_level_ = static_cast<int>(key.key - SDLK_0);
    return;
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    const Token* token = FindSelectedToken();
    if (token == nullptr || total == 0) {
      view_.AddLocalLine(std::string(strings::kSelectToken));
      return;
    }
    const SpellProfile& spell =
        spells[static_cast<std::size_t>(spellbook_selected_)];
    const int slot_level = spell.cantrip ? 0 : spellbook_slot_level_;
    const bool self_only = spell.self_only;
    SendCommand(CastSpell{.token = token->id,
                          .spell_index = static_cast<int>(spellbook_selected_),
                          .slot_level = slot_level,
                          .spell_id = std::string{},
                          .target = self_only ? token->id : TokenId{0},
                          .cell = CellFromPixel(mouse_x_, mouse_y_)});
  }
}

auto App::SpawnBestiary(int index, bool group) -> void {
  if (in_editor_) {
    SpawnEditorBestiary(index, group);
    return;
  }
  if (index < 0 || std::cmp_greater_equal(index, bestiary_.size())) {
    return;
  }
  const Cell origin = CellFromPixel(mouse_x_, mouse_y_);
  if (!view_.Map().Contains(origin) || view_.Map().IsBlocked(origin)) {
    view_.AddLocalLine("Нельзя поставить монстра в эту клетку");
    return;
  }
  const MonsterTemplate& monster = bestiary_[static_cast<std::size_t>(index)];
  const int count = group ? MonsterGroupSize(rng_) : 1;
  const std::vector<Cell> cells =
      MonsterGroupCells(view_.Map(), origin, count, view_.Tokens());
  if (cells.empty()) {
    view_.AddLocalLine("Нельзя поставить монстра в эту клетку");
    return;
  }
  const bool numbered = cells.size() > 1;
  for (std::size_t i = 0; i < cells.size(); ++i) {
    Token token = TokenFromTemplate(monster, 0, cells[i]);
    if (numbered) {
      token.name += " " + std::to_string(i + 1);
    }
    SendCommand(AddToken{
        .name = std::move(token.name),
        .cell = token.cell,
        .owner = token.owner,
        .kind = token.kind,
        .max_hp = token.max_hp,
        .hit_die = token.hit_die,
        .con_modifier = token.con_modifier,
        .hit_dice_count = token.hit_dice_count,
        .auto_hp = token.auto_hp,
        .ac = token.ac,
        .speed = token.speed,
        .notes = std::move(token.notes),
        .attack_bonus = token.attack_bonus,
        .save_bonus = token.save_bonus,
        .damage = std::move(token.damage),
        .attack_range = token.attack_range,
        .resist = token.resist,
        .vulnerable = token.vulnerable,
        .immune = token.immune,
    });
  }
  bestiary_active_ = false;
}

auto App::OpenConditions() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  conditions_active_ = true;
  conditions_read_only_ = !IsDm();
  conditions_token_id_ = token->id;
  conditions_draft_ = token->conditions;
  conditions_selected_ = 0;
  conditions_dc_edit_ = false;
  conditions_dc_field_.edit.SetText(std::string_view{});
  conditions_dc_field_.ClearComposition();
  conditions_dc_field_.Blur();
  conditions_custom_edit_ = false;
  conditions_custom_field_.edit.SetText(std::string_view{});
  conditions_custom_field_.ClearComposition();
  conditions_custom_field_.Blur();
  conditions_custom_ignore_text_ = false;
  const auto& standard = DefaultConditions();
  for (std::size_t i = 0; i < standard.size(); ++i) {
    if (std::ranges::any_of(conditions_draft_,
                            [&standard, i](const Condition& item) -> bool {
                              return item.name == standard[i];
                            })) {
      conditions_selected_ = i;
      break;
    }
  }
  conditions_first_row_ = FollowRow(conditions_selected_, 0, standard.size(),
                                    kConditionsVisibleRows);
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  bestiary_active_ = false;
  actions_active_ = false;
}

auto App::CloseConditions() -> void {
  conditions_active_ = false;
  conditions_read_only_ = false;
  conditions_dc_edit_ = false;
  conditions_dc_field_.edit.SetText(std::string_view{});
  conditions_dc_field_.ClearComposition();
  conditions_dc_field_.Blur();
  conditions_custom_edit_ = false;
  conditions_custom_field_.edit.SetText(std::string_view{});
  conditions_custom_field_.ClearComposition();
  conditions_custom_field_.Blur();
  conditions_custom_ignore_text_ = false;
  conditions_token_id_ = 0;
  conditions_draft_.clear();
  conditions_first_row_ = 0;
}

auto App::OpenActions() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (!CanEditToken(*token)) {
    view_.AddLocalLine(std::string(strings::kActionsNoAccess));
    return;
  }
  actions_active_ = true;
  actions_token_id_ = token->id;
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  bestiary_active_ = false;
}

auto App::CloseActions() -> void {
  actions_active_ = false;
  actions_token_id_ = 0;
}

auto App::HandleActionsKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.repeat) {
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    CloseActions();
    return;
  }
  if (key.key >= SDLK_1 &&
      key.key < SDLK_1 + static_cast<SDL_Keycode>(kTurnActionCount)) {
    const auto index = static_cast<std::uint8_t>(key.key - SDLK_1);
    const auto kind = static_cast<TurnActionKind>(index);
    UseTurnAction action{.id = actions_token_id_, .kind = kind};
    if (kind == TurnActionKind::kHelp) {
      // Цель «Помощи» — союзник под курсором, как у атаки.
      action.target = TokenAt(CellFromPixel(mouse_x_, mouse_y_));
      if (action.target == 0 || action.target == actions_token_id_) {
        view_.AddLocalLine("Наведите курсор на союзника в соседней клетке");
        return;
      }
    }
    if (kind == TurnActionKind::kSearch || kind == TurnActionKind::kStudy) {
      action.dc = static_cast<int>(kDefaultSkillDc);
    }
    SendCommand(action);
    CloseActions();
  }
}

auto App::OpenCombat() -> void {
  if (options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kCombatDmOnly));
    return;
  }
  if (!view_.EncounterState().active) {
    view_.AddLocalLine(std::string(strings::kCombatNoEncounter));
    return;
  }
  if (view_.Tokens().empty()) {
    return;
  }
  combat_active_ = true;
  // Курсор панели сразу на текущем ходу: DM чаще правит его состав.
  combat_selected_ = 0;
  const Encounter& encounter = view_.EncounterState();
  const TokenId active = encounter.turn_index < encounter.order.size()
                             ? encounter.order[encounter.turn_index]
                             : 0;
  const std::vector<Token>& tokens = view_.Tokens();
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i].id == active) {
      combat_selected_ = i;
      break;
    }
  }
  combat_first_row_ =
      FollowRow(combat_selected_, 0, tokens.size(), kVisibleCombatRows);
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  actions_active_ = false;
  bestiary_active_ = false;
}

auto App::CloseCombat() -> void {
  combat_active_ = false;
  combat_selected_ = 0;
  combat_first_row_ = 0;
}

auto App::ToggleCombatParticipant() -> void {
  const std::vector<Token>& tokens = view_.Tokens();
  if (!combat_active_ || combat_selected_ >= tokens.size()) {
    return;
  }
  const Token& token = tokens[combat_selected_];
  const Encounter& encounter = view_.EncounterState();
  const bool joined =
      std::ranges::find(encounter.order, token.id) != encounter.order.end();
  SendCommand(SetEncounterComposition{.id = token.id, .joined = !joined});
}

auto App::HandleCombatKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (key.repeat && key.key != SDLK_UP && key.key != SDLK_DOWN) {
    return;
  }
  if (key.key == SDLK_ESCAPE || key.key == SDLK_T) {
    CloseCombat();
    return;
  }
  const std::size_t count = view_.Tokens().size();
  if (count == 0) {
    CloseCombat();
    return;
  }
  if (key.key == SDLK_UP) {
    combat_selected_ = (combat_selected_ + count - 1) % count;
    combat_first_row_ = FollowRow(combat_selected_, combat_first_row_, count,
                                  kVisibleCombatRows);
    return;
  }
  if (key.key == SDLK_DOWN) {
    combat_selected_ = (combat_selected_ + 1) % count;
    combat_first_row_ = FollowRow(combat_selected_, combat_first_row_, count,
                                  kVisibleCombatRows);
    return;
  }
  if (key.key == SDLK_SPACE || key.key == SDLK_RETURN ||
      key.key == SDLK_KP_ENTER) {
    ToggleCombatParticipant();
  }
}

auto App::ToggleCondition(int index, bool until_removed) -> void {
  if (conditions_read_only_) {
    return;
  }
  const auto& standard = DefaultConditions();
  if (std::cmp_greater_equal(index, standard.size())) {
    return;
  }
  conditions_selected_ = static_cast<std::size_t>(index);
  conditions_first_row_ = FollowRow(conditions_selected_, conditions_first_row_,
                                    standard.size(), kConditionsVisibleRows);
  const DraftToggle result = ToggleDraftCondition(
      conditions_draft_, static_cast<std::size_t>(index), until_removed);
  if (result == DraftToggle::kExhaustionMax) {
    view_.AddLocalLine(std::string(strings::kConditionExhaustionMax));
    return;
  }
  if (result == DraftToggle::kInvalid) {
    return;
  }
  SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                .conditions = conditions_draft_});
}

auto App::SetConditionSourceFromCursor() -> void {
  if (conditions_read_only_) {
    return;
  }
  const auto& standard = DefaultConditions();
  if (std::cmp_greater_equal(conditions_selected_, standard.size())) {
    return;
  }
  const std::string& name = standard[conditions_selected_];
  const TokenId source = TokenAt(CellFromPixel(mouse_x_, mouse_y_));
  if (!SetDraftConditionSource(conditions_draft_, name,
                               source == conditions_token_id_ ? 0 : source)) {
    view_.AddLocalLine(std::string(strings::kConditionDcNeedActive));
    return;
  }
  if (source == 0 || source == conditions_token_id_) {
    view_.AddLocalLine(std::string(strings::kConditionSourceCleared));
  } else {
    for (const Token& token : view_.Tokens()) {
      if (token.id == source) {
        view_.AddLocalLine(std::string(strings::kConditionSourcePrompt) +
                           token.name);
        break;
      }
    }
  }
  SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                .conditions = conditions_draft_});
}

auto App::RemoveExhaustionLevelFromDraft() -> void {
  if (conditions_read_only_) {
    return;
  }
  if (!RemoveDraftExhaustion(conditions_draft_)) {
    return;
  }
  SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                .conditions = conditions_draft_});
}

auto App::ApplyConditionCustom(bool until_removed) -> void {
  const std::string name =
      NormalizeConditionName(conditions_custom_field_.edit.Text());
  conditions_custom_edit_ = false;
  conditions_custom_field_.edit.SetText(std::string_view{});
  conditions_custom_field_.Blur();
  if (name.empty() || conditions_read_only_) {
    return;
  }
  AddDraftCondition(conditions_draft_, name, until_removed);
  SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                .conditions = conditions_draft_});
}

auto App::HandleConditionsKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (conditions_dc_edit_ || conditions_custom_edit_) {
    TextFieldState& field =
        conditions_dc_edit_ ? conditions_dc_field_ : conditions_custom_field_;
    if (key.key == SDLK_ESCAPE) {
      conditions_dc_edit_ = false;
      conditions_dc_field_.edit.SetText(std::string_view{});
      conditions_dc_field_.ClearComposition();
      conditions_dc_field_.Blur();
      conditions_custom_edit_ = false;
      conditions_custom_field_.edit.SetText(std::string_view{});
      conditions_custom_field_.ClearComposition();
      conditions_custom_field_.Blur();
      return;
    }
    if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
      if (conditions_dc_edit_) {
        ApplyConditionDc();
      } else {
        ApplyConditionCustom((key.mod & SDL_KMOD_SHIFT) != 0);
      }
      return;
    }
    // Каретка, Ctrl+Backspace по словам и Ctrl+Z — общий путь поля.
    (void)HandleFieldKey(field, key);
    return;
  }
  if (key.key == SDLK_ESCAPE || key.key == SDLK_K) {
    CloseConditions();
    return;
  }
  if (conditions_read_only_) {
    return;
  }
  if (key.key == SDLK_S) {
    SetConditionSourceFromCursor();
    return;
  }
  const std::size_t count = DefaultConditions().size();
  if (key.key == SDLK_UP && count > 0) {
    conditions_selected_ = (conditions_selected_ + count - 1) % count;
    conditions_first_row_ =
        FollowRow(conditions_selected_, conditions_first_row_, count,
                  kConditionsVisibleRows);
    return;
  }
  if (key.key == SDLK_DOWN && count > 0) {
    conditions_selected_ = (conditions_selected_ + 1) % count;
    conditions_first_row_ =
        FollowRow(conditions_selected_, conditions_first_row_, count,
                  kConditionsVisibleRows);
    return;
  }
  if (key.key == SDLK_SPACE || key.key == SDLK_RETURN ||
      key.key == SDLK_KP_ENTER) {
    ToggleCondition(static_cast<int>(conditions_selected_),
                    (key.mod & SDL_KMOD_SHIFT) != 0);
    return;
  }
  if (key.key == SDLK_T) {
    conditions_custom_edit_ = true;
    conditions_custom_field_.edit.SetText(std::string_view{});
    conditions_custom_field_.ClearComposition();
    conditions_custom_field_.Focus(NowSeconds());
    conditions_custom_ignore_text_ = true;
    return;
  }
  if (key.key == SDLK_MINUS || key.key == SDLK_KP_MINUS) {
    RemoveExhaustionLevelFromDraft();
    return;
  }
  if (key.key == SDLK_C) {
    const auto& standard = DefaultConditions();
    if (std::cmp_greater_equal(conditions_selected_, standard.size())) {
      return;
    }
    const std::string& name = standard[conditions_selected_];
    const auto it = std::ranges::find_if(
        conditions_draft_,
        [&name](const Condition& item) -> bool { return item.name == name; });
    if (it == conditions_draft_.end()) {
      view_.AddLocalLine(std::string(strings::kConditionDcNeedActive));
      return;
    }
    conditions_dc_edit_ = true;
    conditions_dc_field_.edit.SetText(
        it->save_dc > 0 ? std::to_string(it->save_dc) : std::string{});
    conditions_dc_field_.ClearComposition();
    conditions_dc_field_.Focus(NowSeconds());
    return;
  }
  if (key.key == SDLK_0) {
    conditions_draft_.clear();
    conditions_dc_edit_ = false;
    conditions_dc_field_.edit.SetText(std::string_view{});
    conditions_dc_field_.Blur();
    SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                  .conditions = conditions_draft_});
    return;
  }
  if (key.key >= SDLK_1 && key.key <= SDLK_9) {
    ToggleCondition(static_cast<int>(key.key - SDLK_1),
                    (key.mod & SDL_KMOD_SHIFT) != 0);
  }
}

auto App::HandleConditionsTextInput(const char* text) -> void {
  if (text == nullptr || conditions_read_only_) {
    return;
  }
  if (conditions_dc_edit_) {
    // Валидатор поля проверяет кандидата целиком: вставка в середину не даёт
    // «-» или числа больше kMaxSaveDc.
    conditions_dc_field_.edit.Insert(text);
    return;
  }
  if (conditions_custom_edit_) {
    if (conditions_custom_ignore_text_) {
      conditions_custom_ignore_text_ = false;
      return;
    }
    conditions_custom_field_.edit.Insert(text);
  }
}

auto App::ApplyConditionDc() -> void {
  const auto& standard = DefaultConditions();
  if (!std::cmp_greater_equal(conditions_selected_, standard.size())) {
    const std::string& name = standard[conditions_selected_];
    if (!SetDraftConditionDc(conditions_draft_, name,
                             conditions_dc_field_.edit.Text())) {
      view_.AddLocalLine(std::string(strings::kConditionDcNeedActive));
    } else {
      SendCommand(UpdateTokenCombat{.id = conditions_token_id_,
                                    .conditions = conditions_draft_});
    }
  }
  conditions_dc_edit_ = false;
  conditions_dc_field_.edit.SetText(std::string_view{});
  conditions_dc_field_.Blur();
}

auto App::SendAoe(const AoeTemplate& aoe) -> void {
  SendCommand(SetAoe{.aoe = aoe});
}

auto App::UpdateAoeFromCursor() -> void {
  if (!aoe_mode_) {
    return;
  }
  const Cell cell = CellFromPixel(mouse_x_, mouse_y_);
  if (!view_.Map().Contains(cell)) {
    return;
  }
  AoeTemplate aoe = view_.Aoe();
  if (aoe.shape == AoeShape::kNone) {
    aoe.shape = AoeShape::kCircle;
  }
  if (aoe.origin == cell) {
    return;
  }
  aoe.origin = cell;
  SendAoe(aoe);
}

auto App::ToggleAoeMode() -> void {
  if (options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kAoeDmOnly));
    return;
  }
  if (aoe_mode_) {
    aoe_mode_ = false;
    return;
  }
  AoeTemplate aoe = view_.Aoe();
  if (aoe.shape == AoeShape::kNone) {
    aoe = AoeTemplate{.shape = AoeShape::kCircle,
                      .origin = CellFromPixel(mouse_x_, mouse_y_),
                      .direction = 0,
                      .radius = 2,
                      .width = 1};
    if (!view_.Map().Contains(aoe.origin)) {
      aoe.origin = Cell{.x = 0, .y = 0};
    }
    SendAoe(aoe);
  }
  aoe_mode_ = true;
}

auto App::ClearAoe() -> void {
  aoe_mode_ = false;
  if (options_.mode != AppMode::kHost) {
    return;
  }
  AoeTemplate aoe = view_.Aoe();
  if (aoe.shape == AoeShape::kNone) {
    return;
  }
  aoe.shape = AoeShape::kNone;
  SendAoe(aoe);
}

auto App::HandleAoeKeyDown(const SDL_KeyboardEvent& key) -> bool {
  if (!aoe_mode_ || options_.mode != AppMode::kHost) {
    return false;
  }
  const AoeTemplate current = view_.Aoe();
  if (current.shape == AoeShape::kNone) {
    return false;
  }
  auto with_shape = [this, &current](AoeShape shape) -> bool {
    AoeTemplate aoe = current;
    aoe.shape = shape;
    SendAoe(aoe);
    return true;
  };
  switch (key.key) {
    case SDLK_LEFT:
      SendAoe(RotateAoe(current, -1));
      return true;
    case SDLK_RIGHT:
      SendAoe(RotateAoe(current, 1));
      return true;
    case SDLK_UP:
      SendAoe(ResizeAoe(current, 1));
      return true;
    case SDLK_DOWN:
      SendAoe(ResizeAoe(current, -1));
      return true;
    case SDLK_COMMA:
      SendAoe(WidenAoe(current, -1));
      return true;
    case SDLK_PERIOD:
      SendAoe(WidenAoe(current, 1));
      return true;
    case SDLK_1:
      return with_shape(AoeShape::kCircle);
    case SDLK_2:
      return with_shape(AoeShape::kCone);
    case SDLK_3:
      return with_shape(AoeShape::kLine);
    default:
      return false;
  }
}

auto App::CycleSelectedColor() -> void {
  const Token* token = FindSelectedToken();
  if (token == nullptr) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (!IsDm()) {
    view_.AddLocalLine(std::string(strings::kColorDmOnly));
    return;
  }
  SendCommand(SetTokenColor{.id = token->id, .color = NextTokenColor(*token)});
}

auto App::AdjustSelectedHp(int delta) -> void {
  if (selected_id_ == 0) {
    return;
  }
  for (const Token& token : view_.Tokens()) {
    if (token.id != selected_id_) {
      continue;
    }
    const int hp = std::clamp(token.hp + delta, 0, token.max_hp);
    SendCommand(SetTokenHp{.id = token.id, .hp = hp});
    return;
  }
}

auto App::AdjustSelectedInitiative(int delta) -> void {
  if (selected_id_ == 0) {
    return;
  }
  for (const Token& token : view_.Tokens()) {
    if (token.id != selected_id_) {
      continue;
    }
    SendCommand(
        SetInitiative{.id = token.id, .value = token.initiative + delta});
    return;
  }
}

auto App::ApplyOutcome(PeerId from, const CommandOutcome& outcome) -> void {
  if (!outcome.accepted) {
    if (from != 0) {
      net_server_.Reject(from, outcome.reject_reason);
      SDL_Log("rejected command from peer %u: %s", static_cast<unsigned>(from),
              outcome.reject_reason.c_str());
    }
    view_.AddLocalLine(std::string(strings::kRejected) + outcome.reject_reason);
    return;
  }
  // Чат и броски приходят как LogLineAdded: мир они не меняют, автосейв не
  // нужен. Всё остальное — движение, бой, листы — меняет сцену.
  const bool world_changed =
      std::ranges::any_of(outcome.events, [](const Event& event) -> bool {
        return !std::holds_alternative<LogLineAdded>(event);
      });
  if (world_changed) {
    MarkPartyDirty();
  }
  const std::vector<PeerInfo> peers = net_server_.Peers();
  for (const Event& event : outcome.events) {
    // Вид DM уже полный: ему нужны только перемещения токенов и строки лога.
    // Игрокам уходит только то, что попадает в их собственный туман.
    if (!std::holds_alternative<ViewUpdated>(event)) {
      transport_.PostEvent(event);
    }
    for (const PeerInfo& peer : peers) {
      if (server_.EventVisibleTo(event, peer.name)) {
        net_server_.SendEvent(peer.id, event);
      }
    }
  }
  // После изменения мира каждому игроку уходит только его дельта: токены,
  // вошедшие в туман или ушедшие из него, и изменённые клетки тумана.
  // Полный снимок остаётся для входа и смены сцены.
  if (world_changed) {
    for (const PeerInfo& peer : peers) {
      for (const Event& event : server_.TakeViewDelta(peer.name)) {
        net_server_.SendEvent(peer.id, event);
      }
    }
  }
}

auto App::OpenLogHistory() -> void {
  // Сначала сбрасываем буфер: в файле должны быть строки этого кадра.
  FlushSessionLog();
  history_lines_ = LoadSessionLog(SessionLogPath().string(), kMaxHistoryLines);
  history_query_field_.edit.SetText(std::string_view{});
  history_query_field_.ClearComposition();
  history_query_field_.Focus(NowSeconds());
  history_matches_ =
      SearchSessionLog(history_lines_, history_query_field_.edit.Text());
  history_scroll_.SetVisibleLines(
      LogHistoryVisibleRows(renderer_, text_.get()));
  history_scroll_.ToNewest();
  history_active_ = true;
  help_active_ = false;
  chat_.Close();
  chat_history_.Reset();
}

auto App::CloseLogHistory() -> void {
  history_active_ = false;
  history_query_field_.edit.SetText(std::string_view{});
  history_query_field_.ClearComposition();
  history_query_field_.Blur();
  history_matches_.clear();
  history_lines_.clear();
}

auto App::RequestDeleteSelectedToken() -> void {
  if (selected_id_ == 0) {
    view_.AddLocalLine(std::string(strings::kSelectToken));
    return;
  }
  if (delete_token_.Request(static_cast<std::size_t>(selected_id_),
                            std::chrono::steady_clock::now())) {
    SendCommand(RemoveToken{.id = selected_id_});
    return;
  }
  view_.AddLocalLine(std::string(strings::kDeleteConfirm));
}

}  // namespace dnd
