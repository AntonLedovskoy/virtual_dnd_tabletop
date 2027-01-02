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
constexpr int kMapWidth = 24;

constexpr int kMapHeight = 12;

constexpr std::chrono::seconds kReconnectDelay{2};

constexpr TokenId kHeroId = 1;

constexpr TokenId kGoblinId = 2;

constexpr TokenId kAllyId = 3;

constexpr std::array<std::uint32_t, 6> kTokenPalette{
    {
        0xC85046U,
        0x46A864U,
        0x507AC8U,
        0xC8A83CU,
        0x9C6CC8U,
        0x46B8B8U,
    },
};

constexpr std::size_t kAutoTokenColorCount = 4;
// Предел подписи броска с именем токена: совпадает с kMaxRollLabel
// в game_server.cpp.

constexpr std::size_t kMaxLabelBytes = 64;

// Следующий цвет палитры после текущего; токен без своего цвета начинает
// с автоматического цвета по id.
}  // namespace

#include "app/app_text.h"

auto App::SendCommand(const Command& command) -> void {
  if (options_.mode == AppMode::kClient) {
    net_client_.SendCommand(command);
  } else {
    transport_.SubmitCommand(command);
  }
}

auto App::PumpHost() -> void {
  while (const std::optional<Command> command = transport_.NextCommand()) {
    const GameSnapshot before = server_.Snapshot();
    const CommandOutcome outcome = server_.HandleCommand(*command, "", true);
    // В историю отмены попадают только действия, меняющие мир, а не чат.
    const bool world_changed =
        std::ranges::any_of(outcome.events, [](const Event& event) -> bool {
          return !std::holds_alternative<LogLineAdded>(event);
        });
    if (outcome.accepted && world_changed) {
      PushUndo(before);
    }
    ApplyOutcome(0, outcome);
  }

  std::vector<PeerJoined> joined;
  std::vector<PeerCommand> commands;
  std::vector<PeerId> dropped;
  net_server_.Poll(joined, commands, dropped);

  for (const PeerId peer : dropped) {
    SDL_Log("peer %u disconnected", static_cast<unsigned>(peer));
  }
  for (const PeerJoined& peer : joined) {
    SDL_Log("peer %u '%s' joined", static_cast<unsigned>(peer.peer),
            peer.name.c_str());
    GameSnapshot client_snapshot = server_.ClientSnapshot(peer.name);
    FogSnapshot client_fog = server_.FogState(peer.name);
    int visible_cells = 0;
    for (const std::uint8_t cell : client_fog.visible) {
      visible_cells += cell != 0 ? 1 : 0;
    }
    SDL_Log("welcome to '%s': map %dx%d fog %dx%d visible %d tokens %d",
            peer.name.c_str(), client_snapshot.map.Width(),
            client_snapshot.map.Height(), client_fog.width, client_fog.height,
            visible_cells, static_cast<int>(client_snapshot.tokens.size()));
    net_server_.SendWelcome(peer.peer,
                            Welcome{
                                .snapshot = std::move(client_snapshot),
                                .fog = std::move(client_fog),
                                .is_dm = false,
                            });
    // Полный вид уже отправлен: дальше игрок получает только изменения.
    server_.MarkViewSent(peer.name);
  }
  for (const PeerCommand& peer_command : commands) {
    ApplyOutcome(peer_command.peer,
                 server_.HandleCommand(peer_command.command,
                                       peer_command.player_name, false));
  }

  while (const std::optional<Event> event = transport_.NextEvent()) {
    view_.Apply(*event);
  }

  players_.clear();
  players_.emplace_back("DM (хост)");
  player_owners_.clear();
  player_owners_.emplace_back();
  for (const PeerInfo& peer : net_server_.Peers()) {
    players_.push_back(peer.name);
    player_owners_.push_back(peer.name);
  }
}

