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
#include "core/number_input.h"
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
#include "render/shape_renderer.h"
#include "render/shape_shader.h"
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

// Рендерер: без флага SDL выбирает драйвер сам (на Windows это d3d11). С
// `--gpu-ui` пробуем бэкенд `gpu` на Vulkan — только он умеет SDF-шейдер
// скруглений (D3D12 потребовал бы DXIL, а мы собираем SPIR-V). Если Vulkan на
// машине недоступен, возвращаемся к обычному драйверу: интерфейс останется на
// запечённых тайлах и продолжит работать.
auto CreateRenderer(SDL_Window* window, bool gpu_ui) -> SDL_Renderer* {
  if (!gpu_ui) {
    return SDL_CreateRenderer(window, nullptr);
  }
  SDL_SetHint(SDL_HINT_GPU_DRIVER, "vulkan");
  SDL_Renderer* renderer = SDL_CreateRenderer(window, "gpu");
  if (renderer == nullptr) {
    SDL_Log("gpu renderer unavailable (%s), falling back to the default driver",
            SDL_GetError());
    return SDL_CreateRenderer(window, nullptr);
  }
  return renderer;
}
}  // namespace

#include "app/app_text.h"

App::App(AppOptions options)
    : options_(std::move(options)),
      scene_(BuildSnapshot()),
      server_(scene_, kSightRadius) {
  // Хост — это DM: весь мир и никакого тумана.
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  // КС состояния — число 0..kMaxSaveDc: кандидата целиком проверяет core,
  // поле спрашивает валидатор перед правкой.
  conditions_dc_field_.edit.SetValidator([](std::string_view candidate) {
    return AcceptBoundedNumber(candidate, 0, kMaxSaveDc, false);
  });
  menu_.address.edit.SetText(options_.connect_host);
  menu_.port.edit.SetText(std::to_string(options_.port));
  menu_.name.edit.SetText(options_.player_name);
  menu_.password.edit.SetText(options_.password);
  menu_.tab =
      options_.mode == AppMode::kClient ? MenuTab::kJoin : MenuTab::kHost;
  Version version;
  if (ParseVersion(DND_VERSION, version)) {
    menu_.version = FormatVersion(version);
    if (version.dirty) {
      menu_.version += " (developer build)";
    }
  } else {
    menu_.version = DND_VERSION;
  }
  menu_.protocol = kProtocolVersion;
}

App::~App() noexcept {
  // Shutdown пишет партию и может не найти память: деструктор не бросает.
  try {
    Shutdown();
  } catch (...) {
    SDL_Log("shutdown failed");
  }
}

auto App::Initialize() -> bool {
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    SDL_Log("SDL_Init failed: %s", SDL_GetError());
    return false;
  }
  window_ = SDL_CreateWindow(std::string(strings::kWindowTitle).c_str(),
                             kWindowWidth, kWindowHeight, SDL_WINDOW_RESIZABLE);
  if (window_ == nullptr) {
    SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
    return false;
  }
  if (SDL_Surface* icon = LoadWindowIcon(); icon != nullptr) {
    SDL_SetWindowIcon(window_, icon);
    SDL_DestroySurface(icon);
  }
  renderer_ = CreateRenderer(window_, options_.gpu_ui);
  if (renderer_ == nullptr) {
    SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
    return false;
  }
  // SDF-шейдер скруглений живёт только на GPU-бэкенде: на d3d11 останутся
  // запечённые тайлы, и вид интерфейса не изменится.
  SetShapeShaderEnabled(InitShapeShader(renderer_));
  SDL_StartTextInput(window_);
  // Итерации по vsync; безопасно, если драйвер не поддерживает vsync.
  SDL_SetRenderVSync(renderer_, 1);
  ApplyUiScale();

  LoadFont();
  text_ = std::make_unique<TextRenderer>(renderer_, font_);
  if (!text_->Valid()) {
    SDL_Log("text renderer initialization failed: %s", SDL_GetError());
  }
  local_addresses_ = LocalIpv4Addresses();
  OpenSessionLog();

  // Контент читается обеими сторонами и редактором один раз на старте.
  // Ошибка файла не мешает столу: остаётся встроенный набор и предупреждение.
  ContentLibrary content = LoadContentLibrary(BaseDirectory());
  bestiary_ = std::move(content.monsters);
  weapons_ = std::move(content.weapons);
  armors_ = std::move(content.armors);
  spells_ = std::move(content.spells);
  bestiary_warning_ = std::move(content.warning);
  server_.SetEquipmentCatalog(weapons_, armors_);
  server_.SetSpellCatalog(spells_);
  if (!bestiary_warning_.empty()) {
    SDL_Log("content library: %s", bestiary_warning_.c_str());
  }

  // Проверка обновлений: developer build молчит, DND_UPDATE_MANIFEST — явный
  // отладочный обход, который разрешает весь цикл без нового релиза.
  Version current_version;
  const bool version_parsed = ParseVersion(DND_VERSION, current_version);
  const char* manifest_env = std::getenv("DND_UPDATE_MANIFEST");
  std::string manifest_override =
      manifest_env == nullptr ? std::string{} : std::string(manifest_env);
  const bool update_enabled =
      !options_.no_update_check && version_parsed &&
      (!current_version.dirty || !manifest_override.empty());
  SDL_Log("update service: enabled=%d, manifest override='%s'",
          update_enabled ? 1 : 0, manifest_override.c_str());
  update_state_.service_ = std::make_unique<UpdateService>(
      BaseDirectory(), current_version, kProtocolVersion, update_enabled,
      std::move(manifest_override));
  update_state_.service_->StartCheck();
  // Отказ по протоколу несёт и версию хоста, и последний релиз: клиент сразу
  // видит, поможет ли ему обновление.
  net_server_.SetMismatchInfoProvider(
      [this]() -> VersionMismatch { return MismatchInfo(); });

  RefreshCampaignLibrary();
  if (!LoadSelectedCampaign(LoadMode::kGame) && campaign_.scenes.empty()) {
    PrepareDefaultCampaign();
  }

  if (options_.start_editor) {
    StartEditor();
  } else if (options_.auto_start) {
    if (options_.mode == AppMode::kClient) {
      (void)StartClient();
    } else if (!StartHost()) {
      SDL_Log("host start failed: %s", menu_.status.c_str());
    }
  }
  // Меню стартует с фокусом на активной вкладке: Tab и Enter работают сразу,
  // игрок видит, с какого виджета идёт обход.
  if (!in_game_ && !in_editor_) {
    SetMenuFocus(static_cast<int>(menu_.tab));
  }
  return true;
}

