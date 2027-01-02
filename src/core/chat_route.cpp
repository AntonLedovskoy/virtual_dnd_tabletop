#include "core/chat_route.h"

#include <string>
#include <utility>

#include "core/light.h"
#include "core/player_name.h"

namespace dnd {
namespace {

auto MessageRoute(ChatNotice notice) -> ChatRoute {
  ChatRoute route;
  route.kind = ChatRouteKind::kMessage;
  route.notice = notice;
  return route;
}

auto CommandRoute(Command command) -> ChatRoute {
  ChatRoute route;
  route.kind = ChatRouteKind::kCommand;
  route.command = std::move(command);
  return route;
}

auto SimpleRoute(ChatRouteKind kind) -> ChatRoute {
  ChatRoute route;
  route.kind = kind;
  return route;
}

}  // namespace

auto RouteChat(const ChatCommand& command, const ChatRouteContext& context)
    -> ChatRoute {
  switch (command.kind) {
    case ChatCommandKind::kSay:
      return CommandRoute(Say{.text = command.text});
    case ChatCommandKind::kRoll:
      return CommandRoute(RollExpression{.expression = command.text});
    case ChatCommandKind::kClaim:
      return SimpleRoute(ChatRouteKind::kClaim);
    case ChatCommandKind::kPing:
      return SimpleRoute(ChatRouteKind::kPing);
    case ChatCommandKind::kMapOff:
    case ChatCommandKind::kMapOpacity:
    case ChatCommandKind::kMapScale:
    case ChatCommandKind::kMapImage:
      // Подложка — авторская часть сцены: в игре её не меняют.
      return MessageRoute(ChatNotice::kMapEditorOnly);
    case ChatCommandKind::kKick:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kKickDmOnly);
      }
      return SimpleRoute(ChatRouteKind::kKick);
    case ChatCommandKind::kSceneList:
    case ChatCommandKind::kSceneNew:
    case ChatCommandKind::kSceneRename:
    case ChatCommandKind::kSceneSwitch:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kScenesDmOnly);
      }
      if (command.kind == ChatCommandKind::kSceneList) {
        return SimpleRoute(ChatRouteKind::kOpenScenes);
      }
      if (command.kind == ChatCommandKind::kSceneNew ||
          command.kind == ChatCommandKind::kSceneRename) {
        // В игре сцены только загружаются: структуру правит редактор карт.
        return MessageRoute(ChatNotice::kScenesEditorOnly);
      }
      return SimpleRoute(ChatRouteKind::kSceneSwitch);
    case ChatCommandKind::kAoe:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kAoeDmOnly);
      }
      return CommandRoute(AoeDamage{
          .expression = command.text,
          .save_dc = command.save_dc,
          .damage_type = command.damage_type,
      });
    case ChatCommandKind::kOwner:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      // Монстра нельзя освободить или отдать игроку: владелец всегда DM.
      if (!context.token_is_character &&
          !SamePlayerName(command.text, kDmOwner)) {
        return MessageRoute(ChatNotice::kMonsterOwnerDm);
      }
      return CommandRoute(
          SetTokenOwner{.id = context.token_id, .owner = command.text});
    case ChatCommandKind::kRename:
      if (!context.is_dm) {
        return MessageRoute(ChatNotice::kRenameDmOnly);
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          RenameToken{.id = context.token_id, .name = command.text});
    case ChatCommandKind::kPortrait:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          SetTokenPortrait{.id = context.token_id, .portrait = command.text});
    case ChatCommandKind::kMaxHp:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          SetTokenMaxHp{.id = context.token_id, .max_hp = command.value});
    case ChatCommandKind::kDamage:
    case ChatCommandKind::kHeal:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      if (command.kind == ChatCommandKind::kHeal) {
        return CommandRoute(
            HealToken{.id = context.token_id, .amount = command.value});
      }
      return CommandRoute(DamageToken{
          .id = context.token_id,
          .amount = command.value,
          .damage_type = command.damage_type,
      });
    case ChatCommandKind::kDeathSave:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      if (context.token_hp > 0) {
        return MessageRoute(ChatNotice::kDeathSaveZeroHp);
      }
      return CommandRoute(DeathSave{.id = context.token_id});
    case ChatCommandKind::kStabilize:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kStabilizeDmOnly);
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      if (context.token_hp > 0) {
        return MessageRoute(ChatNotice::kStabilizeZeroHp);
      }
      return CommandRoute(Stabilize{.id = context.token_id});
    case ChatCommandKind::kRest:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kRestDmOnly);
      }
      return CommandRoute(
          RestParty{.long_rest = command.long_rest, .hit_dice = command.value});
    case ChatCommandKind::kFall:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kFallDmOnly);
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          FallToken{.id = context.token_id, .feet = command.value});
    case ChatCommandKind::kTime:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kTimeDmOnly);
      }
      return CommandRoute(AdvanceTime{.seconds = command.value});
    case ChatCommandKind::kReveal:
    case ChatCommandKind::kUnreveal:
    case ChatCommandKind::kRevealOff:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kRevealDmOnly);
      }
      if (command.kind == ChatCommandKind::kRevealOff) {
        return CommandRoute(ClearRevealed{});
      }
      if (!context.cursor_on_map) {
        return MessageRoute(ChatNotice::kRevealOffMap);
      }
      if (command.kind == ChatCommandKind::kUnreveal) {
        return CommandRoute(
            HideArea{.cell = context.cursor, .radius = kRevealRadiusCells});
      }
      return CommandRoute(
          RevealArea{.cell = context.cursor, .radius = kRevealRadiusCells});
    case ChatCommandKind::kClass:
      return context.has_token
                 ? SimpleRoute(ChatRouteKind::kClass)
                 : MessageRoute(ChatNotice::kSelectTokenForCommand);
    case ChatCommandKind::kFeat:
    case ChatCommandKind::kSpecies:
    case ChatCommandKind::kSubclass:
    case ChatCommandKind::kBackground:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(Say{
          .text = "/choose " + std::to_string(context.token_id) + " " +
                  command.text,
      });
    case ChatCommandKind::kXp:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kXpDmOnly);
      }
      if (command.party) {
        return CommandRoute(AwardXp{.amount = command.value, .party = true});
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          AwardXp{.id = context.token_id, .amount = command.value});
    case ChatCommandKind::kLight:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(SetTokenLight{
          .id = context.token_id,
          .bright_cells = LightCellsFromMeters(command.light_bright_meters),
          .dim_cells = LightCellsFromMeters(command.light_dim_meters),
      });
    case ChatCommandKind::kCheck:
      if (!context.is_host) {
        return MessageRoute(ChatNotice::kCheckDmOnly);
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(SkillCheck{
          .id = context.token_id,
          .skill = command.skill,
          .dc = command.save_dc,
      });
    case ChatCommandKind::kEquip:
    case ChatCommandKind::kUnequip:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(EquipWeapon{
          .id = context.token_id,
          .item_id = command.kind == ChatCommandKind::kEquip ? command.text
                                                             : std::string{},
      });
    case ChatCommandKind::kArmor:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(SetArmor{
          .id = context.token_id,
          .item_id = command.text,
          .shield = false,
      });
    case ChatCommandKind::kShield:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(
          SetShield{.id = context.token_id, .on = command.shield});
    case ChatCommandKind::kCast:
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(CastSpell{
          .token = context.token_id,
          .spell_index = -1,
          .slot_level = command.cast_slot_level,
          .spell_id = command.cast_spell_id,
          .target = 0,
          .cell = context.cursor,
      });
    case ChatCommandKind::kInspiration:
      if (!context.is_dm) {
        return MessageRoute(ChatNotice::kInspirationDmOnly);
      }
      if (!context.has_token) {
        return MessageRoute(ChatNotice::kSelectTokenForCommand);
      }
      return CommandRoute(SetInspiration{
          .id = context.token_id,
          .on = !command.inspiration_off,
      });
  }
  return ChatRoute{};
}

}  // namespace dnd
