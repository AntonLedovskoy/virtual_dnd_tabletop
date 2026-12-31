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

auto App::MenuTextBuffer() -> std::string* { return ActiveMenuText(menu_); }


auto App::FocusNextMenuField(int direction) -> void {
  menu_.active_field = NextMenuField(menu_.tab, menu_.active_field, direction);
}


auto App::HandleMenuTextInput(const char* text) -> void {
  if (update_state_.mismatch_.has_value()) {
    return;  // под диалогом версий поля меню не редактируются
  }
  std::string* buffer = MenuTextBuffer();
  if (buffer == nullptr || text == nullptr) {
    return;
  }
  AppendUtf8(*buffer, text, MenuFieldLimit(menu_.active_field));
}


auto App::HandleMenuKeyDown(const SDL_KeyboardEvent& key) -> void {
  // Диалог версий модальный: остальные клавиши до полей меню не доходят.
  if (update_state_.mismatch_.has_value()) {
    if (key.key == SDLK_ESCAPE) {
      CloseMismatch();
    } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
      HandleMismatchAction();
    }
    return;
  }
  // Стрелки и цифровой блок одинаково листают библиотеку кампаний.
  const bool up = key.key == SDLK_UP || key.key == SDLK_KP_8 ||
                  key.scancode == SDL_SCANCODE_UP;
  const bool down = key.key == SDLK_DOWN || key.key == SDLK_KP_2 ||
                    key.scancode == SDL_SCANCODE_DOWN;
  if (menu_.tab == MenuTab::kHost && (up || down)) {
    SelectCampaign(down ? 1 : -1);
    menu_.active_field = MenuField::kNone;
    return;
  }
  if (key.key == SDLK_LEFT || key.key == SDLK_RIGHT) {
    menu_.tab = NextMenuTab(menu_.tab, key.key == SDLK_RIGHT ? 1 : -1);
    menu_.active_field = MenuField::kNone;
    menu_.status.clear();
    new_party_confirm_.Clear();
    return;
  }
  if (key.key == SDLK_TAB) {
    FocusNextMenuField((key.mod & SDL_KMOD_SHIFT) != 0 ? -1 : 1);
    return;
  }
  if (menu_.active_field == MenuField::kNone &&
      (key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) == 0) {
    const MenuCommand command =
        MenuCommandForChar(menu_.tab, static_cast<char>(key.key));
    if (command != MenuCommand::kNone) {
      HandleMenuCommand(command);
      return;
    }
  }
  if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) {
    SubmitMenu();
    return;
  }
  if (key.key == SDLK_ESCAPE) {
    menu_.active_field = MenuField::kNone;
    return;
  }
  if (key.key == SDLK_BACKSPACE) {
    if (std::string* buffer = MenuTextBuffer(); buffer != nullptr) {
      EraseLastCodePoint(*buffer);
    }
  }
}


