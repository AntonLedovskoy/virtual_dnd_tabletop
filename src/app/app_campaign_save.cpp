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

auto App::SaveScene() -> void {
  if (editor_state_.scene_ >= campaign_.scenes.size()) {
    editor_state_.status_.Set("Сцена не выбрана");
    return;
  }
  // Шаблон карты не несёт следов партии: туман, бой и часы остаются в
  // оверлее, в кампанию и scene.dndscene уходит чистый снимок.
  const GameSnapshot stored = CleanTemplateSnapshot(scene_);
  if (!WriteSnapshot(stored, ScenePath())) {
    editor_state_.status_.Set("Не удалось сохранить сцену");
    return;
  }
  scene_ = stored;
  // F5 пишет ту сцену, которую выбрал DM в панели редактора.
  campaign_.scenes[editor_state_.scene_].snapshot = stored;
  campaign_.active = editor_state_.scene_;
  SaveCampaign();
  editor_state_.status_.Set(std::string(strings::kEditorSceneSaved) + ": " +
                            campaign_.scenes[editor_state_.scene_].name);
}

auto App::LoadScene() -> void {
  const std::optional<GameSnapshot> loaded = ReadSnapshot(ScenePath());
  if (!loaded.has_value()) {
    editor_state_.status_.Set(std::string(strings::kEditorSceneMissing));
    return;
  }
  scene_ = *loaded;
  scene_.encounter = Encounter{};
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  editor_state_.delete_token_.Clear();
  editor_state_.drag_token_ = 0;
  CancelEditorTokenRename();
  CancelEditorBackgroundEdit();
  CloseSheet();
  editor_state_.status_.Set(std::string(strings::kEditorSceneLoaded));
  CenterCamera();
}

auto App::ResizeScene(int width, int height) -> void {
  width = std::clamp(width, 4, 100);
  height = std::clamp(height, 4, 100);
  if (width == scene_.map.Width() && height == scene_.map.Height()) {
    return;
  }
  GridMap map(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const Cell cell{.x = x, .y = y};
      if (scene_.map.Contains(cell)) {
        map.SetTerrain(cell, scene_.map.TerrainAt(cell));
      }
    }
  }
  scene_.map = std::move(map);
  std::erase_if(scene_.tokens, [this](const Token& token) -> bool {
    return !scene_.map.Contains(token.cell);
  });
  scene_.encounter = Encounter{};
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  editor_state_.status_.Set("Размер карты: " + std::to_string(width) + " x " +
                            std::to_string(height));
}

auto App::CenterCamera() -> void {
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height)) {
    return;
  }
  const GridMap& map = in_editor_ ? scene_.map : view_.Map();
  camera_ = CenteredCamera(static_cast<float>(window_width),
                           static_cast<float>(window_height), map.Width(),
                           map.Height(), camera_.cell_size);
}

auto App::CenterCameraOnFocus() -> void {
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer_, window_width, window_height)) {
    return;
  }
  const GridMap& map = view_.Map();
  const std::optional<Cell> focus =
      InitialFocusCell(view_.Tokens(), view_.Fog(), options_.player_name);
  if (!focus.has_value()) {
    camera_ = CenteredCamera(static_cast<float>(window_width),
                             static_cast<float>(window_height), map.Width(),
                             map.Height(), camera_.cell_size);
    return;
  }
  camera_ = CameraOnCell(static_cast<float>(window_width),
                         static_cast<float>(window_height), map.Width(),
                         map.Height(), *focus, camera_.cell_size);
}

auto App::SaveGame() -> void {
  if (options_.mode == AppMode::kClient) {
    SDL_Log("saving is only available on the host");
    return;
  }
  if (!in_game_) {
    return;
  }
  StoreActiveScene();
  if (SaveOverlay()) {
    SDL_Log("party saved");
  }
}

auto App::LoadGame() -> void {
  if (options_.mode == AppMode::kClient) {
    SDL_Log("loading is only available on the host");
    return;
  }
  if (!in_game_ || !campaign_file_loaded_) {
    return;
  }
  // F9 читает именно диск: незаписанную просьбу сначала доводим до конца,
  // чтобы не смешать её с тем, что уже лежит в файле.
  overlay_saver_.Flush();
  const std::filesystem::path path = OverlayFilePath();
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    view_.AddLocalLine(std::string(strings::kPartyMissing));
    SDL_Log("party load failed: no file");
    return;
  }
  const std::optional<Overlay> loaded = ReadOverlay(path);
  if (!loaded.has_value()) {
    view_.AddLocalLine(std::string(strings::kPartyReadFailed) +
                       path.filename().string());
    SDL_Log("party load failed: unreadable file");
    return;
  }
  if (loaded->campaign_fingerprint != CampaignFingerprint(base_campaign_)) {
    view_.AddLocalLine(std::string(strings::kPartyMismatchInGame));
    SDL_Log("party load failed: campaign fingerprint mismatch");
    return;
  }
  overlay_ = *loaded;
  party_error_ = false;
  party_mismatch_ = false;
  ApplyPartyToCampaign();
  if (campaign_.scenes.empty()) {
    return;
  }
  ResetWorld(campaign_.scenes[campaign_.active].snapshot);
  autosave_.Saved();
  saved_revision_ = world_revision_;
  view_.AddLocalLine(std::string(strings::kPartyLoaded));
  SDL_Log("party loaded");
}

