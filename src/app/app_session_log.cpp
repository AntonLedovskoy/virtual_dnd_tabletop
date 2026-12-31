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

auto App::ScrollLog(int lines) -> void {
  log_scroll_.Scroll(lines, view_.Log().size());
}

auto App::SyncLogScroll() -> void { log_scroll_.OnAppend(view_.Log().size()); }

auto App::HandleLogHistoryTextInput(const char* text) -> void {
  if (text == nullptr) {
    return;
  }
  const std::string before(history_query_field_.edit.Text());
  history_query_field_.edit.Insert(text);
  if (history_query_field_.edit.Text() == before) {
    return;
  }
  history_matches_ =
      SearchSessionLog(history_lines_, history_query_field_.edit.Text());
  history_scroll_.ToNewest();
}

auto App::HandleLogHistoryKeyDown(const SDL_KeyboardEvent& key) -> void {
  const int visible = LogHistoryVisibleRows(renderer_, text_.get());
  history_scroll_.SetVisibleLines(visible);
  switch (key.key) {
    case SDLK_ESCAPE:
      CloseLogHistory();
      return;
    case SDLK_UP:
      history_scroll_.Scroll(1, history_matches_.size());
      return;
    case SDLK_DOWN:
      history_scroll_.Scroll(-1, history_matches_.size());
      return;
    case SDLK_PAGEUP:
      history_scroll_.Scroll(visible, history_matches_.size());
      return;
    case SDLK_PAGEDOWN:
      history_scroll_.Scroll(-visible, history_matches_.size());
      return;
    case SDLK_HOME:
      history_scroll_.Scroll(static_cast<int>(history_matches_.size()),
                             history_matches_.size());
      return;
    case SDLK_END:
      history_scroll_.ToNewest();
      return;
    default:
      break;
  }
  // Правка запроса: каретка, Backspace/Delete, Ctrl+A/C/X/V и Ctrl+Z.
  const std::string before(history_query_field_.edit.Text());
  if (!HandleFieldKey(history_query_field_, key)) {
    return;
  }
  if (history_query_field_.edit.Text() != before) {
    history_matches_ =
        SearchSessionLog(history_lines_, history_query_field_.edit.Text());
    history_scroll_.ToNewest();
  }
}

auto App::OpenSessionLog() -> void {
  const std::string path = SessionLogPath().string();
  if (!session_log_.Open(path, CurrentTimeSeconds())) {
    SDL_Log("session log is unavailable: %s", path.c_str());
  }
}

auto App::FlushSessionLog() -> void {
  const std::uint64_t appended = view_.AppendedLogLines();
  if (!session_log_.IsOpen()) {
    log_written_ = static_cast<std::size_t>(appended);
    return;
  }
  // Буфер ограничен, поэтому пишем не больше, чем в нём лежит.
  const std::size_t pending = std::min<std::size_t>(
      static_cast<std::size_t>(appended - log_written_), view_.Log().size());
  const std::size_t first = view_.Log().size() - pending;
  for (std::size_t i = first; i < view_.Log().size(); ++i) {
    session_log_.Append(view_.Log()[i]);
  }
  log_written_ = static_cast<std::size_t>(appended);
  session_log_.Flush();
}

}  // namespace dnd
