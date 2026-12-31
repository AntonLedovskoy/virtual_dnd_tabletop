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

auto App::SubmitChat() -> void {
  const std::string text = chat_.Take();
  if (text.empty()) {
    return;
  }
  // Синтаксис разбирает ядро; здесь остаются роль, выбранный токен и сцены.
  const ChatCommand command = ParseChatCommand(text);
  if (command.error != ChatCommandError::kNone) {
    view_.AddLocalLine(std::string(ChatUsageText(command.error)));
    return;
  }

  const Token* token = FindSelectedToken();
  switch (command.kind) {
    case ChatCommandKind::kSay:
      SendCommand(Say{.text = command.text});
      return;
    case ChatCommandKind::kRoll:
      SendCommand(RollExpression{.expression = command.text});
      return;
    case ChatCommandKind::kClaim:
      ClaimSelectedToken();
      return;
    case ChatCommandKind::kPing:
      SubmitPing(CellFromPixel(mouse_x_, mouse_y_));
      return;
    case ChatCommandKind::kMapOff:
    case ChatCommandKind::kMapOpacity:
    case ChatCommandKind::kMapScale:
    case ChatCommandKind::kMapImage:
      // Подложка — авторская часть сцены: в игре её не меняют.
      view_.AddLocalLine(std::string(strings::kMapEditorOnly));
      return;
    case ChatCommandKind::kKick:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kKickDmOnly));
        return;
      }
      if (net_server_.KickByName(command.text)) {
        view_.AddLocalLine("Игрок " + command.text + " исключён");
      } else {
        view_.AddLocalLine("Игрок " + command.text + " не найден");
      }
      return;
    case ChatCommandKind::kSceneList:
    case ChatCommandKind::kSceneNew:
    case ChatCommandKind::kSceneRename:
    case ChatCommandKind::kSceneSwitch:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kScenesDmOnly));
        return;
      }
      if (command.kind == ChatCommandKind::kSceneList) {
        OpenScenes();
      } else if (command.kind == ChatCommandKind::kSceneNew ||
                 command.kind == ChatCommandKind::kSceneRename) {
        // В игре сцены только загружаются: структуру правит редактор карт.
        view_.AddLocalLine(std::string(strings::kScenesEditorOnly));
      } else {
        SwitchSceneByName(command.text);
      }
      return;
    case ChatCommandKind::kAoe:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine("Урон по области наносит только DM");
        return;
      }
      SendCommand(AoeDamage{.expression = command.text,
                            .save_dc = command.save_dc,
                            .damage_type = command.damage_type});
      return;
    case ChatCommandKind::kOwner:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      // Монстра нельзя освободить или отдать игроку: владелец всегда DM.
      if (token->kind != TokenKind::kPlayer &&
          !SamePlayerName(command.text, kDmOwner)) {
        view_.AddLocalLine(std::string(strings::kMonsterOwnerDm));
        return;
      }
      SendCommand(SetTokenOwner{.id = token->id, .owner = command.text});
      return;
    case ChatCommandKind::kRename:
      if (!IsDm()) {
        view_.AddLocalLine(std::string(strings::kRenameDmOnly));
        return;
      }
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(RenameToken{.id = token->id, .name = command.text});
      return;
    case ChatCommandKind::kPortrait:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(SetTokenPortrait{.id = token->id, .portrait = command.text});
      return;
    case ChatCommandKind::kMaxHp:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(SetTokenMaxHp{.id = token->id, .max_hp = command.value});
      return;
    case ChatCommandKind::kDamage:
    case ChatCommandKind::kHeal:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      if (command.kind == ChatCommandKind::kHeal) {
        SendCommand(HealToken{.id = token->id, .amount = command.value});
      } else {
        SendCommand(DamageToken{.id = token->id,
                                .amount = command.value,
                                .damage_type = command.damage_type});
      }
      return;
    case ChatCommandKind::kDeathSave:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      if (token->hp > 0) {
        view_.AddLocalLine("Спасбросок от смерти нужен при 0 HP");
        return;
      }
      SendCommand(DeathSave{.id = token->id});
      return;
    case ChatCommandKind::kStabilize:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine("Стабилизирует только DM");
        return;
      }
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      if (token->hp > 0) {
        view_.AddLocalLine("Стабилизировать можно только при 0 HP");
        return;
      }
      SendCommand(Stabilize{.id = token->id});
      return;
    case ChatCommandKind::kRest:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine("Отдых объявляет только DM");
        return;
      }
      SendCommand(
          RestParty{.long_rest = command.long_rest, .hit_dice = command.value});
      return;
    case ChatCommandKind::kFall: {
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kFallDmOnly));
        return;
      }
      const Token* token = FindSelectedToken();
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(FallToken{.id = token->id, .feet = command.value});
      return;
    }
    case ChatCommandKind::kTime:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kTimeDmOnly));
        return;
      }
      SendCommand(AdvanceTime{.seconds = command.value});
      return;
    case ChatCommandKind::kReveal:
    case ChatCommandKind::kUnreveal:
    case ChatCommandKind::kRevealOff: {
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kRevealDmOnly));
        return;
      }
      if (command.kind == ChatCommandKind::kRevealOff) {
        SendCommand(ClearRevealed{});
        return;
      }
      const Cell reveal_cell = CellFromPixel(mouse_x_, mouse_y_);
      if (!view_.Map().Contains(reveal_cell)) {
        view_.AddLocalLine("Менять видимость можно только на клетках карты");
        return;
      }
      if (command.kind == ChatCommandKind::kUnreveal) {
        SendCommand(
            HideArea{.cell = reveal_cell, .radius = kRevealRadiusCells});
        return;
      }
      SendCommand(
          RevealArea{.cell = reveal_cell, .radius = kRevealRadiusCells});
      return;
    }
    case ChatCommandKind::kXp:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kXpDmOnly));
        return;
      }
      if (command.party) {
        SendCommand(AwardXp{.amount = command.value, .party = true});
        return;
      }
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(AwardXp{.id = token->id, .amount = command.value});
      return;
    case ChatCommandKind::kLight:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(SetTokenLight{
          .id = token->id,
          .bright_cells = LightCellsFromMeters(command.light_bright_meters),
          .dim_cells = LightCellsFromMeters(command.light_dim_meters)});
      return;
    case ChatCommandKind::kCheck:
      if (options_.mode != AppMode::kHost) {
        view_.AddLocalLine(std::string(strings::kCheckDmOnly));
        return;
      }
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(SkillCheck{
          .id = token->id, .skill = command.skill, .dc = command.save_dc});
      return;
    case ChatCommandKind::kEquip:
    case ChatCommandKind::kUnequip:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(EquipWeapon{.id = token->id,
                              .item_id = command.kind == ChatCommandKind::kEquip
                                             ? command.text
                                             : std::string{}});
      return;
    case ChatCommandKind::kArmor:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(
          SetArmor{.id = token->id, .item_id = command.text, .shield = false});
      return;
    case ChatCommandKind::kShield:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(SetShield{.id = token->id, .on = command.shield});
      return;
    case ChatCommandKind::kCast:
      if (token == nullptr) {
        view_.AddLocalLine(std::string(strings::kSelectTokenForCommand));
        return;
      }
      SendCommand(CastSpell{.token = token->id,
                            .spell_index = -1,
                            .slot_level = command.cast_slot_level,
                            .spell_id = command.cast_spell_id,
                            .target = 0,
                            .cell = CellFromPixel(mouse_x_, mouse_y_)});
      return;
  }
}

}  // namespace dnd