auto App::HandleMenuMouseDown(const SDL_MouseButtonEvent& button) -> void {
  if (button.button != SDL_BUTTON_LEFT || menu_.busy) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height)) {
    return;
  }
  const MenuLayout layout =
      ComputeMenuLayout(window_width, window_height, menu_.tab);
  const MenuMismatch mismatch = MenuMismatchState();
  if (mismatch.visible) {
    if (!mismatch.action.empty() &&
        PointInside(layout.mismatch_action, button.x, button.y)) {
      HandleMismatchAction();
      return;
    }
    if (PointInside(layout.mismatch_close, button.x, button.y)) {
      CloseMismatch();
    }
    // Клики мимо кнопок в меню не проходят: диалог модальный.
    return;
  }
  const MenuUpdate update = MenuUpdateState();
  if (update.visible) {
    if (PointInside(layout.update_action, button.x, button.y)) {
      if (update.action_enabled) {
        HandleUpdateAction();
      }
      return;
    }
    if (PointInside(layout.update_dismiss, button.x, button.y)) {
      update_state_.dismissed_ = true;
      return;
    }
    if (PointInside(layout.update_banner, button.x, button.y)) {
      return;
    }
  }
  if (PointInside(layout.host_tab, button.x, button.y)) {
    menu_.tab = MenuTab::kHost;
    menu_.active_field = MenuField::kNone;
    menu_.status.clear();
    return;
  }
  if (PointInside(layout.join_tab, button.x, button.y)) {
    menu_.tab = MenuTab::kJoin;
    menu_.active_field = MenuField::kNone;
    menu_.status.clear();
    return;
  }
  if (PointInside(layout.editor_tab, button.x, button.y)) {
    menu_.tab = MenuTab::kEditor;
    menu_.active_field = MenuField::kNone;
    menu_.status.clear();
    return;
  }
  if (PointInside(layout.action_button, button.x, button.y)) {
    SubmitMenu();
    return;
  }

  menu_.active_field = MenuField::kNone;
  if (menu_.tab == MenuTab::kHost) {
    if (party_mismatch_ && PointInside(layout.party_line, button.x, button.y)) {
      AcceptParty();
    } else if (PointInside(layout.campaign_line, button.x, button.y)) {
      SelectCampaign(1);
    } else if (PointInside(layout.port_field, button.x, button.y)) {
      menu_.active_field = MenuField::kPort;
    } else if (PointInside(layout.password_field, button.x, button.y)) {
      menu_.active_field = MenuField::kPassword;
    }
    return;
  }
  if (menu_.tab == MenuTab::kEditor) {
    return;
  }
  if (PointInside(layout.address_field, button.x, button.y)) {
    menu_.active_field = MenuField::kAddress;
  } else if (PointInside(layout.port_field, button.x, button.y)) {
    menu_.active_field = MenuField::kPort;
  } else if (PointInside(layout.name_field, button.x, button.y)) {
    menu_.active_field = MenuField::kName;
  } else if (PointInside(layout.password_field, button.x, button.y)) {
    menu_.active_field = MenuField::kPassword;
  }
}


auto App::MenuUpdateState() const -> MenuUpdate {
  MenuUpdate update;
  if (update_state_.service_ == nullptr || update_state_.dismissed_) {
    return update;
  }
  const UpdateStatus status = update_state_.service_->Status();
  const std::string version = FormatVersion(status.manifest.version);
  switch (status.stage) {
    case UpdateStage::kUpdateAvailable:
      update.visible = true;
      update.message = std::string(strings::kUpdateAvailable) + version;
      update.action = status.manual_only ? std::string(strings::kUpdateManual)
                                         : std::string(strings::kUpdateAction);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kDownloading:
      update.visible = true;
      if (status.files_total > 1) {
        const int current = std::min(status.files_done + 1, status.files_total);
        update.message = std::string(strings::kUpdateDownloadingFile) + " " +
                         std::to_string(current) + "/" +
                         std::to_string(status.files_total);
      } else {
        update.message = std::string(strings::kUpdateDownloading);
      }
      if (status.progress > 0) {
        update.message += ": " + std::to_string(status.progress) + "%";
      }
      update.action = std::string(strings::kUpdateBusy);
      update.action_enabled = false;
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kReady:
      update.visible = true;
      update.message = std::string(strings::kUpdateReady) + version;
      update.action = std::string(strings::kUpdateRestart);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    case UpdateStage::kFailed:
      update.visible = true;
      update.message = status.error.empty()
                           ? std::string(strings::kUpdateFailed)
                           : status.error;
      update.action = std::string(strings::kUpdateRetry);
      update.dismiss = std::string(strings::kUpdateLater);
      break;
    default:
      break;
  }
  return update;
}