auto App::Shutdown() -> void {
  // Последние секунды партии не должны пропасть при закрытии окна.
  if (in_game_ && options_.mode == AppMode::kHost && campaign_file_loaded_) {
    StoreActiveScene();
    RequestOverlaySave();
  }
  campaign_saver_.Flush();
  overlay_saver_.Flush();
  session_log_.Close();
  if (background_texture_ != nullptr) {
    SDL_DestroyTexture(background_texture_);
    background_texture_ = nullptr;
  }
  for (const auto& [name, texture] : portrait_textures_) {
    if (texture != nullptr) {
      SDL_DestroyTexture(texture);
    }
  }
  portrait_textures_.clear();
  text_.reset();
  if (font_ != nullptr) {
    TTF_CloseFont(font_);
    font_ = nullptr;
  }
  if (ttf_initialized_) {
    TTF_Quit();
    ttf_initialized_ = false;
  }
  // SDF-текстуры скруглений принадлежат рендереру: освобождаем до него.
  ReleaseShapeTextures();
  if (text_cursor_ != nullptr) {
    SDL_DestroyCursor(text_cursor_);
    text_cursor_ = nullptr;
  }
  if (arrow_cursor_ != nullptr) {
    SDL_DestroyCursor(arrow_cursor_);
    arrow_cursor_ = nullptr;
  }
  if (renderer_ != nullptr) {
    SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
  }
  if (window_ != nullptr) {
    SDL_DestroyWindow(window_);
    window_ = nullptr;
  }
}

auto App::StartHost() -> bool {
  std::uint16_t port = 0;
  if (!ParsePort(MenuFieldText(menu_, MenuField::kPort), port)) {
    menu_.status = "Некорректный порт";
    if (in_editor_) {
      editor_state_.status_.Set(menu_.status);
    }
    return false;
  }

  // Мир читается до открытия порта: битая партия не должна оставить хост.
  if (in_editor_) {
    // Редактор отдаёт игру из текущей карты, а кампания становится авторским
    // файлом: игра дальше пишет только оверлей.
    if (editor_state_.scene_ < campaign_.scenes.size()) {
      campaign_.scenes[editor_state_.scene_].snapshot =
          CleanTemplateSnapshot(scene_);
      campaign_.active = editor_state_.scene_;
    }
    RequestCampaignSave();
    if (!campaign_saver_.Flush()) {
      menu_.status = "Не удалось сохранить кампанию";
      editor_state_.status_.Set(menu_.status);
      return false;
    }
    campaign_file_loaded_ = true;
    base_campaign_ = campaign_;
    overlay_ = FreshOverlay(base_campaign_);
    party_error_ = false;
    party_mismatch_ = false;
    RefreshCampaignLibrary();
  } else {
    // Незаписанную партию не бросаем: старт хоста перечитывает диск, поэтому
    // сначала доводим запись до конца.
    if (overlay_write_failed_ && !SaveOverlay()) {
      return false;
    }
    const std::filesystem::path campaign_path =
        campaign_files_.empty() ? AssetPath("campaign.dndcamp")
                                : AssetPath(campaign_files_[campaign_index_]);
    if (!LoadSelectedCampaign(LoadMode::kGame)) {
      if (std::filesystem::exists(campaign_path)) {
        // Кампания или партия не прочитались: стол не стартует.
        if (menu_.status.empty()) {
          menu_.status = "Не удалось прочитать кампанию";
        }
        return false;
      }
      // Пустой слот: первый старт хоста один раз создаёт авторский файл.
      if (!WriteCampaign(campaign_, campaign_path)) {
        menu_.status =
            "Не удалось создать " + campaign_path.filename().string();
        return false;
      }
      campaign_file_loaded_ = true;
      base_campaign_ = campaign_;
      overlay_ = FreshOverlay(base_campaign_);
      party_error_ = false;
      party_mismatch_ = false;
      RefreshCampaignLibrary();
    }
    if (party_error_) {
      menu_.status = std::string(strings::kPartyReadFailed) +
                     OverlayFilePath().filename().string();
      return false;
    }
    if (party_mismatch_) {
      menu_.status = std::string(strings::kPartyMismatchBlocked);
      return false;
    }
  }

  if (campaign_.scenes.empty() || campaign_.active >= campaign_.scenes.size()) {
    menu_.status = "Кампания без сцен";
    return false;
  }
  if (!net_server_.Start(
          port, std::string(MenuFieldText(menu_, MenuField::kPassword)))) {
    menu_.status = "Не удалось открыть порт " + std::to_string(port);
    if (in_editor_) {
      editor_state_.status_.Set(menu_.status);
    }
    return false;
  }

  options_.mode = AppMode::kHost;
  options_.port = port;
  GameSnapshot start = campaign_.scenes[campaign_.active].snapshot;
  start.encounter = Encounter{};
  scene_ = start;
  server_.Reset(std::move(start));
  server_.ClearClaimHistory();
  ClearUndo();
  delete_token_.Clear();
  new_party_confirm_.Clear();
  in_game_ = true;
  in_editor_ = false;
  client_connecting_ = false;
  client_connected_ = false;
  menu_.busy = false;
  menu_.status.clear();
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  chat_.Close();
  chat_history_.Reset();
  help_active_ = false;
  log_scroll_.ToNewest();
  log_top_ = 0.0F;
  // Новая партия не должна начинаться с чужого разговора.
  view_.ClearLog();
  players_.clear();
  players_.emplace_back("DM (хост)");
  player_owners_.clear();
  player_owners_.emplace_back();
  local_addresses_ = LocalIpv4Addresses();
  view_.Reset(server_.DmSnapshot(), server_.FullFogState());
  CenterCamera();
  StoreActiveScene();
  SaveOverlay();
  SDL_Log("hosting on port %u", static_cast<unsigned>(port));
  return true;
}

