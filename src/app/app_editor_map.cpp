#include "app/app.h"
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

auto App::HandleEditorBackgroundTextInput(const char* text) -> void {
  if (!editor_state_.background_edit_ || text == nullptr) {
    return;
  }
  // Первый TEXT_INPUT — это сама клавиша M, её не вводим.
  if (editor_state_.background_ignore_text_) {
    editor_state_.background_ignore_text_ = false;
    return;
  }
  AppendUtf8(editor_state_.background_buffer_, text, kMaxImageNameLength);
}


auto App::HandleEditorBackgroundKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (!editor_state_.background_edit_) {
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    CancelEditorBackgroundEdit();
    editor_state_.status_.Clear();
  } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    CommitEditorBackgroundEdit();
  } else if (key.key == SDLK_BACKSPACE) {
    EraseLastCodePoint(editor_state_.background_buffer_);
  }
}


auto App::BeginEditorBackgroundEdit() -> void {
  editor_state_.background_edit_ = true;
  editor_state_.background_buffer_.clear();
  editor_state_.background_ignore_text_ = true;
  editor_state_.status_.Set(std::string(strings::kEditorBackgroundHint));
}


auto App::CancelEditorBackgroundEdit() -> void {
  editor_state_.background_edit_ = false;
  editor_state_.background_buffer_.clear();
  editor_state_.background_ignore_text_ = false;
}


auto App::CommitEditorBackgroundEdit() -> void {
  if (!editor_state_.background_edit_) {
    return;
  }
  const std::string text(TrimText(editor_state_.background_buffer_));
  MapBackground next = scene_.background;
  if (text.empty() || text == "off") {
    next = MapBackground{};
  } else {
    // Привычную команду «/map ...» принимаем и здесь, с префиксом или без.
    const ChatCommand command =
        ParseChatCommand(text.starts_with("/map") ? text : "/map " + text);
    if (!ApplyMapCommand(next, command)) {
      editor_state_.status_.Set(std::string(strings::kEditorBackgroundInvalid));
      return;
    }
  }
  scene_.background = std::move(next);
  editor_state_.status_.Set(scene_.background.image.empty()
                         ? std::string(strings::kEditorBackgroundCleared)
                         : std::string(strings::kEditorBackgroundSet) +
                               scene_.background.image + " (" +
                               std::to_string(scene_.background.opacity) +
                               "%, " + std::to_string(scene_.background.scale) +
                               "%)");
  CancelEditorBackgroundEdit();
}