auto App::MismatchInfo() const -> VersionMismatch {
  VersionMismatch info;
  info.host_protocol = kProtocolVersion;
  (void)ParseVersion(DND_VERSION, info.host_version);
  if (update_state_.service_ != nullptr) {
    const UpdateStatus status = update_state_.service_->Status();
    // Манифеста ещё нет, пока проверка не дошла до сети: пусто — клиенту
    // честно скажем, что последняя версия неизвестна.
    if (!status.manifest.url.empty()) {
      info.latest_version = status.manifest.version;
      info.latest_protocol =
          static_cast<std::uint32_t>(std::max(status.manifest.protocol, 0));
    }
  }
  return info;
}


auto App::MenuMismatchState() const -> MenuMismatch {
  MenuMismatch dialog;
  if (!update_state_.mismatch_.has_value()) {
    return dialog;
  }
  const VersionMismatch& mismatch = *update_state_.mismatch_;
  Version mine;
  const bool mine_known = ParseVersion(DND_VERSION, mine);
  std::optional<Version> latest = mismatch.latest_version;
  std::uint32_t latest_protocol = mismatch.latest_protocol;
  const UpdateStatus status =
      update_state_.service_ != nullptr ? update_state_.service_->Status() : UpdateStatus{};
  // Если хост не успел проверить манифест, подойдёт и результат своей
  // проверки: версия из релиза у обеих сторон одна и та же.
  if (!latest.has_value() && !status.manifest.url.empty()) {
    latest = status.manifest.version;
    latest_protocol =
        static_cast<std::uint32_t>(std::max(status.manifest.protocol, 0));
  }
  const UpdateAdvice advice =
      mine_known ? AdviseUpdate(mine, mismatch.host_version, latest)
                 : UpdateAdvice::kUnknown;

  dialog.visible = true;
  dialog.title = std::string(strings::kMismatchTitle);
  dialog.mine = std::string(strings::kMismatchMine);
  if (mine_known) {
    dialog.mine += VersionWithProtocol(mine, kProtocolVersion);
  } else {
    dialog.mine += "? (" + std::string(strings::kProtocolLabel) +
                   std::to_string(kProtocolVersion) + ")";
  }
  dialog.host =
      std::string(strings::kMismatchHost) +
      VersionWithProtocol(mismatch.host_version, mismatch.host_protocol);
  dialog.latest = std::string(strings::kMismatchLatest);
  if (latest.has_value()) {
    dialog.latest += VersionWithProtocol(*latest, latest_protocol);
  } else {
    dialog.latest += std::string(strings::kMismatchLatestUnknown);
  }
  dialog.close = std::string(strings::kMismatchClose);

  switch (advice) {
    case UpdateAdvice::kUpdateMine:
      dialog.advice = std::string(strings::kMismatchAdviceUpdateMine);
      if (update_state_.service_ == nullptr || !update_state_.service_->Enabled()) {
        // Отключать обновления умеет developer build: только страница релизов.
        dialog.action = std::string(strings::kMismatchReleases);
        dialog.opens_releases = true;
      } else if (status.manual_only) {
        dialog.action = std::string(strings::kUpdateManual);
      } else if (status.stage == UpdateStage::kReady) {
        dialog.action = std::string(strings::kUpdateRestart);
      } else {
        dialog.action = std::string(strings::kUpdateAction);
      }
      break;
    case UpdateAdvice::kUpdateHost:
      dialog.advice = std::string(strings::kMismatchAdviceUpdateHost);
      break;
    case UpdateAdvice::kNewerAvailable:
      dialog.advice = std::string(strings::kMismatchAdviceNewer);
      if (update_state_.service_ == nullptr || !update_state_.service_->Enabled()) {
        dialog.action = std::string(strings::kMismatchReleases);
        dialog.opens_releases = true;
      } else if (status.manual_only) {
        dialog.action = std::string(strings::kUpdateManual);
      } else if (status.stage == UpdateStage::kReady) {
        dialog.action = std::string(strings::kUpdateRestart);
      } else {
        dialog.action = std::string(strings::kUpdateAction);
      }
      break;
    case UpdateAdvice::kUpToDate:
      dialog.advice = std::string(strings::kMismatchAdviceUpToDate);
      dialog.action = std::string(strings::kMismatchReleases);
      dialog.opens_releases = true;
      break;
    case UpdateAdvice::kUnknown:
      dialog.advice = std::string(strings::kMismatchAdviceUnknown);
      dialog.action = std::string(strings::kMismatchReleases);
      dialog.opens_releases = true;
      break;
  }
  return dialog;
}