auto App::SaveCampaign() -> void {
  // Кампания — авторский файл: игра пишет только оверлей.
  if (!in_editor_) {
    SDL_Log("campaign save is editor-only");
    return;
  }
  RequestCampaignSave();
  // Явное сохранение доводим до диска: кадр подождёт, зато сообщение честное.
  if (!campaign_saver_.Flush()) {
    SDL_Log("campaign save failed");
    return;
  }
  // Пока шла запись, главный поток был занят, поэтому мир на диске свежий.
  autosave_.Saved();
}

auto App::RequestCampaignSave() -> void {
  const std::string file = campaign_files_.empty()
                               ? std::string("campaign.dndcamp")
                               : campaign_files_[campaign_index_];
  // Редактор пишет авторский шаблон: следы партии в файл не попадают.
  for (Scene& scene : campaign_.scenes) {
    scene.snapshot = CleanTemplateSnapshot(scene.snapshot);
  }
  // Копия кампании снимается сейчас: правки после Request ждут следующего
  // прохода, и ChangedDuringSave это учтёт.
  saved_revision_ = world_revision_;
  campaign_saver_.Request(campaign_, AssetPath(file));
}

auto App::SaveOverlay() -> bool {
  if (!campaign_file_loaded_) {
    return false;
  }
  RequestOverlaySave();
  if (!overlay_saver_.Flush()) {
    overlay_write_failed_ = true;
    SDL_Log("overlay save failed");
    if (in_game_) {
      view_.AddLocalLine(std::string(strings::kPartySaveFailed));
    } else {
      menu_.status = std::string(strings::kPartySaveFailed);
    }
    return false;
  }
  overlay_write_failed_ = false;
  autosave_.Saved();
  party_exists_ = true;
  return true;
}

auto App::RequestOverlaySave() -> void {
  if (!campaign_file_loaded_) {
    return;
  }
  // Копия партии снимается сейчас: игра не ждёт диск.
  saved_revision_ = world_revision_;
  overlay_saver_.Request(overlay_, OverlayFilePath());
}

auto App::OverlayFilePath() const -> std::filesystem::path {
  const std::string file = campaign_files_.empty()
                               ? std::string("campaign.dndcamp")
                               : campaign_files_[campaign_index_];
  return OverlayPath(AssetPath(file));
}

auto App::RefreshCampaignLibrary() -> void {
  const std::string current = campaign_files_.empty()
                                  ? std::string{}
                                  : campaign_files_[campaign_index_];
  campaign_files_ = ListCampaignFiles(BaseDirectory());
  if (campaign_files_.empty()) {
    campaign_files_.emplace_back("campaign.dndcamp");
    campaign_index_ = 0;
    return;
  }
  campaign_index_ = 0;
  const std::string target =
      current.empty() ? std::string("campaign.dndcamp") : current;
  for (std::size_t i = 0; i < campaign_files_.size(); ++i) {
    if (campaign_files_[i] == target) {
      campaign_index_ = i;
      return;
    }
  }
}

auto App::PrepareDefaultCampaign() -> void {
  // Файла ещё нет: начинаем с отдельной сцены или со стартовой карты.
  const std::optional<GameSnapshot> loaded_scene = ReadSnapshot(ScenePath());
  GameSnapshot snapshot =
      CleanTemplateSnapshot(loaded_scene.value_or(BuildSnapshot()));
  base_campaign_ = MakeCampaign(std::move(snapshot), "Сцена 1");
  campaign_ = base_campaign_;
  overlay_ = FreshOverlay(base_campaign_);
  campaign_file_loaded_ = false;
  party_exists_ = false;
  party_error_ = false;
  party_mismatch_ = false;
  overlay_write_failed_ = false;
  scene_ = campaign_.scenes[campaign_.active].snapshot;
  scene_.encounter = Encounter{};
  server_.Reset(scene_);
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
}

auto App::ApplyPartyToCampaign() -> void {
  const OverlayMerge merged = ApplyOverlay(base_campaign_, overlay_);
  campaign_ = merged.campaign;
  if (!merged.rolled_back) {
    return;
  }
  // Партия спрятала все сцены: продолжаем кампанию и честно об этом говорим.
  if (in_game_) {
    view_.AddLocalLine(std::string(strings::kPartyRolledBack));
  } else {
    menu_.status = std::string(strings::kPartyRolledBack);
  }
}

