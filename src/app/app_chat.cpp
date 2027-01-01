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
#include "core/chat_route.h"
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

namespace {

auto ChatNoticeText(ChatNotice notice) -> std::string_view {
  switch (notice) {
    case ChatNotice::kNone:
      return {};
    case ChatNotice::kMapEditorOnly:
      return strings::kMapEditorOnly;
    case ChatNotice::kKickDmOnly:
      return strings::kKickDmOnly;
    case ChatNotice::kScenesDmOnly:
      return strings::kScenesDmOnly;
    case ChatNotice::kScenesEditorOnly:
      return strings::kScenesEditorOnly;
    case ChatNotice::kAoeDmOnly:
      return strings::kAoeChatDmOnly;
    case ChatNotice::kSelectTokenForCommand:
      return strings::kSelectTokenForCommand;
    case ChatNotice::kMonsterOwnerDm:
      return strings::kMonsterOwnerDm;
    case ChatNotice::kRenameDmOnly:
      return strings::kRenameDmOnly;
    case ChatNotice::kDeathSaveZeroHp:
      return strings::kDeathSaveZeroHp;
    case ChatNotice::kStabilizeDmOnly:
      return strings::kStabilizeDmOnly;
    case ChatNotice::kStabilizeZeroHp:
      return strings::kStabilizeZeroHp;
    case ChatNotice::kRestDmOnly:
      return strings::kRestDmOnly;
    case ChatNotice::kFallDmOnly:
      return strings::kFallDmOnly;
    case ChatNotice::kTimeDmOnly:
      return strings::kTimeDmOnly;
    case ChatNotice::kRevealDmOnly:
      return strings::kRevealDmOnly;
    case ChatNotice::kRevealOffMap:
      return strings::kRevealOffMap;
    case ChatNotice::kXpDmOnly:
      return strings::kXpDmOnly;
    case ChatNotice::kCheckDmOnly:
      return strings::kCheckDmOnly;
    case ChatNotice::kInspirationDmOnly:
      return strings::kInspirationDmOnly;
  }
  return {};
}

}  // namespace

auto App::HandleChatHistoryKey(const SDL_KeyboardEvent& key) -> bool {
  if (key.key != SDLK_UP && key.key != SDLK_DOWN) {
    return false;
  }
  std::string line;
  const bool moved = key.key == SDLK_UP
                         ? chat_history_.Previous(chat_.Text(), line)
                         : chat_history_.Next(line);
  if (!moved) {
    return false;
  }
  chat_.Field().edit.SetText(line);
  chat_.Field().ClearComposition();
  chat_.Field().Touch(NowSeconds());
  return true;
}

auto App::RefreshChatSuggest() -> void {
  chat_suggest_.Update(chat_.Text(), IsDm());
}

auto App::SelectChatSuggestUnderCursor() -> void {
  if (!chat_.Active() || !chat_suggest_.Open() || renderer_ == nullptr ||
      text_ == nullptr) {
    return;
  }
  const std::vector<ChatSuggestEntry> entries = ChatSuggestView();
  const std::optional<std::size_t> row = ChatSuggestRowAt(
      renderer_, text_.get(), entries, chat_suggest_.FirstRow(),
      ChatInputTop(renderer_, text_.get(), BottomHintText()), mouse_x_,
      mouse_y_);
  // Курсор мимо строк (подсказка, рамка, поле) выбор не сбрасывает: он
  // остаётся там, куда его довели мышь, стрелки или колесо.
  if (row.has_value()) {
    chat_suggest_.Select(*row);
  }
}

auto App::ChatSuggestView() const -> std::vector<ChatSuggestEntry> {
  std::vector<ChatSuggestEntry> entries;
  const std::vector<std::size_t>& matches = chat_suggest_.Matches();
  entries.reserve(matches.size());
  for (const std::size_t index : matches) {
    const std::string_view name = ChatCommands()[index].name;
    entries.push_back(
        ChatSuggestEntry{.name = name, .purpose = ChatSuggestPurpose(name)});
  }
  return entries;
}

auto App::AcceptChatSuggest() -> bool {
  if (!chat_suggest_.Open()) {
    return false;
  }
  std::string subcommand;
  if (!chat_suggest_.Accept(subcommand)) {
    return false;
  }
  chat_.Field().edit.SetText(subcommand);
  chat_.Field().ClearComposition();
  chat_.Field().Touch(NowSeconds());
  chat_history_.Reset();
  RefreshChatSuggest();
  return true;
}