auto App::CloseMismatch() -> void { update_state_.mismatch_.reset(); }


auto App::HandleMismatchAction() -> void {
  const MenuMismatch dialog = MenuMismatchState();
  if (!dialog.visible || dialog.action.empty()) {
    return;
  }
  if (dialog.opens_releases) {
    if (!SDL_OpenURL(std::string(kReleasesUrl).c_str())) {
      SDL_Log("SDL_OpenURL failed: %s", SDL_GetError());
    }
    return;
  }
  if (update_state_.service_ == nullptr) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage == UpdateStage::kReady) {
    ApplyUpdate();
    return;
  }
  if (status.stage == UpdateStage::kUpdateAvailable) {
    // Дальше прогресс показывает обычный баннер меню, диалог уже не нужен.
    update_state_.mismatch_.reset();
    HandleUpdateAction();
    return;
  }
  // Проверка ещё идёт или сорвалась: повторяем, диалог остаётся открытым и
  // сам покажет новый совет.
  update_state_.service_->StartCheck();
}


auto App::SessionUpdateText() const -> std::string {
  if (update_state_.service_ == nullptr || !IsDm()) {
    return {};
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage != UpdateStage::kUpdateAvailable &&
      status.stage != UpdateStage::kDownloading &&
      status.stage != UpdateStage::kReady) {
    return {};
  }
  return std::string(strings::kUpdateAvailable) +
         FormatVersion(status.manifest.version) +
         std::string(strings::kUpdateSession);
}


auto App::HandleUpdateAction() -> void {
  if (update_state_.service_ == nullptr || in_game_) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  switch (status.stage) {
    case UpdateStage::kUpdateAvailable:
      if (status.manual_only) {
        // Папка только для чтения: автоматическая подмена невозможна. Если в
        // релизе есть ассеты, одного exe мало — ведём на страницу релизов,
        // где лежит zip.
        const std::string url = status.manifest.files.empty()
                                    ? status.manifest.url
                                    : std::string(kReleasesUrl);
        if (!SDL_OpenURL(url.c_str())) {
          SDL_Log("SDL_OpenURL failed: %s", SDL_GetError());
        }
      } else {
        update_state_.service_->StartDownload();
      }
      break;
    case UpdateStage::kReady:
      ApplyUpdate();
      break;
    case UpdateStage::kFailed:
      update_state_.service_->StartCheck();
      break;
    default:
      break;
  }
}


auto App::ApplyUpdate() -> void {
  if (update_state_.service_ == nullptr || in_game_) {
    return;
  }
  const UpdateStatus status = update_state_.service_->Status();
  if (status.stage != UpdateStage::kReady) {
    return;
  }
  // Окно автосейва не должно потеряться при подмене exe.
  campaign_saver_.Flush();
  overlay_saver_.Flush();
  update_state_.service_->MarkApplying();
  std::string error;
  const bool installed = InstallDownloadedUpdate(update_state_.service_->BasePath(),
                                                 status.manifest.files, error);
  if (!installed) {
    SDL_Log("update install failed: %s", error.c_str());
    update_state_.service_->Fail(error);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "virtual_dnd_tabletop",
                             error.c_str(), window_);
    return;
  }
  if (!error.empty()) {
    SDL_Log("update relaunch failed: %s", error.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "virtual_dnd_tabletop",
                             error.c_str(), window_);
  }
  SDL_Log("update installed, closing the old process");
  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  SDL_PushEvent(&quit);
}