auto App::StartClient() -> bool {
  std::uint16_t port = 0;
  if (!ParsePort(MenuFieldText(menu_, MenuField::kPort), port)) {
    menu_.status = "Некорректный порт";
    return false;
  }
  const std::string name(MenuFieldText(menu_, MenuField::kName));
  if (name.empty()) {
    menu_.status = "Введите имя игрока";
    return false;
  }

  const HostAddress address =
      SplitHostPort(MenuFieldText(menu_, MenuField::kAddress));
  const std::string host = address.host;
  if (address.has_port) {
    port = address.port;
  }
  if (host.empty()) {
    menu_.status = "Введите адрес хоста";
    return false;
  }

  if (!net_client_.Connect(
          host, port, name,
          std::string(MenuFieldText(menu_, MenuField::kPassword)))) {
    menu_.status = "Не удалось начать подключение";
    menu_.busy = false;
    client_connecting_ = false;
    return false;
  }

  options_.mode = AppMode::kClient;
  options_.connect_host = host;
  options_.port = port;
  options_.player_name = name;
  menu_.busy = true;
  menu_.status = "Подключение...";
  client_connecting_ = true;
  client_connected_ = false;
  claimed_once_ = false;
  in_game_ = false;
  update_state_.mismatch_.reset();
  help_active_ = false;
  log_scroll_.ToNewest();
  log_top_ = 0.0F;
  players_.clear();
  const auto now = std::chrono::steady_clock::now();
  next_reconnect_ = now + kReconnectDelay;
  connect_deadline_ = now + std::chrono::seconds(10);
  SDL_Log("connecting to %s:%u as '%s'", host.c_str(),
          static_cast<unsigned>(port), name.c_str());
  return true;
}

auto App::StartEditor() -> void {
  // Недописанную партию не бросаем: вход в редактор перечитывает диск.
  if (overlay_write_failed_ && !SaveOverlay()) {
    return;
  }
  in_editor_ = true;
  in_game_ = false;
  client_connecting_ = false;
  menu_.status.clear();
  // Редактор видит только авторский файл: партия с диска не подмешивается.
  (void)LoadSelectedCampaign(LoadMode::kEditor);
  editor_state_.status_.Clear();
  if (!menu_.status.empty()) {
    editor_state_.status_.Set(menu_.status);
  }
  editor_state_.delete_token_.Clear();
  editor_state_.drag_token_ = 0;
  CancelEditorTokenRename();
  CancelEditorBackgroundEdit();
  CloseSheet();
  editor_state_.panel_visible_ = true;
  // Редактор начинает с активной сцены кампании; F5 пишет именно её.
  if (campaign_.active < campaign_.scenes.size()) {
    editor_state_.scene_ = campaign_.active;
    scene_ = campaign_.scenes[editor_state_.scene_].snapshot;
    scene_.encounter = Encounter{};
  } else {
    editor_state_.scene_ = 0;
  }
  editor_state_.scenes_active_ = false;
  editor_state_.scenes_selected_ = editor_state_.scene_;
  editor_state_.scenes_status_.Clear();
  editor_state_.scene_edit_ = false;
  editor_state_.scene_edit_field_.edit.SetText(std::string_view{});
  editor_state_.scene_edit_field_.ClearComposition();
  editor_state_.scene_edit_field_.Blur();
  editor_state_.scene_edit_ignore_text_ = false;
  editor_state_.delete_scene_.Clear();
  EndEditorStroke();
  ClearUndo();
  selected_id_ = 0;
  dragging_ = false;
  drag_target_.reset();
  panning_ = false;
  chat_.Close();
  chat_history_.Reset();
  help_active_ = false;
  log_scroll_.ToNewest();
  log_top_ = 0.0F;
  CenterCamera();
}