auto App::HandleEditorKeyDown(const SDL_KeyboardEvent& key) -> void {
  switch (key.key) {
    case SDLK_ESCAPE:
      CancelEditorTokenRename();
      CancelEditorBackgroundEdit();
      editor_state_.drag_token_ = 0;
      in_editor_ = false;
      menu_.tab = MenuTab::kHost;
      menu_.status.clear();
      RefreshCampaignLibrary();
      // Кампания могла измениться в редакторе: партия сверяется заново.
      if (!LoadSelectedCampaign(LoadMode::kGame) && campaign_.scenes.empty()) {
        PrepareDefaultCampaign();
      }
      return;
    case SDLK_TAB:
      OpenEditorScenes();
      return;
    case SDLK_F2:
      editor_state_.panel_visible_ = !editor_state_.panel_visible_;
      return;
    case SDLK_F4: {
      // Освещённость всей сцены: яркий → тёмный → тусклый.
      const int next = (static_cast<int>(scene_.map.AmbientLight()) + 1) % 3;
      scene_.map.SetAmbientLight(static_cast<LightLevel>(next));
      const char* name = "тёмный";
      if (next == 2) {
        name = "яркий";
      } else if (next == 1) {
        name = "тусклый";
      }
      editor_state_.status_.Set(std::string(strings::kEditorAmbientLight) + name);
      return;
    }
    case SDLK_F5:
      SaveScene();
      return;
    case SDLK_F9:
      LoadScene();
      return;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      (void)StartHost();
      return;
    case SDLK_LEFTBRACKET:
      ResizeScene(scene_.map.Width() - 1, scene_.map.Height());
      return;
    case SDLK_RIGHTBRACKET:
      ResizeScene(scene_.map.Width() + 1, scene_.map.Height());
      return;
    case SDLK_MINUS:
      ResizeScene(scene_.map.Width(), scene_.map.Height() - 1);
      return;
    case SDLK_EQUALS:
      ResizeScene(scene_.map.Width(), scene_.map.Height() + 1);
      return;
    case SDLK_1:
      editor_state_.brush_ = EditorBrush::kWall;
      return;
    case SDLK_2:
      editor_state_.brush_ = EditorBrush::kFloor;
      return;
    case SDLK_3:
      editor_state_.brush_ = EditorBrush::kTree;
      return;
    case SDLK_4:
      editor_state_.brush_ = EditorBrush::kWater;
      return;
    case SDLK_5:
      editor_state_.brush_ = EditorBrush::kPit;
      return;
    case SDLK_6:
      editor_state_.brush_ = EditorBrush::kLava;
      return;
    case SDLK_7:
      editor_state_.brush_ = EditorBrush::kRoad;
      return;
    case SDLK_8:
      // Одна клавиша на трудную местность: болото → заросли → снег → грязь.
      switch (editor_state_.brush_) {
        case EditorBrush::kSwamp:
          editor_state_.brush_ = EditorBrush::kBrush;
          break;
        case EditorBrush::kBrush:
          editor_state_.brush_ = EditorBrush::kSnow;
          break;
        case EditorBrush::kSnow:
          editor_state_.brush_ = EditorBrush::kMud;
          break;
        default:
          editor_state_.brush_ = EditorBrush::kSwamp;
          break;
      }
      return;
    case SDLK_9:
      // Shift+9 — затемнение клетки, 9 — освещённость по кругу.
      editor_state_.brush_ = (key.mod & SDL_KMOD_SHIFT) != 0
                          ? EditorBrush::kObscurement
                          : EditorBrush::kLight;
      return;
    case SDLK_0:
      editor_state_.brush_ = EditorBrush::kLightClear;
      return;
    case SDLK_G:
      OpenEditorInspector();
      return;
    case SDLK_P:
      AddEditorToken(CellFromPixel(mouse_x_, mouse_y_), TokenKind::kPlayer);
      return;
    case SDLK_L:
      OpenSheet();
      return;
    case SDLK_R:
      BeginEditorTokenRename();
      return;
    case SDLK_V:
      CycleEditorTokenColor();
      return;
    case SDLK_B:
      OpenBestiary();
      return;
    case SDLK_M:
      BeginEditorBackgroundEdit();
      return;
    case SDLK_HOME:
      CenterCamera();
      return;
    default:
      break;
  }
}


auto App::OpenEditorInspector() -> void {
  if (!in_editor_) {
    return;
  }
  const Cell cell = CellFromPixel(mouse_x_, mouse_y_);
  if (!scene_.map.Contains(cell)) {
    return;
  }
  EndEditorStroke();
  editor_state_.drag_token_ = 0;
  editor_state_.inspector_active_ = true;
  editor_state_.inspector_cell_ = cell;
  editor_state_.inspector_field_ = 0;
  editor_state_.inspector_props_ = scene_.map.PropsAt(cell);
  editor_state_.inspector_cover_side_ = 0;
  editor_state_.inspector_cover_level_ =
      CoverOnSide(editor_state_.inspector_props_.cover_sides, 0);
}


auto App::CloseEditorInspector() -> void { editor_state_.inspector_active_ = false; }


