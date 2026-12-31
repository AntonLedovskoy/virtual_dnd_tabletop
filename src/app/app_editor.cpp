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

auto App::AddEditorToken(Cell cell, TokenKind kind) -> void {
  if (!scene_.map.Contains(cell) || scene_.map.IsBlocked(cell)) {
    editor_state_.status_.Set("Нельзя поставить токен в эту клетку");
    return;
  }
  for (const Token& token : scene_.tokens) {
    if (token.cell == cell) {
      editor_state_.status_.Set("Клетка уже занята токеном");
      return;
    }
  }
  const bool player = kind == TokenKind::kPlayer;
  Token token{
      .id = scene_.next_token_id++,
      .name = player ? "Персонаж" : "Монстр",
      .owner = player ? std::string() : std::string(kDmOwner),
      .hp = 10,
      .max_hp = 10,
      .auto_hp = true,
      .hit_dice_count = player ? 0 : 2,
      .kind = kind,
      .cell = cell,
  };
  RecomputeAutoHp(token);
  scene_.tokens.push_back(std::move(token));
}

auto App::SpawnEditorBestiary(int index, bool group) -> void {
  if (index < 0 || std::cmp_greater_equal(index, bestiary_.size())) {
    return;
  }
  const Cell origin = CellFromPixel(mouse_x_, mouse_y_);
  if (!scene_.map.Contains(origin) || scene_.map.IsBlocked(origin)) {
    editor_state_.status_.Set("Нельзя поставить монстра в эту клетку");
    return;
  }
  const MonsterTemplate& monster = bestiary_[static_cast<std::size_t>(index)];
  const int count = group ? MonsterGroupSize(rng_) : 1;
  const std::vector<Cell> cells =
      MonsterGroupCells(scene_.map, origin, count, scene_.tokens);
  if (cells.empty()) {
    editor_state_.status_.Set("Нельзя поставить монстра в эту клетку");
    return;
  }
  const bool numbered = cells.size() > 1;
  for (std::size_t i = 0; i < cells.size(); ++i) {
    Token token = TokenFromTemplate(monster, scene_.next_token_id++, cells[i]);
    if (numbered) {
      token.name += " " + std::to_string(i + 1);
    }
    scene_.tokens.push_back(std::move(token));
  }
  scene_.encounter = Encounter{};
  editor_state_.status_.Set("Добавлен монстр: " + monster.name);
  bestiary_active_ = false;
}

auto App::ApplyEditorBrush(Cell cell) -> void {
  if (!scene_.map.Contains(cell)) {
    return;
  }
  // Кисть не рисует поверх токена: его убирают ПКМ с подтверждением.
  if (EditorTokenAt(cell) != nullptr) {
    return;
  }
  switch (editor_state_.brush_) {
    case EditorBrush::kWall:
      scene_.map.SetTerrain(cell, Terrain::kWall);
      break;
    case EditorBrush::kFloor:
      scene_.map.SetTerrain(cell, Terrain::kFloor);
      break;
    case EditorBrush::kTree:
      scene_.map.SetTerrain(cell, Terrain::kTree);
      break;
    case EditorBrush::kWater:
      scene_.map.SetTerrain(cell, Terrain::kWater);
      break;
    case EditorBrush::kPit:
      scene_.map.SetTerrain(cell, Terrain::kPit);
      break;
    case EditorBrush::kLava:
      scene_.map.SetTerrain(cell, Terrain::kLava);
      break;
    case EditorBrush::kRoad: {
      if (scene_.map.TerrainAt(cell) == Terrain::kPit ||
          scene_.map.TerrainAt(cell) == Terrain::kWall) {
        scene_.map.SetTerrain(cell, Terrain::kFloor);
      }
      CellProps props = scene_.map.PropsAt(cell);
      props.flags |= kCellRoad;
      scene_.map.SetProps(cell, props);
      break;
    }
    case EditorBrush::kSwamp:
      scene_.map.SetTerrain(cell, Terrain::kSwamp);
      break;
    case EditorBrush::kBrush:
      scene_.map.SetTerrain(cell, Terrain::kBrush);
      break;
    case EditorBrush::kSnow:
      scene_.map.SetTerrain(cell, Terrain::kSnow);
      break;
    case EditorBrush::kMud:
      scene_.map.SetTerrain(cell, Terrain::kMud);
      break;
    case EditorBrush::kLight: {
      // Одна кисть на цикл: клетка делает шаг как сцена → яркий → тусклый →
      // тёмный → как сцена; штрих проходит по каждой клетке один раз.
      CellProps props = scene_.map.PropsAt(cell);
      const auto bright = static_cast<std::uint8_t>(LightLevel::kBright);
      const auto dim = static_cast<std::uint8_t>(LightLevel::kDim);
      const auto dark = static_cast<std::uint8_t>(LightLevel::kDark);
      if (props.light == kAmbientLight) {
        props.light = bright;
      } else if (props.light == bright) {
        props.light = dim;
      } else if (props.light == dim) {
        props.light = dark;
      } else {
        props.light = kAmbientLight;
      }
      scene_.map.SetProps(cell, props);
      break;
    }
    case EditorBrush::kObscurement: {
      CellProps props = scene_.map.PropsAt(cell);
      props.obscurement = static_cast<Obscurement>(
          (static_cast<int>(props.obscurement) + 1) % 3);
      scene_.map.SetProps(cell, props);
      break;
    }
    case EditorBrush::kLightClear: {
      CellProps props = scene_.map.PropsAt(cell);
      props.light = kAmbientLight;
      props.obscurement = Obscurement::kNone;
      scene_.map.SetProps(cell, props);
      break;
    }
  }
  scene_.encounter = Encounter{};
}