auto App::HandleChatSuggestClick(float x, float y) -> bool {
  if (!chat_suggest_.Open() || renderer_ == nullptr || text_ == nullptr) {
    return false;
  }
  const std::vector<ChatSuggestEntry> entries = ChatSuggestView();
  const std::optional<std::size_t> row = ChatSuggestRowAt(
      renderer_, text_.get(), entries, chat_suggest_.FirstRow(),
      ChatInputTop(renderer_, text_.get(), BottomHintText()), x, y);
  if (!row.has_value() || !chat_suggest_.Select(*row)) {
    return false;
  }
  return AcceptChatSuggest();
}

auto App::HandleChatMouseDown(float x, float y) -> void {
  if (chat_suggest_.Open()) {
    if (HandleChatSuggestClick(x, y)) {
      return;
    }
    // Строка не попалась: клик мимо панели подсказки закрывает список, как
    // Esc, и оставляет строку ввода активной. Клик внутри панели (подсказка
    // клавиш, поля вокруг строк) ничего не меняет.
    const SDL_FRect panel = ChatSuggestPanelBounds(
        renderer_, text_.get(), ChatSuggestView(), chat_suggest_.FirstRow(),
        ChatInputTop(renderer_, text_.get(), BottomHintText()));
    if (!PointInside(panel, x, y)) {
      chat_suggest_.Close();
    }
    return;
  }
  // Подсказка закрыта: клик мимо поля ввода закрывает чат, как Esc.
  const SDL_FRect field =
      ChatInputBounds(renderer_, text_.get(), BottomHintText());
  if (!PointInside(field, x, y)) {
    chat_.Close();
    chat_history_.Reset();
  }
}

auto App::HandleChatSuggestKey(const SDL_KeyboardEvent& key) -> bool {
  if (key.key == SDLK_UP) {
    return chat_suggest_.Move(-1);
  }
  if (key.key == SDLK_DOWN) {
    return chat_suggest_.Move(1);
  }
  return false;
}

auto App::SubmitChat() -> void {
  const std::string text = chat_.Take();
  if (text.empty()) {
    return;
  }
  // История помнит отправленное как есть, даже если команда не разобралась.
  chat_history_.Push(text);
  // Синтаксис разбирает ядро; маршрут проверяет роль, токен и клетку.
  const ChatCommand command = ParseChatCommand(text);
  if (command.error != ChatCommandError::kNone) {
    view_.AddLocalLine(std::string(ChatUsageText(command.error)));
    return;
  }

  const Token* token = FindSelectedToken();
  const Cell cursor = CellFromPixel(mouse_x_, mouse_y_);
  ChatRouteContext context;
  context.is_host = options_.mode == AppMode::kHost;
  context.is_dm = IsDm();
  context.has_token = token != nullptr;
  context.token_is_character =
      token != nullptr && token->kind == TokenKind::kPlayer;
  context.token_hp = token != nullptr ? token->hp : 0;
  context.cursor_on_map = view_.Map().Contains(cursor);
  context.token_id = token != nullptr ? token->id : 0;
  context.cursor = cursor;

  const ChatRoute route = RouteChat(command, context);
  switch (route.kind) {
    case ChatRouteKind::kNone:
      return;
    case ChatRouteKind::kMessage:
      view_.AddLocalLine(std::string(ChatNoticeText(route.notice)));
      return;
    case ChatRouteKind::kCommand:
      SendCommand(route.command);
      return;
    case ChatRouteKind::kClaim:
      ClaimSelectedToken();
      return;
    case ChatRouteKind::kPing:
      SubmitPing(cursor);
      return;
    case ChatRouteKind::kOpenScenes:
      OpenScenes();
      return;
    case ChatRouteKind::kSceneSwitch:
      SwitchSceneByName(command.text);
      return;
    case ChatRouteKind::kKick:
      if (net_server_.KickByName(command.text)) {
        view_.AddLocalLine("Игрок " + command.text + " исключён");
      } else {
        view_.AddLocalLine("Игрок " + command.text + " не найден");
      }
      return;
  }
}

}  // namespace dnd