auto App::ApplyEditorInspector() -> void {
  if (!editor_state_.inspector_active_ ||
      !scene_.map.Contains(editor_state_.inspector_cell_)) {
    return;
  }
  CellProps props = editor_state_.inspector_props_;
  SetCoverOnSide(props.cover_sides, editor_state_.inspector_cover_side_,
                 editor_state_.inspector_cover_level_);
  scene_.map.SetProps(editor_state_.inspector_cell_, props);
  scene_.encounter = Encounter{};
  editor_state_.status_.Set(std::string(strings::kInspectorApplied));
}


auto App::HandleEditorInspectorKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (!editor_state_.inspector_active_) {
    return;
  }
  switch (key.key) {
    case SDLK_ESCAPE:
      CloseEditorInspector();
      editor_state_.status_.Clear();
      return;
    case SDLK_TAB:
    case SDLK_DOWN:
      editor_state_.inspector_field_ =
          (editor_state_.inspector_field_ + 1) % static_cast<int>(kInspectorFields);
      return;
    case SDLK_UP:
      editor_state_.inspector_field_ =
          (editor_state_.inspector_field_ + static_cast<int>(kInspectorFields) - 1) %
          static_cast<int>(kInspectorFields);
      return;
    case SDLK_LEFT:
    case SDLK_RIGHT: {
      const int step = key.key == SDLK_RIGHT ? 1 : -1;
      CellProps& props = editor_state_.inspector_props_;
      switch (static_cast<InspectorField>(editor_state_.inspector_field_)) {
        case InspectorField::kWater:
          props.water = static_cast<WaterDepth>(
              (static_cast<int>(props.water) + step + 3) % 3);
          break;
        case InspectorField::kCurrentDir:
          props.current_dir = static_cast<std::uint8_t>(
              (static_cast<int>(props.current_dir) + step + 9) % 9);
          if (props.current_dir == 0) {
            props.current_strength = 0;
          } else if (props.current_strength == 0) {
            props.current_strength = 1;
          }
          break;
        case InspectorField::kCurrentStrength:
          props.current_strength = static_cast<std::uint8_t>(
              (static_cast<int>(props.current_strength) + step + 4) % 4);
          break;
        case InspectorField::kHazard: {
          const int count =
              std::max<int>(1, static_cast<int>(scene_.map.Hazards().size()));
          props.hazard = static_cast<std::uint8_t>(
              (static_cast<int>(props.hazard) + step + count) % count);
          break;
        }
        case InspectorField::kRoad:
          props.flags ^= kCellRoad;
          break;
        case InspectorField::kClimb:
          props.flags ^= kCellClimbable;
          break;
        case InspectorField::kSlippery:
          if (step > 0) {
            if (props.slippery_dc == 0) {
              props.slippery_dc = 10;
            } else if (props.slippery_dc < 20) {
              props.slippery_dc += 5;
            } else {
              props.slippery_dc = 0;
            }
          } else if (props.slippery_dc == 0) {
            props.slippery_dc = 20;
          } else if (props.slippery_dc > 10) {
            props.slippery_dc -= 5;
          } else {
            props.slippery_dc = props.slippery_dc == 10 ? 0 : 10;
          }
          break;
        case InspectorField::kCoverSide:
          editor_state_.inspector_cover_side_ =
              (editor_state_.inspector_cover_side_ + step + kCoverSides) % kCoverSides;
          editor_state_.inspector_cover_level_ =
              CoverOnSide(props.cover_sides, editor_state_.inspector_cover_side_);
          break;
        case InspectorField::kCoverLevel: {
          const int level =
              (static_cast<int>(editor_state_.inspector_cover_level_) + step + 4) % 4;
          editor_state_.inspector_cover_level_ = static_cast<CoverLevel>(level);
          break;
        }
        case InspectorField::kLight: {
          // Сцена → яркий → тусклый → тёмный.
          constexpr std::array<std::uint8_t, 4> values{
              kAmbientLight, static_cast<std::uint8_t>(LightLevel::kBright),
              static_cast<std::uint8_t>(LightLevel::kDim),
              static_cast<std::uint8_t>(LightLevel::kDark)};
          const auto* const found = std::ranges::find(values, props.light);
          const int index = found == values.end()
                                ? 0
                                : static_cast<int>(found - values.begin());
          props.light =
              values[static_cast<std::size_t>((index + step + 4) % 4)];
          break;
        }
        case InspectorField::kObscurement:
          props.obscurement = static_cast<Obscurement>(
              (static_cast<int>(props.obscurement) + step + 3) % 3);
          break;
        case InspectorField::kCount:
          break;
      }
      return;
    }
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      ApplyEditorInspector();
      return;
    default:
      return;
  }
}