auto App::SubmitMenu() -> void {
  if (menu_.busy) {
    return;
  }
  if (menu_.tab == MenuTab::kHost) {
    (void)StartHost();
  } else if (menu_.tab == MenuTab::kJoin) {
    (void)StartClient();
  } else {
    StartEditor();
  }
}

auto App::ExitToMenu() -> void {
  CloseExitDialog();
  const bool was_host = options_.mode == AppMode::kHost;
  bool party_saved = true;
  if (in_editor_) {
    campaign_saver_.Flush();
  }
  if (was_host) {
    if (in_game_) {
      // Партия — отдельный файл: кампания при выходе не меняется.
      StoreActiveScene();
      party_saved = SaveOverlay();
    }
    net_server_.Stop();
  } else {
    net_client_.Disconnect();
  }

  in_game_ = false;
  in_editor_ = false;
  client_connecting_ = false;
  client_connected_ = false;
  client_is_dm_ = false;
  claimed_once_ = false;
  menu_.tab = was_host ? MenuTab::kHost : MenuTab::kJoin;
  // Фокус возвращается на активную вкладку: в меню всегда есть виджет,
  // который заберёт Enter, а не пустой экран.
  menu_hovered_field_ = MenuField::kNone;
  SetMenuFocus(static_cast<int>(menu_.tab));
  menu_.busy = false;
  menu_.status.clear();
  if (!party_saved) {
    // Ошибка записи партии не должна исчезнуть вместе со старым статусом:
    // смена кампании и старт хоста ждут успешного повтора.
    menu_.status = std::string(strings::kPartySaveFailed);
  }

  chat_.Close();
  chat_history_.Reset();
  help_active_ = false;
  history_active_ = false;
  sheet_state_.active_ = false;
  bestiary_active_ = false;
  conditions_active_ = false;
  scenes_active_ = false;
  combat_active_ = false;
  aoe_mode_ = false;
  show_movement_range_ = false;
  measuring_ = false;
  measure_start_.reset();
  measure_end_.reset();
  dragging_ = false;
  drag_target_.reset();
  panning_ = false;
  selected_id_ = 0;
  log_scroll_.ToNewest();
  log_top_ = 0.0F;
  players_.clear();
  player_owners_.clear();
  ClearUndo();
  RefreshCampaignLibrary();
  // Партия не записалась: в памяти её свежая копия, перечитывать диск нельзя.
  if (party_saved) {
    if (!LoadSelectedCampaign(LoadMode::kGame) && campaign_.scenes.empty()) {
      PrepareDefaultCampaign();
    }
  }
  SDL_Log("returned to menu");
}

auto App::LoadFont() -> void {
  if (!TTF_Init()) {
    SDL_Log("TTF_Init failed: %s", SDL_GetError());
    return;
  }
  ttf_initialized_ = true;

  std::vector<std::filesystem::path> candidates;
  if (const char* base = SDL_GetBasePath()) {
    candidates.emplace_back(std::filesystem::path(base) /
                            "assets/fonts/DejaVuSans.ttf");
  }
  candidates.emplace_back("C:/Windows/Fonts/segoeui.ttf");
  candidates.emplace_back("C:/Windows/Fonts/arial.ttf");

  for (const std::filesystem::path& path : candidates) {
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
      continue;
    }
    font_ = TTF_OpenFont(path.string().c_str(), kFontSize);
    if (font_ != nullptr) {
      TTF_SetFontHinting(font_, TTF_HINTING_NORMAL);
      // У DejaVu тесная строка: обычный хинтинг делает выносные элементы
      // выше расчётной строки, и SDL_ttf обрезает их снизу (видно в release).
      // Небольшой запас строки сохраняет хинтинг и возвращает «у» и «р».
      TTF_SetFontLineSkip(font_, TTF_GetFontHeight(font_) + 2);
      return;
    }
  }
  SDL_Log("no usable font found; token labels are disabled");
}