auto App::UpdatePlayersFromRoster(const std::vector<RosterEntry>& roster)
    -> void {
  players_.clear();
  player_owners_.clear();
  for (const RosterEntry& entry : roster) {
    players_.push_back(entry.is_dm ? "DM (хост)" : entry.name);
    // У хоста токены принадлежат имени DM, у игроков — своему имени.
    player_owners_.push_back(entry.is_dm ? std::string{} : entry.name);
  }
}

// Клик по списку игроков выбирает первого персонажа этого игрока: это
// быстрый способ открыть его лист, не ища токен на карте.

auto App::SelectPlayerToken(int row) -> void {
  if (row < 0 || static_cast<std::size_t>(row) >= player_owners_.size()) {
    return;
  }
  const std::string& owner = player_owners_[static_cast<std::size_t>(row)];
  if (owner.empty()) {
    return;
  }
  for (const Token& token : view_.Tokens()) {
    if (SamePlayerName(token.owner, owner)) {
      selected_id_ = token.id;
      dragging_ = false;
      drag_target_.reset();
      return;
    }
  }
}


auto App::HandleMenuCommand(MenuCommand command) -> void {
  switch (command) {
    case MenuCommand::kNewParty: {
      const auto now = std::chrono::steady_clock::now();
      if (new_party_confirm_.Request(1, now)) {
        StartNewParty();
      } else {
        menu_.status = std::string(strings::kNewPartyConfirm);
      }
      break;
    }
    case MenuCommand::kResetScene:
      ResetActiveSceneToCampaign();
      break;
    case MenuCommand::kAcceptParty:
      AcceptParty();
      break;
    case MenuCommand::kNone:
      break;
  }
}


auto App::SelectCampaign(int delta) -> void {
  if (campaign_files_.empty() || delta == 0) {
    return;
  }
  // Недописанную партию нельзя бросить при смене кампании: сначала доводим
  // запись до диска. Ошибка остаётся в меню и блокирует переход.
  const bool overlay_pending = overlay_saver_.Busy() || overlay_write_failed_;
  if (campaign_file_loaded_ && overlay_pending) {
    RequestOverlaySave();
    if (!overlay_saver_.Flush()) {
      overlay_write_failed_ = true;
      menu_.status = std::string(strings::kPartySaveFailed);
      SDL_Log("campaign switch blocked: overlay save failed");
      return;
    }
    overlay_write_failed_ = false;
  }
  campaign_index_ = WrapIndex(campaign_index_, delta, campaign_files_.size());
  new_party_confirm_.Clear();
  (void)LoadSelectedCampaign(LoadMode::kGame);
}


auto App::MarkPartyDirty() -> void {
  ++world_revision_;
  autosave_.MarkChanged(std::chrono::steady_clock::now());
}


auto App::CheckAutosave() -> void {
  const auto now = std::chrono::steady_clock::now();
  if (const std::optional<bool> result = overlay_saver_.TakeResult()) {
    if (!*result) {
      overlay_write_failed_ = true;
      SDL_Log("overlay save failed");
      // Запись не удалась: не долбим диск каждый кадр, повторим позже.
      autosave_.SaveFailed(now);
    } else if (world_revision_ != saved_revision_) {
      // Мир изменился, пока шла запись: нужен ещё один проход после паузы.
      autosave_.ChangedDuringSave(now);
    } else {
      overlay_write_failed_ = false;
      autosave_.Saved();
      SDL_Log("party autosaved");
    }
  }
  if (!autosave_.Dirty() || options_.mode != AppMode::kHost || !in_game_ ||
      !campaign_file_loaded_ || overlay_saver_.Busy()) {
    return;
  }
  if (!autosave_.Due(now)) {
    return;
  }
  StoreActiveScene();
  RequestOverlaySave();
}

}  // namespace dnd