auto App::EditorInspectorFields() const
    -> std::vector<std::pair<std::string, std::string>> {
  const CellProps& props = editor_state_.inspector_props_;
  std::vector<std::pair<std::string, std::string>> fields;
  const auto add = [&fields](std::string_view label,
                             std::string value) -> void {
    fields.emplace_back(std::string(label), std::move(value));
  };
  switch (props.water) {
    case WaterDepth::kDry:
      add(strings::kInspectorWater, std::string(strings::kInspectorNo));
      break;
    case WaterDepth::kShallow:
      add(strings::kInspectorWater, "мелко");
      break;
    case WaterDepth::kDeep:
      add(strings::kInspectorWater, "глубоко");
      break;
  }
  constexpr std::array<std::string_view, 9> directions{
      "нет", "В", "ЮВ", "Ю", "ЮЗ", "З", "СЗ", "С", "СВ"};
  add(strings::kInspectorCurrent,
      std::string(directions[props.current_dir % directions.size()]));
  add(strings::kInspectorCurrentStrength,
      std::to_string(props.current_strength));
  const std::vector<HazardProfile>& hazards = scene_.map.Hazards();
  std::string hazard = std::string(strings::kInspectorNo);
  if (props.hazard != kNoHazard && props.hazard < hazards.size()) {
    hazard = hazards[props.hazard].damage;
    if (hazards[props.hazard].type != DamageType::kNone) {
      hazard +=
          " (" + std::string(DamageTypeName(hazards[props.hazard].type)) + ")";
    }
  }
  add(strings::kInspectorHazard, std::move(hazard));
  add(strings::kInspectorRoad, (props.flags & kCellRoad) != 0
                                   ? std::string(strings::kInspectorYes)
                                   : std::string(strings::kInspectorNo));
  add(strings::kInspectorClimb, (props.flags & kCellClimbable) != 0
                                    ? std::string(strings::kInspectorYes)
                                    : std::string(strings::kInspectorNo));
  add(strings::kInspectorSlippery, props.slippery_dc > 0
                                       ? std::to_string(props.slippery_dc)
                                       : std::string(strings::kInspectorNo));
  constexpr std::array<std::string_view, kCoverSides> sides{"север", "восток",
                                                            "юг", "запад"};
  add(strings::kInspectorCoverSide,
      std::string(sides[editor_state_.inspector_cover_side_ % kCoverSides]));
  constexpr std::array<std::string_view, 4> levels{"нет", "половина",
                                                   "три четверти", "полное"};
  add(strings::kInspectorCoverLevel,
      std::string(levels[static_cast<int>(editor_state_.inspector_cover_level_) % 4]));
  constexpr std::array<std::string_view, 4> light_names{"тёмный", "тусклый",
                                                        "яркий", "как сцена"};
  add(strings::kInspectorLight,
      std::string(light_names[props.light % light_names.size()]));
  constexpr std::array<std::string_view, 3> obscurement_names{"нет", "слабое",
                                                              "сильное"};
  add(strings::kInspectorObscurement,
      std::string(obscurement_names[static_cast<int>(props.obscurement) % 3]));
  return fields;
}


