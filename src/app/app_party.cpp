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

auto App::StartNewParty() -> void {
  ClosePartyDialog();
  overlay_ = FreshOverlay(base_campaign_);
  party_error_ = false;
  party_mismatch_ = false;
  new_party_confirm_.Clear();
  view_.ClearLog();
  ApplyPartyToCampaign();
  if (campaign_.scenes.empty()) {
    return;
  }
  GameSnapshot snapshot = campaign_.scenes[campaign_.active].snapshot;
  snapshot.encounter = Encounter{};
  if (in_game_) {
    ResetWorld(std::move(snapshot));
    view_.AddLocalLine(std::string(strings::kNewPartyStarted));
  } else {
    scene_ = snapshot;
    server_.Reset(scene_);
    view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  }
  const bool saved = SaveOverlay();
  if (saved || !campaign_file_loaded_) {
    menu_.status = std::string(strings::kNewPartyStarted);
  }
}

auto App::AcceptParty() -> void {
  if (!party_mismatch_) {
    return;
  }
  ClosePartyDialog();
  overlay_.campaign_fingerprint = CampaignFingerprint(base_campaign_);
  party_mismatch_ = false;
  party_error_ = false;
  ApplyPartyToCampaign();
  if (campaign_.scenes.empty()) {
    return;
  }
  scene_ = campaign_.scenes[campaign_.active].snapshot;
  scene_.encounter = Encounter{};
  server_.Reset(scene_);
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  if (SaveOverlay()) {
    menu_.status = std::string(strings::kPartyAccepted);
  }
}

auto App::ResetActiveSceneToCampaign() -> void {
  if (party_mismatch_ || party_error_) {
    menu_.status = std::string(strings::kPartyNeedsDecision);
    return;
  }
  if (campaign_.scenes.empty() || campaign_.active >= campaign_.scenes.size()) {
    return;
  }
  const SceneId id = campaign_.scenes[campaign_.active].id;
  if (campaign_.scenes[campaign_.active].overlay_only) {
    menu_.status = std::string(strings::kSceneNotInCampaign);
    return;
  }
  if (!ClearScene(overlay_, id)) {
    menu_.status = std::string(strings::kSceneAlreadyTemplate);
    return;
  }
  ApplyPartyToCampaign();
  const std::size_t index = FindSceneIndex(campaign_, id);
  campaign_.active = index != kNoScene ? index : 0;
  SetActive(overlay_, campaign_.scenes[campaign_.active].id);
  GameSnapshot snapshot = campaign_.scenes[campaign_.active].snapshot;
  snapshot.encounter = Encounter{};
  if (in_game_) {
    ResetWorld(std::move(snapshot));
  } else {
    scene_ = snapshot;
    server_.Reset(scene_);
    view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  }
  if (SaveOverlay()) {
    menu_.status = std::string(strings::kSceneReset);
  }
}

auto App::SwitchScene(std::size_t index) -> void {
  if (options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kScenesDmOnly));
    return;
  }
  if (index >= campaign_.scenes.size()) {
    view_.AddLocalLine(std::string(strings::kScenesEmpty));
    return;
  }
  StoreActiveScene();
  if (index == campaign_.active) {
    RequestOverlaySave();
    return;
  }
  campaign_.active = index;
  SetActive(overlay_, campaign_.scenes[index].id);
  const std::string name = campaign_.scenes[index].name;
  ResetWorld(campaign_.scenes[index].snapshot);
  SDL_Log("scene '%s' is active", name.c_str());
  Announce("Сцена: " + name);
  RequestOverlaySave();
}

auto App::SwitchSceneByName(std::string_view name) -> void {
  for (std::size_t index = 0; index < campaign_.scenes.size(); ++index) {
    if (campaign_.scenes[index].name == name) {
      SwitchScene(index);
      return;
    }
  }
  view_.AddLocalLine(std::string(strings::kScenesEmpty));
}

auto App::OpenScenes() -> void {
  if (options_.mode != AppMode::kHost) {
    view_.AddLocalLine(std::string(strings::kScenesDmOnly));
    return;
  }
  scenes_active_ = true;
  scenes_selected_ = campaign_.active;
  scenes_first_row_ = FollowRow(scenes_selected_, 0, campaign_.scenes.size(),
                                kVisibleSceneRows);
  bestiary_active_ = false;
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  conditions_read_only_ = false;
  actions_active_ = false;
  combat_active_ = false;
  chat_.Close();
  chat_history_.Reset();
}

auto App::CloseScenes() -> void {
  scenes_active_ = false;
  scenes_first_row_ = 0;
}

auto App::HandleScenesMouseDown(const SDL_MouseButtonEvent& button) -> void {
  if (button.button != SDL_BUTTON_LEFT) {
    return;
  }
  const std::size_t index = SceneRowAt(renderer_, text_.get(), campaign_.scenes,
                                       scenes_first_row_, button.x, button.y);
  if (index == kNoScene) {
    return;
  }
  scenes_selected_ = index;
  scenes_first_row_ = FollowRow(scenes_selected_, scenes_first_row_,
                                campaign_.scenes.size(), kVisibleSceneRows);
  if (button.clicks >= 2) {
    CloseScenes();
    SwitchScene(index);
  }
}

auto App::HandleScenesKeyDown(const SDL_KeyboardEvent& key) -> void {
  switch (key.key) {
    case SDLK_ESCAPE:
    case SDLK_TAB:
      CloseScenes();
      return;
    case SDLK_UP:
      scenes_selected_ =
          StepIndex(scenes_selected_, -1, campaign_.scenes.size());
      scenes_first_row_ = FollowRow(scenes_selected_, scenes_first_row_,
                                    campaign_.scenes.size(), kVisibleSceneRows);
      return;
    case SDLK_DOWN:
      scenes_selected_ =
          StepIndex(scenes_selected_, 1, campaign_.scenes.size());
      scenes_first_row_ = FollowRow(scenes_selected_, scenes_first_row_,
                                    campaign_.scenes.size(), kVisibleSceneRows);
      return;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: {
      const std::size_t index = scenes_selected_;
      CloseScenes();
      SwitchScene(index);
      return;
    }
    default:
      break;
  }
  if (key.key >= SDLK_1 && key.key <= SDLK_9) {
    const std::optional<std::size_t> index = IndexForDigit(
        static_cast<int>(key.key - SDLK_1) + 1, campaign_.scenes.size());
    if (index.has_value()) {
      scenes_selected_ = *index;
      CloseScenes();
      SwitchScene(*index);
    }
  }
}

}  // namespace dnd