auto App::Iterate() -> void {
  // Статусы панелей гаснут сами: подсказка возвращается через 3 секунды.
  const auto status_now = std::chrono::steady_clock::now();
  editor_state_.status_.Expire(status_now);
  editor_state_.scenes_status_.Expire(status_now);

  // Полосы прошлого кадра не должны ловить мышь: геометрию получают только
  // нарисованные панели.
  log_scrollbar_ = ScrollbarMetrics{};
  history_scrollbar_ = ScrollbarMetrics{};
  bestiary_scrollbar_ = ScrollbarMetrics{};
  spellbook_scrollbar_ = ScrollbarMetrics{};
  conditions_scrollbar_ = ScrollbarMetrics{};
  combat_scrollbar_ = ScrollbarMetrics{};
  scenes_scrollbar_ = ScrollbarMetrics{};
  editor_scenes_scrollbar_ = ScrollbarMetrics{};
  sheet_scrollbars_ = SheetEquipScrollbars{};
  sheet_page_scrollbar_ = ScrollbarMetrics{};
  token_scrollbar_ = ScrollbarMetrics{};
  players_scrollbar_ = ScrollbarMetrics{};
  token_panel_rect_ = SDL_FRect{};
  players_panel_rect_ = SDL_FRect{};

  if (text_ != nullptr) {
    text_->BeginFrame();
    // Бегущая строка в обрезанных строках живёт по курсору и времени кадра.
    text_->SetMouse(mouse_x_, mouse_y_, NowSeconds());
  }

  if (in_editor_) {
    // В редакторе полей меню нет: курсор — стрелка, кроме поля листа.
    UpdateTextCursor(sheet_state_.active_ &&
                     sheet_state_.hovered_field_.has_value() &&
                     SheetFieldEditable(*sheet_state_.hovered_field_));
    ClearBoard(renderer_);
    DrawBackground(scene_.map, scene_.background);
    DrawGrid(renderer_, scene_.map, camera_.cell_size, camera_.x, camera_.y);
    DrawTerrain(renderer_, scene_.map, camera_.cell_size, camera_.x, camera_.y);
    DrawCellProps(renderer_, scene_.map, camera_.cell_size, camera_.x,
                  camera_.y);
    const LightField editor_light =
        ComputeLightField(scene_.map, TokenLightSources(scene_.tokens));
    DrawLight(renderer_, scene_.map, LightView{.field = &editor_light},
              camera_.cell_size, camera_.x, camera_.y);
    std::vector<TokenArt> editor_art;
    editor_art.reserve(scene_.tokens.size());
    for (const Token& token : scene_.tokens) {
      editor_art.push_back(
          TokenArt{.portrait = PortraitTexture(token.portrait)});
    }
    DrawTokens(renderer_, scene_.tokens, camera_.cell_size, camera_.x,
               camera_.y, text_.get(), selected_id_, 0, &editor_art);
    if (editor_state_.panel_visible_) {
      const std::string map_name =
          editor_state_.scene_ < campaign_.scenes.size()
              ? campaign_.scenes[editor_state_.scene_].name
              : std::string{};
      std::string edit_label;
      TextFieldState* edit_field = nullptr;
      if (editor_state_.background_edit_) {
        edit_label = std::string(strings::kEditorBackgroundLabel);
        edit_field = &editor_state_.background_field_;
      } else if (editor_state_.token_edit_) {
        edit_label = std::string(strings::kEditorTokenNameLabel);
        edit_field = &editor_state_.token_edit_field_;
      }
      DrawEditorPanel(renderer_, text_.get(), scene_, editor_state_.brush_,
                      editor_state_.scene_, campaign_.scenes.size(), map_name,
                      editor_state_.status_.Text(), selected_id_, edit_label,
                      edit_field, editor_field_cache_, NowSeconds());
    }
    if (editor_state_.scenes_active_) {
      const std::string edit_label = editor_state_.scene_edit_
                                         ? std::string(strings::kSceneNameLabel)
                                         : std::string{};
      DrawScenesPanel(renderer_, text_.get(), campaign_.scenes,
                      campaign_.active, editor_state_.scenes_selected_,
                      editor_state_.scenes_first_row_, edit_label,
                      editor_state_.scene_edit_
                          ? &editor_state_.scene_edit_field_
                          : nullptr,
                      editor_scenes_field_cache_, NowSeconds(),
                      editor_state_.scenes_status_.Text(),
                      strings::kEditorScenesHint, &editor_scenes_scrollbar_);
    }
    if (editor_state_.inspector_active_) {
      DrawEditorInspector(
          renderer_, text_.get(),
          EditorInspectorView{.cell = editor_state_.inspector_cell_,
                              .fields = EditorInspectorFields(),
                              .active = editor_state_.inspector_field_});
    }
    if (bestiary_active_) {
      DrawBestiaryPanel(renderer_, text_.get(), bestiary_, bestiary_warning_,
                        bestiary_first_row_, &bestiary_scrollbar_);
    }
    DrawActiveSheet();
    SDL_RenderPresent(renderer_);
    return;
  }

  if (options_.mode == AppMode::kClient && (client_connecting_ || in_game_)) {
    PumpClient();
  } else if (in_game_) {
    PumpHost();
  }
  // Прогноз своего хода живёт, пока не придёт ответ; потерянный ответ не
  // должен оставлять токен на чужой клетке навсегда.
  view_.ExpirePendingMove(CurrentTimeSeconds());
  FollowActiveTurn();
  SyncLogScroll();
  FlushSessionLog();
  CheckAutosave();

  if (!in_game_) {
    menu_.scene_count = campaign_.scenes.size();
    menu_.scene_name = campaign_.active < campaign_.scenes.size()
                           ? campaign_.scenes[campaign_.active].name
                           : std::string{};
    menu_.campaign_count = campaign_files_.size();
    menu_.campaign_index = campaign_index_;
    menu_.campaign_file = campaign_files_.empty()
                              ? std::string{}
                              : campaign_files_[campaign_index_];
    const PartySummary party =
        SummarizeParty(overlay_, party_exists_, party_mismatch_);
    menu_.party_state = party.state;
    menu_.party_scenes = party.changed_scenes;
    // Диалог партии живёт только пока партия чужой версии: если состояние
    // сбросилось (приняли, начали новую, сменили кампанию), он закрывается.
    if (party_dialog_open_ && !party_mismatch_) {
      ClosePartyDialog();
    }
    // Вид кнопок и кольцо фокуса берутся из машин: синхронизация перед
    // отрисовкой подхватывает busy, ход загрузки обновления и диалог версий.
    SyncMenuButtons();
    DrawMenu(
        renderer_, text_.get(), menu_, menu_field_caches_, menu_hovered_field_,
        NowSeconds(), local_addresses_, MenuUpdateState(), MenuMismatchState(),
        party_dialog_open_ ? &party_dialog_state_ : nullptr, menu_buttons_);
    SDL_RenderPresent(renderer_);
    return;
  }

  // При перетаскивании выбранный токен рисуется на клетке под курсором;
  // сервер узнаёт о ходе только при отпускании кнопки. Токены вне текущей
  // зоны видимости не показываются вообще.
  std::vector<Token> shown;
  std::vector<TokenArt> art;
  for (const Token& token : view_.Tokens()) {
    if (!view_.Fog().IsVisible(token.cell)) {
      continue;
    }
    shown.push_back(token);
    art.push_back(TokenArt{.portrait = PortraitTexture(token.portrait)});
    if (dragging_ && token.id == selected_id_ && drag_target_.has_value()) {
      shown.back().cell = *drag_target_;
    } else if (const std::optional<Cell> pending =
                   view_.PendingMoveCell(token.id)) {
      // Свой ход уже отправлен, но ответ сервера ещё в пути.
      shown.back().cell = *pending;
    }
  }

  const bool is_dm = IsDm();
  // I-beam — только над полем ввода, которое можно нажать: поиск журнала,
  // поле листа или строка чата. Остальное в столе — стрелка.
  bool over_field = false;
  if (history_active_ && !in_editor_) {
    over_field = PointInside(LogHistorySearchBounds(renderer_, text_.get()),
                             mouse_x_, mouse_y_);
  } else if (sheet_state_.active_) {
    over_field = sheet_state_.hovered_field_.has_value() &&
                 SheetFieldEditable(*sheet_state_.hovered_field_);
  } else if (chat_.Active()) {
    over_field =
        PointInside(ChatInputBounds(renderer_, text_.get(), BottomHintText()),
                    mouse_x_, mouse_y_);
  }
  UpdateTextCursor(over_field);
  ClearBoard(renderer_);
  DrawBackground(view_.Map(), view_.Background());
  DrawGrid(renderer_, view_.Map(), camera_.cell_size, camera_.x, camera_.y);
  DrawTerrain(renderer_, view_.Map(), camera_.cell_size, camera_.x, camera_.y);
  DrawCellProps(renderer_, view_.Map(), camera_.cell_size, camera_.x,
                camera_.y);
  const Encounter& encounter = view_.EncounterState();
  if (show_movement_range_) {
    const Token* range_token = FindSelectedToken();
    if (range_token != nullptr) {
      const int budget = EffectiveSpeedCells(*range_token);
      int radius = budget;
      // Остаток хода показываем всем, кто играет по правилам игрока: игроку и
      // взятому DM-ом персонажу. Мастерским токенам DM доступен весь путь.
      if (encounter.active && FollowsPlayerRules(*range_token, is_dm)) {
        radius = RemainingMovementCells(*range_token);
      }
      // Монстры и NPC перекрывают путь, кроме недееспособных, персонажи —
      // нет; встать на занятую клетку всё равно нельзя, поэтому её не
      // показываем.
      std::vector<Cell> occupied;
      for (const Token& token : view_.Tokens()) {
        if (token.id != range_token->id) {
          occupied.push_back(token.cell);
        }
      }
      const std::vector<Cell> blockers =
          BlockingCells(view_.Tokens(), range_token->id);
      std::vector<Cell> reachable =
          ReachableCells(view_.Map(), range_token->cell, radius, blockers,
                         MovementProfileFor(*range_token));
      std::erase_if(reachable, [&occupied](Cell cell) -> bool {
        return std::ranges::find(occupied, cell) != occupied.end();
      });
      DrawMovementRange(renderer_, reachable, camera_.cell_size, camera_.x,
                        camera_.y);
    }
  }
  if (!client_is_dm_) {
    DrawLight(renderer_, view_.Map(), LightView{.fog = &view_.Fog()},
              camera_.cell_size, camera_.x, camera_.y);
    DrawFog(renderer_, view_.Fog(), camera_.cell_size, camera_.x, camera_.y);
    // Чёрная карта без единой видимой клетки — это туман, а не потеря карты.
    bool any_visible = false;
    for (int y = 0; y < view_.Fog().Height() && !any_visible; ++y) {
      for (int x = 0; x < view_.Fog().Width() && !any_visible; ++x) {
        any_visible = view_.Fog().IsVisible(Cell{.x = x, .y = y});
      }
    }
    if (!any_visible && text_ != nullptr) {
      int width = 0;
      int height = 0;
      if (RenderSize(renderer_, width, height)) {
        const SDL_FRect bounds{
            .x = 0.0F,
            .y = 0.0F,
            .w = static_cast<float>(width),
            .h = static_cast<float>(height) * 0.55F,
        };
        text_->DrawCentered(
            std::string(strings::kNoVisionHint), bounds,
            SDL_Color{.r = 0xd0, .g = 0xd0, .b = 0xd8, .a = 0xff});
      }
    }
  }
  // Шаблон области рисуем поверх тумана: он показывает заклинание, а не рельеф.
  if (view_.Aoe().shape != AoeShape::kNone) {
    DrawAoe(renderer_, AoeCells(view_.Map(), view_.Aoe()), camera_.cell_size,
            camera_.x, camera_.y);
  }
  const TokenId active_id =
      encounter.active && encounter.turn_index < encounter.order.size()
          ? encounter.order[encounter.turn_index]
          : 0;
  DrawTokens(renderer_, shown, camera_.cell_size, camera_.x, camera_.y,
             text_.get(), selected_id_, active_id, &art);
  const std::uint32_t now = CurrentTimeSeconds();
  view_.PrunePings(now);
  DrawPings(renderer_, view_.Pings(), now, camera_.cell_size, camera_.x,
            camera_.y, text_.get());
  if (measure_start_.has_value() && measure_end_.has_value()) {
    DrawRuler(renderer_, *measure_start_, *measure_end_, camera_.cell_size,
              camera_.x, camera_.y);
    const int dx = std::abs(measure_end_->x - measure_start_->x);
    const int dy = std::abs(measure_end_->y - measure_start_->y);
    const int cells = std::max(dx, dy);
    const float label_x =
        camera_.x +
        ((static_cast<float>(measure_start_->x + measure_end_->x) + 1.0F) *
         camera_.cell_size / 2.0F);
    const float label_y =
        camera_.y +
        ((static_cast<float>(measure_start_->y + measure_end_->y) + 1.0F) *
         camera_.cell_size / 2.0F);
    text_->Draw(
        FormatMeters(cells), label_x + 8.0F, label_y - 8.0F,
        SDL_Color{.r = 0xf5, .g = 0xe0, .b = 0x8c, .a = SDL_ALPHA_OPAQUE},
        120.0F);
  }
  if (encounter.active) {
    DrawInitiativePanel(renderer_, text_.get(), view_.Tokens(), encounter);
  }
  const bool is_client = options_.mode == AppMode::kClient;
  const Token* selected = FindSelectedToken();
  const bool can_claim = is_client && selected != nullptr &&
                         selected->kind == TokenKind::kPlayer &&
                         selected->owner.empty() && !PlayerHasCharacter() &&
                         !claimed_once_;
  // Остаток движения показываем тому, кто играет по правилам игрока: игроку и
  // взятому DM-ом персонажу. Остальные мастерские токены ходят свободно.
  const bool player_rules =
      selected != nullptr && FollowsPlayerRules(*selected, is_dm);
  MovementInfo movement = MovementInfo::kFree;
  if (is_dm && !player_rules) {
    movement = MovementInfo::kHidden;
  } else if (encounter.active) {
    movement = MovementInfo::kBudget;
  }
  const std::string bottom_hint = BottomHintText();
  const bool chat_hovered =
      chat_.Active() &&
      PointInside(ChatInputBounds(renderer_, text_.get(), bottom_hint),
                  mouse_x_, mouse_y_);
  // Граница панели лога известна до левых панелей: под неё они не заходят,
  // а переполненное содержимое листается полосой прокрутки.
  const float log_panel_top =
      LogPanelTop(renderer_, text_.get(), chat_.Active(), bottom_hint);
  const float row_height =
      (text_ != nullptr ? text_->LineHeight() : 16.0F) + 4.0F;
  // Место под список игроков держим в уме и для карточки токена, чтобы обе
  // панели уместились над чатом.
  const float players_natural_height =
      (static_cast<float>(
           std::min<std::size_t>(kPlayersPanelMaxRows, players_.size()) + 1) *
       row_height) +
      (2.0F * kPanelPadding);
  float token_max_height = 0.0F;
  if (log_panel_top > 0.0F) {
    token_max_height = log_panel_top - 12.0F - kTokenPanelY;
    if (!players_.empty()) {
      token_max_height -= players_natural_height + 12.0F;
    }
    token_max_height =
        std::max(token_max_height, row_height + (2.0F * kPanelPadding));
  }
  const float token_bottom = DrawTokenPanel(
      renderer_, text_.get(), selected, options_.player_name, is_client,
      can_claim, movement, encounter.active, server_.State().ActiveEffects(),
      token_max_height, token_scroll_, &token_scrollbar_);
  if (token_scrollbar_.visible) {
    token_scroll_ = std::min(token_scroll_, token_scrollbar_.max_offset);
  } else {
    token_scroll_ = 0;
  }
  if (token_bottom > 0.0F) {
    token_panel_rect_ = SDL_FRect{kTokenPanelX, kTokenPanelY, kTokenPanelWidth,
                                  token_bottom - kTokenPanelY};
  }
  const float players_y = token_bottom > 0.0F ? token_bottom + 12.0F : 280.0F;
  float players_max_height = 0.0F;
  if (log_panel_top > 0.0F) {
    players_max_height = std::max(log_panel_top - 12.0F - players_y,
                                  row_height + (2.0F * kPanelPadding));
  }
  const float players_bottom = DrawPlayersPanel(
      renderer_, text_.get(), players_, players_y, players_first_row_,
      players_max_height, &players_scrollbar_);
  if (players_scrollbar_.visible) {
    players_first_row_ =
        std::min(players_first_row_, players_scrollbar_.max_offset);
  } else {
    players_first_row_ = 0;
  }
  if (players_bottom > players_y) {
    players_panel_rect_ =
        SDL_FRect{kPlayersPanelX, players_y, kPlayersPanelWidth,
                  players_bottom - players_y};
  }
  if (dragging_ && drag_target_.has_value()) {
    DrawCellHighlight(renderer_, *drag_target_, camera_.cell_size, camera_.x,
                      camera_.y);
  }
  log_top_ =
      DrawLogPanel(renderer_, text_.get(), view_.Log(), chat_.Active(),
                   &chat_.Field(), chat_field_cache_, NowSeconds(), bottom_hint,
                   log_scroll_.Offset(), chat_hovered, &log_scrollbar_);
  if (chat_.Active() && chat_suggest_.Open()) {
    DrawChatSuggestPanel(renderer_, text_.get(), ChatSuggestView(),
                         chat_suggest_.Selected(), chat_suggest_.FirstRow(),
                         ChatInputTop(renderer_, text_.get(), bottom_hint),
                         &chat_suggest_scrollbar_);
  }
  DrawActiveSheet();
  if (spellbook_active_) {
    DrawSpellbookPanel(renderer_, text_.get(), SpellbookEntries(),
                       spellbook_slot_level_, spellbook_selected_,
                       spellbook_first_row_, &spellbook_scrollbar_);
  }
  if (bestiary_active_) {
    DrawBestiaryPanel(renderer_, text_.get(), bestiary_, bestiary_warning_,
                      bestiary_first_row_, &bestiary_scrollbar_);
  }
  if (scenes_active_) {
    DrawScenesPanel(renderer_, text_.get(), campaign_.scenes, campaign_.active,
                    scenes_selected_, scenes_first_row_, {}, nullptr,
                    scenes_field_cache_, NowSeconds(), {}, strings::kScenesHint,
                    &scenes_scrollbar_);
  }
  if (conditions_active_) {
    const Token* condition_token = nullptr;
    for (const Token& token : view_.Tokens()) {
      if (token.id == conditions_token_id_) {
        condition_token = &token;
        break;
      }
    }
    if (condition_token == nullptr) {
      CloseConditions();
    } else {
      DrawConditionsPanel(
          renderer_, text_.get(), *condition_token, view_.Tokens(),
          conditions_draft_, conditions_read_only_, conditions_selected_,
          conditions_first_row_, conditions_dc_edit_, &conditions_dc_field_,
          conditions_custom_edit_, &conditions_custom_field_,
          conditions_field_cache_, NowSeconds(), &conditions_scrollbar_);
    }
  }
  if (actions_active_) {
    const Token* action_token = nullptr;
    for (const Token& token : view_.Tokens()) {
      if (token.id == actions_token_id_) {
        action_token = &token;
        break;
      }
    }
    if (action_token == nullptr) {
      CloseActions();
    } else {
      const bool own_turn =
          !encounter.active || is_dm ||
          (encounter.turn_index < encounter.order.size() &&
           encounter.order[encounter.turn_index] == action_token->id);
      DrawActionsPanel(renderer_, text_.get(), *action_token, own_turn);
    }
  }
  if (combat_active_) {
    if (!encounter.active || view_.Tokens().empty()) {
      CloseCombat();
    } else {
      if (combat_selected_ >= view_.Tokens().size()) {
        combat_selected_ = view_.Tokens().size() - 1;
      }
      if (view_.Tokens().size() > kVisibleCombatRows) {
        combat_first_row_ = std::min(
            combat_first_row_, view_.Tokens().size() - kVisibleCombatRows);
      } else {
        combat_first_row_ = 0;
      }
      DrawCombatPanel(renderer_, text_.get(), view_.Tokens(), encounter,
                      combat_selected_, combat_first_row_, &combat_scrollbar_);
    }
  }
  if (history_active_) {
    // Окно могли увеличить или уменьшить, пока журнал открыт: страница
    // прокрутки должна совпадать с тем, сколько строк рисуется.
    history_scroll_.SetVisibleLines(
        LogHistoryVisibleRows(renderer_, text_.get()));
    history_scroll_.Scroll(0, history_matches_.size());
    const bool history_hovered = PointInside(
        LogHistorySearchBounds(renderer_, text_.get()), mouse_x_, mouse_y_);
    DrawLogHistoryPanel(renderer_, text_.get(), history_lines_,
                        history_matches_, history_query_field_,
                        history_field_cache_, NowSeconds(), history_hovered,
                        history_scroll_.Offset(), &history_scrollbar_);
  }
  // Клиент остаётся на последнем снапшоте, пока идёт переподключение; баннер
  // нужен, чтобы он не принял замороженный стол за настоящий.
  if (is_client && !client_connected_) {
    DrawConnectionBanner(renderer_, text_.get(), strings::kConnectionLost);
  } else {
    // Подмена exe возможна только из меню: во время партии DM видит, что
    // обновление ждёт выхода, и стол не теряется.
    const std::string update = SessionUpdateText();
    if (!update.empty()) {
      DrawConnectionBanner(renderer_, text_.get(), update);
    }
  }
  // Справка рисуется последней и перекрывает все остальные панели.
  if (help_active_) {
    DrawHelpPanel(renderer_, text_.get(), is_dm);
  }
  if (exit_confirm_active_) {
    DrawExitToMenuPanel(renderer_, text_.get(), options_.mode == AppMode::kHost,
                        exit_dialog_);
  }
  SDL_RenderPresent(renderer_);
}

}  // namespace dnd