auto App::BeginEditorStroke(EditorPaintMode mode, Cell cell) -> void {
  if (mode == EditorPaintMode::kNone) {
    return;
  }
  editor_state_.paint_mode_ = mode;
  editor_state_.stroke_.Begin(cell);
  PaintEditorCell(cell, mode);
}

auto App::ContinueEditorStroke(Cell cell) -> void {
  if (editor_state_.paint_mode_ == EditorPaintMode::kNone) {
    return;
  }
  for (const Cell& painted : editor_state_.stroke_.Move(cell)) {
    PaintEditorCell(painted, editor_state_.paint_mode_);
  }
}

auto App::EndEditorStroke() -> void {
  editor_state_.paint_mode_ = EditorPaintMode::kNone;
  editor_state_.stroke_.End();
}

auto App::PaintEditorCell(Cell cell, EditorPaintMode mode) -> void {
  if (mode == EditorPaintMode::kBrush) {
    ApplyEditorBrush(cell);
  } else if (mode == EditorPaintMode::kErase) {
    EraseEditorCell(cell);
  }
}

auto App::EraseEditorCell(Cell cell) -> void {
  if (!scene_.map.Contains(cell)) {
    return;
  }
  // Штрих ПКМ возвращает полу и не трогает токены: токен под клеткой
  // удаляется только отдельным подтверждённым кликом.
  if (EditorTokenAt(cell) != nullptr) {
    return;
  }
  if (editor_state_.brush_ == EditorBrush::kRoad) {
    // ПКМ со кистью дороги снимает только дорогу, рельеф остаётся.
    CellProps props = scene_.map.PropsAt(cell);
    props.flags &= static_cast<std::uint8_t>(~kCellRoad);
    scene_.map.SetProps(cell, props);
  } else if (editor_state_.brush_ == EditorBrush::kLight ||
             editor_state_.brush_ == EditorBrush::kObscurement ||
             editor_state_.brush_ == EditorBrush::kLightClear) {
    // Кисти света ПКМ возвращает клетке освещённость сцены.
    CellProps props = scene_.map.PropsAt(cell);
    props.light = kAmbientLight;
    props.obscurement = Obscurement::kNone;
    scene_.map.SetProps(cell, props);
  } else {
    scene_.map.SetTerrain(cell, Terrain::kFloor);
    // Пол возвращает и свойства клетки: иначе после болота остались бы
    // дорога, укрытие или урон.
    scene_.map.SetProps(cell, CellProps{});
  }
  scene_.encounter = Encounter{};
}

auto App::EditorTokenAt(Cell cell) const -> const Token* {
  for (const Token& token : scene_.tokens) {
    if (token.cell == cell) {
      return &token;
    }
  }
  return nullptr;
}