auto App::LoadSelectedCampaign(LoadMode mode) -> bool {
  if (campaign_files_.empty()) {
    PrepareDefaultCampaign();
    return false;
  }
  const std::string file = campaign_files_[campaign_index_];
  const std::filesystem::path path = AssetPath(file);
  // Фоновая запись могла ещё не закрыть файл: читаем только после неё.
  campaign_saver_.Flush();
  overlay_saver_.Flush();
  if (mode == LoadMode::kEditor) {
    // Редактор не должен унаследовать слитую с партией копию.
    campaign_ = base_campaign_;
  }
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    // Пустой слот: кампания создастся при первом старте хоста или F5.
    PrepareDefaultCampaign();
    return false;
  }
  const std::optional<Campaign> loaded = ReadCampaign(path);
  if (!loaded.has_value()) {
    menu_.status = "Не удалось прочитать " + file;
    return false;
  }
  base_campaign_ = *loaded;
  campaign_ = *loaded;
  campaign_file_loaded_ = true;

  if (mode == LoadMode::kGame) {
    party_exists_ = false;
    party_error_ = false;
    party_mismatch_ = false;
    overlay_ = FreshOverlay(base_campaign_);
    const std::filesystem::path overlay_path = OverlayPath(path);
    if (std::filesystem::exists(overlay_path, error)) {
      party_exists_ = true;
      const std::optional<Overlay> party = ReadOverlay(overlay_path);
      if (!party.has_value()) {
        // Повреждённый файл не затираем и не игнорируем молча.
        party_error_ = true;
        menu_.status = std::string(strings::kPartyReadFailed) +
                       overlay_path.filename().string();
      } else {
        overlay_ = *party;
        if (overlay_.campaign_fingerprint !=
            CampaignFingerprint(base_campaign_)) {
          // Чужая партия ждёт подтверждения DM.
          party_mismatch_ = true;
          menu_.status = std::string(strings::kPartyMismatchBlocked);
        } else {
          ApplyPartyToCampaign();
        }
      }
    }
  }

  if (campaign_.scenes.empty()) {
    PrepareDefaultCampaign();
    return false;
  }
  // Оверлей теперь ровно тот, что на диске (или свежий): старую ошибку
  // записи больше не держим. Редактор оверлей не перечитывает.
  if (mode == LoadMode::kGame) {
    overlay_write_failed_ = false;
  }
  scene_ = campaign_.scenes[campaign_.active].snapshot;
  scene_.encounter = Encounter{};
  server_.Reset(scene_);
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  if (mode == LoadMode::kEditor) {
    menu_.status.clear();
    return true;
  }
  if (!party_error_ && !party_mismatch_) {
    menu_.status.clear();
  }
  return !party_error_ && !party_mismatch_;
}

auto App::StoreActiveScene() -> void {
  if (campaign_.scenes.empty() || campaign_.active >= campaign_.scenes.size()) {
    return;
  }
  const GameSnapshot snapshot = server_.Snapshot();
  // scene_ — то, что видит ClientView, кампания — рабочая копия, оверлей —
  // то, что уйдёт на диск.
  scene_ = snapshot;
  Scene& active = campaign_.scenes[campaign_.active];
  active.snapshot = snapshot;
  if (!in_game_) {
    return;
  }
  (void)SetSceneSnapshot(overlay_, active.id, snapshot);
  SetActive(overlay_, active.id);
}

auto App::ResetWorld(GameSnapshot snapshot) -> void {
  ClearUndo();
  // Бой принадлежит прошлому миру: в новой сцене он начинается заново.
  ApplyWorld(std::move(snapshot), true);
}

auto App::RestoreUndoWorld(GameSnapshot snapshot) -> void {
  // Отмена возвращает и бой: состояние до действия должно совпасть.
  ApplyWorld(std::move(snapshot), false);
}

auto App::ApplyWorld(GameSnapshot snapshot, bool reset_encounter) -> void {
  if (reset_encounter) {
    snapshot.encounter = Encounter{};
  }
  server_.Reset(std::move(snapshot));
  scene_ = server_.Snapshot();
  transport_ = LocalTransport{};
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  measuring_ = false;
  measure_start_.reset();
  measure_end_.reset();
  show_movement_range_ = false;
  aoe_mode_ = false;
  chat_.Close();
  chat_history_.Reset();
  sheet_state_.active_ = false;
  sheet_state_.read_only_ = false;
  conditions_active_ = false;
  conditions_read_only_ = false;
  bestiary_active_ = false;
  delete_token_.Clear();
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  CenterCamera();
  BroadcastWorld();
}

auto App::PushUndo(GameSnapshot snapshot) -> void {
  undo_stack_.push_back(std::move(snapshot));
  while (undo_stack_.size() > kUndoDepth) {
    undo_stack_.pop_front();
  }
}

auto App::ClearUndo() -> void { undo_stack_.clear(); }

auto App::UndoLastAction() -> void {
  if (options_.mode != AppMode::kHost || !in_game_) {
    view_.AddLocalLine(std::string(strings::kUndoDmOnly));
    return;
  }
  if (undo_stack_.empty()) {
    view_.AddLocalLine(std::string(strings::kUndoEmpty));
    return;
  }
  GameSnapshot snapshot = std::move(undo_stack_.back());
  undo_stack_.pop_back();
  RestoreUndoWorld(std::move(snapshot));
  MarkPartyDirty();
  view_.AddLocalLine(std::string(strings::kUndoDone));
}

}  // namespace dnd
