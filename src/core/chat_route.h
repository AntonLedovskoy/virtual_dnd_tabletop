#pragma once

#include <cstdint>

#include "core/chat_command.h"
#include "core/command.h"

namespace dnd {

// Итог разбора команды чата в действие приложения: отправить команду
// серверу, показать пояснение, забрать токен, поставить метку, открыть
// список сцен, переключить сцену по имени или кикнуть игрока.
enum class ChatRouteKind : std::uint8_t {
  kNone = 0,
  kMessage,
  kCommand,
  kClass,
  kClaim,
  kPing,
  kOpenScenes,
  kSceneSwitch,
  kKick,
};

// Пояснение, которое приложение показывает локальной строкой лога. Тексты
// живут в src/app/strings.h: ядро не тянет строки интерфейса.
enum class ChatNotice : std::uint8_t {
  kNone = 0,
  kMapEditorOnly,
  kKickDmOnly,
  kScenesDmOnly,
  kScenesEditorOnly,
  kAoeDmOnly,
  kSelectTokenForCommand,
  kMonsterOwnerDm,
  kRenameDmOnly,
  kDeathSaveZeroHp,
  kStabilizeDmOnly,
  kStabilizeZeroHp,
  kRestDmOnly,
  kFallDmOnly,
  kTimeDmOnly,
  kRevealDmOnly,
  kRevealOffMap,
  kXpDmOnly,
  kCheckDmOnly,
  kInspirationDmOnly,
};

// Что известно приложению о столе в момент команды: роль, выбранный токен
// и клетка под курсором.
struct ChatRouteContext {
  bool is_host = false;
  bool is_dm = false;
  bool has_token = false;
  bool token_is_character = false;
  bool cursor_on_map = false;
  TokenId token_id = 0;
  int token_hp = 0;
  Cell cursor{};
};

struct ChatRoute {
  ChatRouteKind kind = ChatRouteKind::kNone;
  ChatNotice notice = ChatNotice::kNone;
  Command command;
};

// Разбирает команду в действие: роль, выбранный токен, клетка под курсором
// и границы карты проверяются здесь, без SDL и без состояния приложения.
[[nodiscard]] auto RouteChat(const ChatCommand& command,
                             const ChatRouteContext& context) -> ChatRoute;

}  // namespace dnd