auto App::OpenEditorScenes() -> void {
  EndEditorStroke();
  editor_state_.drag_token_ = 0;
  CancelEditorTokenRename();
  editor_state_.scenes_active_ = true;
  editor_state_.scenes_selected_ = editor_state_.scene_;
  editor_state_.scenes_status_.Clear();
  editor_state_.scene_edit_ = false;
  editor_state_.scene_edit_buffer_.clear();
  editor_state_.scene_edit_ignore_text_ = false;
  editor_state_.delete_scene_.Clear();
}


auto App::CloseEditorScenes() -> void {
  editor_state_.scenes_active_ = false;
  editor_state_.scenes_status_.Clear();
  CancelEditorSceneRename();
  editor_state_.delete_scene_.Clear();
}


auto App::HandleEditorScenesMouseDown(const SDL_MouseButtonEvent& button)
    -> void {
  if (button.button != SDL_BUTTON_LEFT || editor_state_.scene_edit_) {
    return;
  }
  const std::size_t index =
      SceneRowAt(renderer_, text_.get(), campaign_.scenes,
                 editor_state_.scenes_selected_, button.x, button.y);
  if (index == kNoScene) {
    return;
  }
  editor_state_.scenes_selected_ = index;
  editor_state_.scenes_status_.Clear();
  if (button.clicks >= 2) {
    SwitchEditorScene(index);
  }
}


auto App::HandleEditorScenesKeyDown(const SDL_KeyboardEvent& key) -> void {
  if (editor_state_.scene_edit_) {
    if (key.key == SDLK_ESCAPE) {
      CancelEditorSceneRename();
    } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
      CommitEditorSceneRename();
    } else if (key.key == SDLK_BACKSPACE) {
      EraseLastCodePoint(editor_state_.scene_edit_buffer_);
      editor_state_.scenes_status_.Clear();
    }
    return;
  }
  switch (key.key) {
    case SDLK_ESCAPE:
    case SDLK_TAB:
      CloseEditorScenes();
      return;
    case SDLK_UP:
      editor_state_.scenes_selected_ =
          StepIndex(editor_state_.scenes_selected_, -1, campaign_.scenes.size());
      return;
    case SDLK_DOWN:
      editor_state_.scenes_selected_ =
          StepIndex(editor_state_.scenes_selected_, 1, campaign_.scenes.size());
      return;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      SwitchEditorScene(editor_state_.scenes_selected_);
      return;
    case SDLK_N:
      CreateEditorScene();
      return;
    case SDLK_R:
      BeginEditorSceneRename();
      return;
    case SDLK_DELETE:
      RequestDeleteEditorScene();
      return;
    case SDLK_F5:
      SaveScene();
      return;
    default:
      break;
  }
  if (key.key >= SDLK_1 && key.key <= SDLK_9) {
    const std::optional<std::size_t> index = IndexForDigit(
        static_cast<int>(key.key - SDLK_1) + 1, campaign_.scenes.size());
    if (index.has_value()) {
      editor_state_.scenes_selected_ = *index;
      SwitchEditorScene(*index);
    }
  }
}


auto App::HandleEditorScenesTextInput(const char* text) -> void {
  if (!editor_state_.scene_edit_ || text == nullptr) {
    return;
  }
  // Первый TEXT_INPUT — это сама клавиша R, её не вводим.
  if (editor_state_.scene_edit_ignore_text_) {
    editor_state_.scene_edit_ignore_text_ = false;
    return;
  }
  AppendUtf8(editor_state_.scene_edit_buffer_, text, kMaxSceneNameLength);
  editor_state_.scenes_status_.Clear();
}


auto App::BeginEditorSceneRename() -> void {
  if (editor_state_.scenes_selected_ >= campaign_.scenes.size()) {
    return;
  }
  editor_state_.scene_edit_ = true;
  // Имя набирается с нуля: старое стирать не нужно.
  editor_state_.scene_edit_buffer_.clear();
  editor_state_.scene_edit_ignore_text_ = true;
  editor_state_.scenes_status_.Clear();
}