auto App::PumpClient() -> void {
  const auto now = std::chrono::steady_clock::now();
  if (!in_game_ && client_connecting_ && now >= connect_deadline_) {
    menu_.status = "Не удалось подключиться к хосту";
    menu_.busy = false;
    client_connecting_ = false;
    net_client_.Disconnect();
    return;
  }

  NetClientUpdate update;
  net_client_.Poll(update);

  if (update.welcome.has_value()) {
    const bool reconnected = in_game_ && !client_connected_;
    if (!reconnected) {
      // Вход за новый стол: подсказки прошлой игры остаются в журнале F3.
      view_.ClearLog();
    }
    view_.Reset(update.welcome->snapshot, update.welcome->fog);
    PruneStaleViewState();
    client_connected_ = true;
    client_is_dm_ = update.welcome->is_dm;
    client_connecting_ = false;
    in_game_ = true;
    menu_.busy = false;
    menu_.status.clear();
    update_state_.mismatch_.reset();
    if (!reconnected) {
      // Первый вход: сразу показываем свой персонаж или зону, где его можно
      // забрать, а не середину большой карты.
      CenterCameraOnFocus();
    }
    if (reconnected) {
      view_.AddLocalLine(std::string(strings::kConnectionRestored));
    }
    int visible_cells = 0;
    int explored_cells = 0;
    for (int y = 0; y < view_.Fog().Height(); ++y) {
      for (int x = 0; x < view_.Fog().Width(); ++x) {
        const Cell cell{.x = x, .y = y};
        visible_cells += view_.Fog().IsVisible(cell) ? 1 : 0;
        explored_cells += view_.Fog().IsExplored(cell) ? 1 : 0;
      }
    }
    SDL_Log(
        "joined host, world snapshot received: map %dx%d fog %dx%d "
        "visible %d explored %d tokens %d",
        view_.Map().Width(), view_.Map().Height(), view_.Fog().Width(),
        view_.Fog().Height(), visible_cells, explored_cells,
        static_cast<int>(view_.Tokens().size()));
  }
  for (const Event& event : update.events) {
    view_.Apply(event);
  }
  if (sheet_state_.active_ && sheet_state_.read_only_ &&
      (update.welcome.has_value() || !update.events.empty())) {
    if (const Token* token = SheetToken(); token != nullptr) {
      LoadSheetFields(*token);
    }
  }
  // Как только у игрока появился персонаж, выбор считается сделанным: даже
  // если DM потом снимет владельца, «забрать» больше не предлагаем.
  if (PlayerHasCharacter()) {
    claimed_once_ = true;
  }
  if (update.roster.has_value()) {
    UpdatePlayersFromRoster(*update.roster);
  }
  if (update.mismatch.has_value()) {
    update_state_.mismatch_ = *update.mismatch;
    // Диалог сам объясняет отказ: строка «Подключение...» под ним только
    // путает.
    menu_.status.clear();
    std::string latest = "нет";
    if (update.mismatch->latest_version.has_value()) {
      latest = FormatVersion(*update.mismatch->latest_version);
    }
    SDL_Log("host protocol %u (version %s), latest release %s",
            static_cast<unsigned>(update.mismatch->host_protocol),
            FormatVersion(update.mismatch->host_version).c_str(),
            latest.c_str());
  }
  if (update.reject.has_value()) {
    // Отклонённая команда могла быть своим ходом: показываем серверную клетку.
    view_.ClearPendingMove();
    if (in_game_ && net_client_.Welcomed()) {
      view_.AddLocalLine(std::string(strings::kRejected) + *update.reject);
    } else if (in_game_) {
      // Меню под диалогом версий показывать нечего: текст отказа не нужен.
      if (!update_state_.mismatch_.has_value()) {
        menu_.status = std::string(strings::kRejected) + *update.reject;
      }
      menu_.busy = false;
      client_connecting_ = false;
      in_game_ = false;
      net_client_.Disconnect();
    } else {
      if (!update_state_.mismatch_.has_value()) {
        menu_.status = std::string(strings::kRejected) + *update.reject;
      }
      menu_.busy = false;
      client_connecting_ = false;
      net_client_.Disconnect();
    }
    SDL_Log("host rejected request: %s", update.reject->c_str());
  }
  if (update.disconnected) {
    view_.ClearPendingMove();
    if (in_game_) {
      if (client_connected_) {
        SDL_Log("connection to host lost, reconnecting...");
        view_.AddLocalLine(std::string(strings::kConnectionLost));
      }
    } else {
      menu_.status = "Не удалось подключиться к хосту";
      menu_.busy = false;
      client_connecting_ = false;
    }
    client_connected_ = false;
  }

  if (in_game_ && !net_client_.Connected() && now >= next_reconnect_) {
    next_reconnect_ = now + kReconnectDelay;
    // Попытки подключения неблокирующие; успех определяется по приходу
    // Welcome, поэтому повторы не шумят.
    net_client_.Reconnect();
  }
}

auto App::BroadcastWorld() -> void {
  for (const PeerInfo& peer : net_server_.Peers()) {
    net_server_.SendEvent(peer.id,
                          ViewUpdated{
                              .snapshot = server_.ClientSnapshot(peer.name),
                              .fog = server_.FogState(peer.name),
                          });
    server_.MarkViewSent(peer.name);
  }
}

auto App::Announce(std::string text) -> void {
  const LogLineAdded event{
      .line =
          LogLine{
              .author = "DM",
              .text = std::move(text),
              .timestamp = CurrentTimeSeconds(),
          },
  };
  view_.Apply(event);
  net_server_.BroadcastEvent(event);
}

}  // namespace dnd