auto App::RequestDeleteEditorToken(TokenId id) -> void {
  if (editor_state_.delete_token_.Request(static_cast<std::size_t>(id),
                                          std::chrono::steady_clock::now())) {
    const auto before = scene_.tokens.size();
    std::erase_if(scene_.tokens,
                  [id](const Token& token) -> bool { return token.id == id; });
    if (scene_.tokens.size() != before) {
      if (selected_id_ == id) {
        selected_id_ = 0;
      }
      drag_target_.reset();
      scene_.encounter = Encounter{};
      editor_state_.status_.Set(std::string(strings::kEditorTokenDeleted));
    }
    return;
  }
  editor_state_.status_.Set(std::string(strings::kEditorTokenDeleteConfirm));
}

auto App::FindEditorToken(TokenId id) const -> const Token* {
  if (id == 0) {
    return nullptr;
  }
  for (const Token& token : scene_.tokens) {
    if (token.id == id) {
      return &token;
    }
  }
  return nullptr;
}

auto App::FindEditorToken(TokenId id) -> Token* {
  if (id == 0) {
    return nullptr;
  }
  for (Token& token : scene_.tokens) {
    if (token.id == id) {
      return &token;
    }
  }
  return nullptr;
}

auto App::MoveEditorToken(TokenId id, Cell cell) -> void {
  if (!MoveTokenToCell(scene_.tokens, scene_.map, id, cell)) {
    return;
  }
  scene_.encounter = Encounter{};
  editor_state_.status_.Clear();
}

auto App::BeginEditorTokenRename() -> void {
  if (FindEditorToken(selected_id_) == nullptr) {
    editor_state_.status_.Set(std::string(strings::kSelectToken));
    return;
  }
  editor_state_.token_edit_ = true;
  editor_state_.token_edit_id_ = selected_id_;
  editor_state_.token_edit_field_.edit.SetText(std::string_view{});
  editor_state_.token_edit_field_.ClearComposition();
  editor_state_.token_edit_field_.Focus(NowSeconds());
  editor_state_.token_edit_ignore_text_ = true;
  editor_state_.status_.Clear();
}

auto App::CancelEditorTokenRename() -> void {
  editor_state_.token_edit_ = false;
  editor_state_.token_edit_id_ = 0;
  editor_state_.token_edit_field_.edit.SetText(std::string_view{});
  editor_state_.token_edit_field_.ClearComposition();
  editor_state_.token_edit_field_.Blur();
  editor_state_.token_edit_ignore_text_ = false;
}

auto App::CommitEditorTokenRename() -> void {
  if (!editor_state_.token_edit_) {
    return;
  }
  Token* token = FindEditorToken(editor_state_.token_edit_id_);
  if (token == nullptr) {
    CancelEditorTokenRename();
    return;
  }
  std::string name = TrimTokenName(editor_state_.token_edit_field_.edit.Text());
  if (name.empty()) {
    editor_state_.status_.Set(std::string(strings::kEditorTokenNameEmpty));
    return;
  }
  TruncateUtf8(name, kMaxTokenNameLength);
  token->name = std::move(name);
  editor_state_.status_.Set(std::string(strings::kEditorTokenRenamed) +
                            token->name);
  CancelEditorTokenRename();
}

auto App::HandleEditorTokenTextInput(const char* text) -> void {
  if (!editor_state_.token_edit_ || text == nullptr) {
    return;
  }
  // Первый TEXT_INPUT — это сама клавиша R, её не вводим.
  if (editor_state_.token_edit_ignore_text_) {
    editor_state_.token_edit_ignore_text_ = false;
    return;
  }
  editor_state_.token_edit_field_.edit.Insert(text);
  editor_state_.status_.Clear();
}

auto App::HandleEditorTokenEditKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (!editor_state_.token_edit_) {
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    CancelEditorTokenRename();
  } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    CommitEditorTokenRename();
  } else if (HandleFieldKey(editor_state_.token_edit_field_, key)) {
    // Каретка, Ctrl+Backspace по словам и Ctrl+Z работают как в меню и чате.
    editor_state_.status_.Clear();
  }
}

auto App::CycleEditorTokenColor() -> void {
  Token* token = FindEditorToken(selected_id_);
  if (token == nullptr) {
    editor_state_.status_.Set(std::string(strings::kSelectToken));
    return;
  }
  token->color = NextTokenColor(*token);
  editor_state_.status_.Set(std::string(strings::kEditorTokenColorChanged));
}

}  // namespace dnd