auto App::CancelEditorSceneRename() -> void {
  editor_state_.scene_edit_ = false;
  editor_state_.scene_edit_buffer_.clear();
  editor_state_.scene_edit_ignore_text_ = false;
}


auto App::CommitEditorSceneRename() -> void {
  if (!editor_state_.scene_edit_ ||
      editor_state_.scenes_selected_ >= campaign_.scenes.size()) {
    CancelEditorSceneRename();
    return;
  }
  std::string name(TrimText(editor_state_.scene_edit_buffer_));
  if (name.empty()) {
    editor_state_.scenes_status_.Set(std::string(strings::kSceneNameEmpty));
    return;
  }
  TruncateUtf8(name, kMaxSceneNameLength);
  // Проверки те же, что у панели сцен DM: пусто, длина и занятое имя.
  if (!dnd::RenameScene(campaign_, editor_state_.scenes_selected_, std::move(name))) {
    editor_state_.scenes_status_.Set(std::string(strings::kSceneNameTaken));
    return;
  }
  editor_state_.status_.Set(std::string(strings::kEditorSceneRenamed) +
                     campaign_.scenes[editor_state_.scenes_selected_].name);
  CancelEditorSceneRename();
  editor_state_.scenes_status_.Clear();
  SaveCampaign();
}


auto App::RequestDeleteEditorScene() -> void {
  if (editor_state_.scenes_selected_ >= campaign_.scenes.size()) {
    return;
  }
  if (!CanDeleteScene(campaign_)) {
    editor_state_.scenes_status_.Set(std::string(strings::kEditorLastScene));
    editor_state_.delete_scene_.Clear();
    return;
  }
  if (editor_state_.delete_scene_.Request(editor_state_.scenes_selected_,
                                   std::chrono::steady_clock::now())) {
    DeleteEditorScene(editor_state_.scenes_selected_);
    return;
  }
  editor_state_.scenes_status_.Set(std::string(strings::kDeleteConfirm));
}


auto App::DeleteEditorScene(std::size_t index) -> void {
  if (index >= campaign_.scenes.size() || !CanDeleteScene(campaign_)) {
    return;
  }
  EndEditorStroke();
  CancelEditorSceneRename();
  // Правки открытой карты не теряем: она уходит в кампанию до удаления.
  if (editor_state_.scene_ < campaign_.scenes.size()) {
    campaign_.scenes[editor_state_.scene_].snapshot = scene_;
  }
  const std::string name = campaign_.scenes[index].name;
  campaign_.scenes.erase(campaign_.scenes.begin() +
                         static_cast<std::ptrdiff_t>(index));
  const std::size_t next = IndexAfterDelete(index, campaign_.scenes.size());
  const bool deleted_open = index == editor_state_.scene_;
  if (editor_state_.scene_ > index) {
    --editor_state_.scene_;
  }
  if (deleted_open) {
    editor_state_.scene_ = next;
    scene_ = campaign_.scenes[next].snapshot;
    scene_.encounter = Encounter{};
    selected_id_ = 0;
    dragging_ = false;
    drag_target_.reset();
    panning_ = false;
    CenterCamera();
  }
  campaign_.active = editor_state_.scene_;
  editor_state_.scenes_selected_ = next;
  editor_state_.delete_token_.Clear();
  editor_state_.drag_token_ = 0;
  CancelEditorTokenRename();
  CloseSheet();
  editor_state_.scenes_status_.Clear();
  editor_state_.status_.Set(std::string(strings::kEditorSceneDeleted) + name);
  SaveCampaign();
}


