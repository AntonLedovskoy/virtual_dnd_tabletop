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

auto App::ApplyUiScale() -> void {
  if (renderer_ == nullptr) {
    return;
  }
  int width = 0;
  int height = 0;
  if (!SDL_GetRenderOutputSize(renderer_, &width, &height) || width <= 0 ||
      height <= 0) {
    return;
  }
  const float requested = kUiScales[static_cast<std::size_t>(ui_scale_index_)];
  // Меню не ужимается: если панель 640x660 с полями не влезает в логический
  // экран, масштаб выше 100% обрезал бы её сверху и снизу.
  const bool fits =
      static_cast<float>(width) >= kMenuMinWidthLogical * requested &&
      static_cast<float>(height) >= kMenuMinHeightLogical * requested;
  const float scale = fits ? requested : 1.0F;
  if (!fits) {
    SDL_Log("ui scale %.0f%% does not fit the window; keeping 100%%",
            requested * 100.0F);
  }
  int old_width = 0;
  int old_height = 0;
  const bool had_size = RenderSize(renderer_, old_width, old_height);
  // Nearest держит пиксели карты чёткими; увеличенный интерфейс сглаживаем,
  // иначе текст распадается на квадраты.
  SDL_SetDefaultTextureScaleMode(
      renderer_, scale > 1.0F ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
  if (scale <= 1.0F) {
    SDL_SetRenderLogicalPresentation(renderer_, 0, 0,
                                     SDL_LOGICAL_PRESENTATION_DISABLED);
  } else {
    const int logical_width =
        std::max(1, static_cast<int>(static_cast<float>(width) / scale));
    const int logical_height =
        std::max(1, static_cast<int>(static_cast<float>(height) / scale));
    if (!SDL_SetRenderLogicalPresentation(renderer_, logical_width,
                                          logical_height,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
      SDL_Log("ui scale failed: %s", SDL_GetError());
    }
  }
  // Камера живёт в координатах интерфейса: после смены масштаба сдвигаем её
  // так, чтобы в центре экрана осталась та же точка карты.
  int new_width = 0;
  int new_height = 0;
  if (had_size && RenderSize(renderer_, new_width, new_height)) {
    PanCamera(
        camera_,
        (static_cast<float>(new_width) - static_cast<float>(old_width)) / 2.0F,
        (static_cast<float>(new_height) - static_cast<float>(old_height)) /
            2.0F);
  }
  UpdateWindowMinimumSize();
}


auto App::UpdateWindowMinimumSize() -> void {
  if (window_ == nullptr) {
    return;
  }
  const float requested = kUiScales[static_cast<std::size_t>(ui_scale_index_)];
  const int min_width = std::max(
      1, static_cast<int>(std::ceil(kMenuMinWidthLogical * requested)));
  const int min_height = std::max(
      1, static_cast<int>(std::ceil(kMenuMinHeightLogical * requested)));
  SDL_SetWindowMinimumSize(window_, min_width, min_height);
  int current_width = 0;
  int current_height = 0;
  if (!SDL_GetWindowSize(window_, &current_width, &current_height)) {
    return;
  }
  if (current_width >= min_width && current_height >= min_height) {
    return;
  }
  SDL_SetWindowSize(window_, std::max(current_width, min_width),
                    std::max(current_height, min_height));
}


auto App::CycleUiScale(int steps) -> void {
  const int count = static_cast<int>(kUiScales.size());
  ui_scale_index_ = std::clamp(ui_scale_index_ + steps, 0, count - 1);
  ApplyUiScale();
  if (in_game_ && !in_editor_) {
    const auto percent = static_cast<int>(
        kUiScales[static_cast<std::size_t>(ui_scale_index_)] * 100.0F);
    view_.AddLocalLine("Масштаб интерфейса: " + std::to_string(percent) + "%");
  }
}


auto App::BackgroundTexture(std::string_view image) -> SDL_Texture* {
  if (image == background_texture_name_) {
    return background_texture_;
  }
  if (background_texture_ != nullptr) {
    SDL_DestroyTexture(background_texture_);
    background_texture_ = nullptr;
  }
  background_texture_name_ = std::string(image);
  if (image.empty() || !IsSafeImageName(image)) {
    return nullptr;
  }
  background_texture_ =
      IMG_LoadTexture(renderer_, AssetPath(image).string().c_str());
  return background_texture_;
}


auto App::PortraitTexture(const std::string& image) -> SDL_Texture* {
  if (image.empty() || !IsSafeImageName(image)) {
    return nullptr;
  }
  const auto found = portrait_textures_.find(image);
  if (found != portrait_textures_.end()) {
    return found->second;
  }
  SDL_Texture* texture =
      IMG_LoadTexture(renderer_, AssetPath(image).string().c_str());
  // Неудачную загрузку тоже запоминаем: не читаем диск каждый кадр.
  portrait_textures_.emplace(image, texture);
  return texture;
}


auto App::DrawBackground(const GridMap& map, const MapBackground& background)
    -> void {
  SDL_Texture* texture = BackgroundTexture(background.image);
  DrawMapBackground(renderer_, texture, map, background.opacity,
                    background.scale, camera_.cell_size, camera_.x, camera_.y);
  if (texture != nullptr || background.image.empty() || text_ == nullptr) {
    return;
  }
  // Файл не найден: сетка остаётся рабочей, а подпись говорит, чего не хватает.
  text_->Draw(std::string(strings::kMapMissingImage) + background.image,
              camera_.x + 8.0F, camera_.y + 8.0F,
              SDL_Color{.r = 0xff, .g = 0x90, .b = 0x90, .a = SDL_ALPHA_OPAQUE},
              640.0F);
}


auto App::BottomHintText() const -> std::string {
  const bool is_client = options_.mode == AppMode::kClient;
  const Token* selected = FindSelectedToken();
  HintContext context;
  context.is_dm = !is_client;
  context.has_selection = selected != nullptr;
  context.can_view_sheet = selected != nullptr && CanOpenSheet(*selected);
  context.can_claim = is_client && selected != nullptr &&
                      selected->kind == TokenKind::kPlayer &&
                      selected->owner.empty() && !PlayerHasCharacter() &&
                      !claimed_once_;
  // DM берёт свободного персонажа клавишей C; занятого игроком отдаёт /owner.
  context.can_dm_claim = context.is_dm && selected != nullptr &&
                         selected->kind == TokenKind::kPlayer &&
                         selected->owner.empty();
  context.in_combat = view_.EncounterState().active;
  context.log_scrolled = log_scroll_.Offset() > 0;
  context.prone = selected != nullptr && IsProne(*selected);
  // Открытый режим важнее выделения: пока он включён, остальные клавиши
  // молчат, поэтому и подсказка показывает только его.
  if (aoe_mode_) {
    context.mode = HintMode::kAoe;
  } else if (sheet_state_.active_) {
    context.mode = HintMode::kSheet;
  } else if (bestiary_active_) {
    context.mode = HintMode::kBestiary;
  } else if (spellbook_active_) {
    context.mode = HintMode::kSpellbook;
  } else if (scenes_active_) {
    context.mode = HintMode::kScenes;
  } else if (conditions_active_) {
    context.mode = HintMode::kConditions;
  } else if (actions_active_) {
    context.mode = HintMode::kActions;
  } else if (combat_active_) {
    context.mode = HintMode::kCombat;
  }
  std::string text;
  for (const Hint hint : BottomHints(context)) {
    if (!text.empty()) {
      text += " | ";
    }
    text += strings::HintLabel(hint);
  }
  return text;
}

}  // namespace dnd