auto App::SwitchEditorScene(std::size_t index) -> void {
  if (index >= campaign_.scenes.size()) {
    return;
  }
  EndEditorStroke();
  CancelEditorSceneRename();
  if (index != editor_state_.scene_ && editor_state_.scene_ < campaign_.scenes.size()) {
    // Правки остаются в памяти кампании и сразу уходят на диск: Esc из
    // редактора не должен терять уже закрытую карту.
    campaign_.scenes[editor_state_.scene_].snapshot = scene_;
  }
  editor_state_.scene_ = index;
  campaign_.active = index;
  editor_state_.scenes_selected_ = index;
  scene_ = campaign_.scenes[index].snapshot;
  scene_.encounter = Encounter{};
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  panning_ = false;
  editor_state_.delete_token_.Clear();
  editor_state_.drag_token_ = 0;
  CancelEditorTokenRename();
  CancelEditorBackgroundEdit();
  CloseSheet();
  CenterCamera();
  SaveCampaign();
  editor_state_.status_.Set(std::string(strings::kEditorSceneOpened) +
                     campaign_.scenes[index].name);
  CloseEditorScenes();
}


auto App::CreateEditorScene() -> void {
  editor_state_.scenes_status_.Clear();
  CancelEditorSceneRename();
  if (campaign_.scenes.size() >= kMaxCampaignScenes) {
    editor_state_.scenes_status_.Set("Достигнут предел числа сцен");
    return;
  }
  if (editor_state_.scene_ < campaign_.scenes.size()) {
    campaign_.scenes[editor_state_.scene_].snapshot = scene_;
  }
  std::string name = NextSceneName(campaign_);
  if (!IsSceneNameAvailable(campaign_, name)) {
    editor_state_.scenes_status_.Set(std::string(strings::kSceneNameTaken));
    return;
  }
  Scene scene{.id = NextSceneId(campaign_),
              .name = std::move(name),
              .snapshot = scene_};
  scene.snapshot.encounter = Encounter{};
  campaign_.scenes.push_back(std::move(scene));
  campaign_.active = campaign_.scenes.size() - 1;
  editor_state_.scene_ = campaign_.active;
  editor_state_.scenes_selected_ = editor_state_.scene_;
  SaveCampaign();
  editor_state_.status_.Set(std::string(strings::kEditorSceneCreated) +
                     campaign_.scenes[editor_state_.scene_].name);
}


auto App::HandleEditorMouseDown(const SDL_MouseButtonEvent& button) -> void {
  const SDL_FRect panel = EditorPanelBounds();
  if (editor_state_.panel_visible_ && PointInside(panel, button.x, button.y)) {
    return;
  }
  if (button.button == SDL_BUTTON_MIDDLE) {
    EndEditorStroke();
    panning_ = true;
    pan_last_x_ = button.x;
    pan_last_y_ = button.y;
    return;
  }
  const Cell cell = CellFromPixel(button.x, button.y);
  if (button.button == SDL_BUTTON_LEFT) {
    // ЛКМ по токену выбирает его и тащит; кисть по токену не рисует.
    if (const Token* token = EditorTokenAt(cell); token != nullptr) {
      selected_id_ = token->id;
      editor_state_.drag_token_ = token->id;
      EndEditorStroke();
      return;
    }
    selected_id_ = 0;
    BeginEditorStroke(EditorPaintMode::kBrush, cell);
  } else if (button.button == SDL_BUTTON_RIGHT) {
    if (const Token* token = EditorTokenAt(cell); token != nullptr) {
      selected_id_ = token->id;
      RequestDeleteEditorToken(token->id);
      return;
    }
    BeginEditorStroke(EditorPaintMode::kErase, cell);
  }
}


auto App::HandleEditorMouseUp(const SDL_MouseButtonEvent& button) -> void {
  // Любая отпущенная кнопка заканчивает штрих, а не только та, что начала.
  editor_state_.drag_token_ = 0;
  EndEditorStroke();
  if (button.button == SDL_BUTTON_MIDDLE) {
    panning_ = false;
  }
}

}  // namespace dnd
