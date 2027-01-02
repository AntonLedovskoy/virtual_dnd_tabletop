#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "core/abilities.h"
#include "core/aoe.h"
#include "core/attack.h"
#include "core/autosave.h"
#include "core/bestiary.h"
#include "core/camera.h"
#include "core/campaign.h"
#include "core/campaign_io.h"
#include "core/campaign_save.h"
#include "core/chacha20.h"
#include "core/chat_command.h"
#include "core/chat_input.h"
#include "core/chat_suggest.h"
#include "core/client_view.h"
#include "core/conditions.h"
#include "core/content_library.h"
#include "core/content_parser.h"
#include "core/delete_confirm.h"
#include "core/dice.h"
#include "core/editor_paint.h"
#include "core/editor_token.h"
#include "core/equipment_catalog.h"
#include "core/game_server.h"
#include "core/game_state.h"
#include "core/grid_map.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/local_transport.h"
#include "core/log_history.h"
#include "core/log_scroll.h"
#include "core/menu_model.h"
#include "core/monster_catalog.h"
#include "core/movement.h"
#include "core/navigation.h"
#include "core/overlay.h"
#include "core/overlay_io.h"
#include "core/overlay_save.h"
#include "core/ownership.h"
#include "core/password.h"
#include "core/player_name.h"
#include "core/scene_io.h"
#include "core/scrollbar.h"
#include "core/serialization.h"
#include "core/session_crypto.h"
#include "core/session_log.h"
#include "core/sha256.h"
#include "core/sheet.h"
#include "core/skills.h"
#include "core/status_message.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "core/version.h"
#include "core/visibility.h"
#include "core/x25519.h"
#include "test_support.h"

namespace {
auto TestChatAndDice() -> void {
  const dnd::GridMap map(10, 10);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
          },
      .next_token_id = 2,
  };
  dnd::GameServer server(snapshot, 6, 7);

  const dnd::CommandOutcome say =
      server.HandleCommand(dnd::Say{.text = "hello"}, "alice", false);
  Expect(say.accepted, "chat is accepted");
  Expect(say.events.size() == 1 &&
             std::holds_alternative<dnd::LogLineAdded>(say.events.front()),
         "chat produces a log line");
  if (!say.events.empty() &&
      std::holds_alternative<dnd::LogLineAdded>(say.events.front())) {
    const auto& line = std::get<dnd::LogLineAdded>(say.events.front()).line;
    Expect(line.author == "alice", "chat keeps the author");
    Expect(line.text == "hello", "chat keeps the text");
    Expect(line.timestamp != 0, "chat carries a timestamp");
  }

  const dnd::CommandOutcome roll =
      server.HandleCommand(dnd::RollDice{.count = 2, .sides = 6}, "", true);
  Expect(roll.accepted, "dice roll is accepted");
  if (!roll.events.empty() &&
      std::holds_alternative<dnd::LogLineAdded>(roll.events.front())) {
    const auto& line = std::get<dnd::LogLineAdded>(roll.events.front()).line;
    Expect(line.author == "DM", "DM rolls are signed as DM");
    Expect(line.text.find("2d6") != std::string::npos,
           "dice line mentions the notation");
    Expect(line.text.find('=') != std::string::npos,
           "dice line contains the total");
    Expect(line.timestamp != 0, "dice roll carries a timestamp");
  }

  const dnd::CommandOutcome expression_roll = server.HandleCommand(
      dnd::RollExpression{.expression = "adv d20+5", .label = "Атака"}, "alice",
      false);
  Expect(expression_roll.accepted, "roll expression is accepted");
  if (!expression_roll.events.empty() &&
      std::holds_alternative<dnd::LogLineAdded>(
          expression_roll.events.front())) {
    const auto& line =
        std::get<dnd::LogLineAdded>(expression_roll.events.front()).line;
    Expect(line.text.find("Атака") != std::string::npos,
           "roll label is included");
    Expect(line.text.find("adv d20+5") != std::string::npos,
           "roll expression is included");
  }
  Expect(!server
              .HandleCommand(dnd::RollExpression{.expression = "adv 2d6"},
                             "alice", false)
              .accepted,
         "invalid advantage expression is rejected");
  Expect(!server
              .HandleCommand(dnd::RollExpression{.expression = "nonsense"},
                             "alice", false)
              .accepted,
         "invalid expression is rejected");

  Expect(
      !server
           .HandleCommand(dnd::RollDice{.count = 0, .sides = 6}, "alice", false)
           .accepted,
      "zero dice are rejected");
  Expect(
      !server
           .HandleCommand(dnd::RollDice{.count = 1, .sides = 1}, "alice", false)
           .accepted,
      "one-sided dice are rejected");
  Expect(!server.HandleCommand(dnd::Say{.text = ""}, "alice", false).accepted,
         "empty chat is rejected");

  dnd::ClientView view;
  for (const dnd::Event& event : say.events) {
    view.Apply(event);
  }
  Expect(view.Log().size() == 1, "client view stores log lines");
  Expect(view.AppendedLogLines() == 1, "client view counts stored lines");
  view.Apply(dnd::ViewUpdated{
      .snapshot = server.ClientSnapshot("alice"),
      .fog = server.FogState("alice"),
  });
  Expect(view.Log().size() == 1, "view refresh keeps the log history");

  view.AddLocalLine("local only");
  Expect(view.Log().size() == 2 && view.Log().back().text == "local only" &&
             view.Log().back().author.empty() &&
             view.Log().back().timestamp != 0,
         "local feedback stays in the client log");
  Expect(view.AppendedLogLines() == 2,
         "local feedback is counted for the session log");

  view.ClearLog();
  Expect(view.Log().empty(), "a new party starts with an empty log");
  Expect(view.AppendedLogLines() == 2,
         "clearing the log keeps the session log counter");
  view.AddLocalLine("fresh party");
  Expect(view.Log().size() == 1 && view.Log().back().text == "fresh party",
         "the first line after clearing opens a new log");
  Expect(view.AppendedLogLines() == 3,
         "cleared lines are not counted twice for the session log");
}

auto TestChatCommandParsing() -> void {
  using dnd::ChatCommandError;
  using dnd::ChatCommandKind;
  const auto parse = [](std::string_view text) -> dnd::ChatCommand {
    return dnd::ParseChatCommand(text);
  };

  const dnd::ChatCommand say = parse("привет столу");
  Expect(say.kind == ChatCommandKind::kSay, "plain text stays chat");
  Expect(say.error == ChatCommandError::kNone, "plain text parses cleanly");
  Expect(say.text == "привет столу", "plain text is kept");
  Expect(parse("/неизвестно").kind == ChatCommandKind::kSay,
         "unknown slash command stays chat");

  // /roll
  const dnd::ChatCommand roll = parse("/roll adv d20+5");
  Expect(roll.kind == ChatCommandKind::kRoll, "/roll is a roll");
  Expect(roll.text == "adv d20+5", "/roll keeps the expression");
  Expect(parse("/roll 2d6+3").error == ChatCommandError::kNone,
         "/roll accepts plain dice");
  Expect(parse("/roll чушь").error == ChatCommandError::kBadRoll,
         "/roll rejects a broken expression");
  Expect(parse("/roll").error == ChatCommandError::kBadRoll,
         "/roll without an expression is an error");

  // /kick
  const dnd::ChatCommand kick = parse("/kick bob");
  Expect(kick.kind == ChatCommandKind::kKick, "/kick is recognized");
  Expect(kick.text == "bob", "/kick keeps the player name");
  Expect(parse("/kick ").error == ChatCommandError::kBadKick,
         "/kick without a name is an error");

  // /owner
  const dnd::ChatCommand owner = parse("/owner bob");
  Expect(owner.kind == ChatCommandKind::kOwner, "/owner is recognized");
  Expect(owner.text == "bob", "/owner keeps the owner");
  const dnd::ChatCommand owner_clear = parse("/owner");
  Expect(owner_clear.kind == ChatCommandKind::kOwner &&
             owner_clear.text.empty() &&
             owner_clear.error == ChatCommandError::kNone,
         "/owner without a name clears ownership");

  // /scene
  Expect(parse("/scene").kind == ChatCommandKind::kSceneList,
         "/scene opens the list");
  Expect(parse("/scene new").kind == ChatCommandKind::kSceneNew,
         "/scene new copies the scene");
  const dnd::ChatCommand scene_rename = parse("/scene rename Старый Новый");
  Expect(scene_rename.kind == ChatCommandKind::kSceneRename,
         "/scene rename is recognized");
  Expect(scene_rename.text == " Старый Новый",
         "/scene rename keeps both names");
  const dnd::ChatCommand scene_switch = parse("/scene Пещера");
  Expect(scene_switch.kind == ChatCommandKind::kSceneSwitch,
         "/scene NAME switches");
  Expect(scene_switch.text == "Пещера", "/scene keeps the target name");

  // /rename
  const dnd::ChatCommand rename = parse("/rename Гоблин вожак");
  Expect(rename.kind == ChatCommandKind::kRename, "/rename is recognized");
  Expect(rename.text == "Гоблин вожак", "/rename keeps the spaces");
  Expect(parse("/rename ").error == ChatCommandError::kBadRename,
         "/rename without a name is an error");

  // /maxhp
  const dnd::ChatCommand max_hp = parse("/maxhp 24");
  Expect(max_hp.kind == ChatCommandKind::kMaxHp, "/maxhp is recognized");
  Expect(max_hp.value == 24, "/maxhp keeps the value");
  Expect(parse("/maxhp 0").error == ChatCommandError::kBadMaxHp,
         "/maxhp rejects zero");
  Expect(parse("/maxhp много").error == ChatCommandError::kBadMaxHp,
         "/maxhp rejects text");

  // /damage и /heal делят одну подсказку.
  const dnd::ChatCommand damage = parse("/damage 7");
  Expect(damage.kind == ChatCommandKind::kDamage && damage.value == 7,
         "/damage keeps the amount");
  const dnd::ChatCommand heal = parse("/heal 5");
  Expect(heal.kind == ChatCommandKind::kHeal && heal.value == 5,
         "/heal keeps the amount");
  Expect(parse("/damage -1").error == ChatCommandError::kBadDamage,
         "/damage rejects a negative amount");
  const dnd::ChatCommand typed_damage = parse("/damage 9 огонь");
  Expect(typed_damage.kind == ChatCommandKind::kDamage &&
             typed_damage.value == 9 &&
             typed_damage.damage_type == dnd::DamageType::kFire,
         "/damage keeps the damage type");
  Expect(parse("/damage 9 огонx").error == ChatCommandError::kBadDamage,
         "/damage rejects an unknown damage type");
  Expect(parse("/heal 0").error == ChatCommandError::kBadDamage,
         "/heal rejects zero");

  // /aoe
  const dnd::ChatCommand aoe = parse("/aoe 2d6 15");
  Expect(aoe.kind == ChatCommandKind::kAoe, "/aoe is recognized");
  Expect(aoe.text == "2d6" && aoe.save_dc == 15,
         "/aoe keeps the damage and the DC");
  const dnd::ChatCommand typed_aoe = parse("/aoe 2d6 15 холод");
  Expect(typed_aoe.text == "2d6" && typed_aoe.save_dc == 15 &&
             typed_aoe.damage_type == dnd::DamageType::kCold,
         "/aoe keeps the damage type");
  Expect(parse("/aoe 2d6").error == ChatCommandError::kBadAoe,
         "/aoe without a DC is an error");
  Expect(parse("/aoe 2d6 200").error == ChatCommandError::kBadAoe,
         "/aoe rejects an impossible DC");

  // /portrait
  const dnd::ChatCommand portrait = parse("/portrait hero.png");
  Expect(portrait.kind == ChatCommandKind::kPortrait,
         "/portrait is recognized");
  Expect(portrait.text == "hero.png", "/portrait keeps the file name");
  const dnd::ChatCommand portrait_off = parse("/portrait off");
  Expect(portrait_off.kind == ChatCommandKind::kPortrait &&
             portrait_off.text.empty(),
         "/portrait off clears the picture");
  Expect(
      parse("/portrait ../secret.png").error == ChatCommandError::kBadPortrait,
      "/portrait rejects a path");

  // /map
  Expect(parse("/map off").kind == ChatCommandKind::kMapOff, "/map off clears");
  const dnd::ChatCommand opacity = parse("/map opacity 60");
  Expect(opacity.kind == ChatCommandKind::kMapOpacity && opacity.value == 60,
         "/map opacity keeps the value");
  const dnd::ChatCommand scale = parse("/map scale 150");
  Expect(scale.kind == ChatCommandKind::kMapScale && scale.value == 150,
         "/map scale keeps the value");
  const dnd::ChatCommand image = parse("/map cave.png");
  Expect(image.kind == ChatCommandKind::kMapImage && image.text == "cave.png",
         "/map keeps the file name");
  Expect(parse("/map ../../cave.png").error == ChatCommandError::kBadMap,
         "/map rejects a path");
  Expect(parse("/map opacity 300").error == ChatCommandError::kBadMap,
         "/map rejects an impossible opacity");
  Expect(parse("/map").error == ChatCommandError::kBadMap,
         "/map without arguments is an error");

  // /reveal
  Expect(parse("/reveal").kind == ChatCommandKind::kReveal,
         "/reveal opens the area under the cursor");
  Expect(parse("/reveal off").kind == ChatCommandKind::kRevealOff,
         "/reveal off clears manual reveals");
  Expect(parse("/unreveal").kind == ChatCommandKind::kUnreveal,
         "/unreveal closes the area under the cursor");
  Expect(parse("/unreveal всё").error == ChatCommandError::kBadReveal,
         "/unreveal rejects unknown arguments");
  Expect(parse("/reveal всё").error == ChatCommandError::kBadReveal,
         "/reveal rejects unknown arguments");

  // /xp
  const dnd::ChatCommand xp = parse("/xp 300");
  Expect(xp.kind == ChatCommandKind::kXp && xp.value == 300 && !xp.party,
         "/xp keeps the amount for one character");
  const dnd::ChatCommand xp_party = parse("/xp 300 all");
  Expect(xp_party.kind == ChatCommandKind::kXp && xp_party.value == 300 &&
             xp_party.party,
         "/xp all awards the whole party");
  Expect(parse("/xp").error == ChatCommandError::kBadXp,
         "/xp without an amount is an error");
  Expect(parse("/xp 300 some").error == ChatCommandError::kBadXp,
         "/xp rejects an unknown target");
  Expect(parse("/xp -5").error == ChatCommandError::kBadXp,
         "/xp rejects negative experience");

  // Короткие флаги.
  Expect(parse("/claim").kind == ChatCommandKind::kClaim,
         "/claim is a command");
  Expect(parse("/ping").kind == ChatCommandKind::kPing, "/ping is a command");
  Expect(parse("/deathsave").kind == ChatCommandKind::kDeathSave,
         "/deathsave is a command");
  Expect(parse("/stabilize").kind == ChatCommandKind::kStabilize,
         "/stabilize is a command");
  const dnd::ChatCommand rest = parse("/rest");
  Expect(
      rest.kind == ChatCommandKind::kRest && !rest.long_rest && rest.value == 0,
      "/rest is a short rest that spends dice until full");
  const dnd::ChatCommand diced_rest = parse("/rest 2");
  Expect(diced_rest.kind == ChatCommandKind::kRest && diced_rest.value == 2,
         "/rest N limits the hit dice");
  Expect(parse("/rest 0").error == ChatCommandError::kBadRest,
         "/rest rejects zero dice");
  Expect(parse("/rest много").error == ChatCommandError::kBadRest,
         "/rest rejects text");
  const dnd::ChatCommand long_rest = parse("/longrest");
  Expect(long_rest.kind == ChatCommandKind::kRest && long_rest.long_rest,
         "/longrest is a long rest");
  Expect(parse("/longrest 2").error == ChatCommandError::kBadRest,
         "/longrest does not take a dice count");
  const dnd::ChatCommand fall = parse("/fall 30");
  Expect(fall.kind == ChatCommandKind::kFall && fall.value == 30,
         "/fall keeps the height");
  Expect(parse("/fall 0").error == ChatCommandError::kBadFall,
         "/fall rejects zero height");
  Expect(parse("/fall высоко").error == ChatCommandError::kBadFall,
         "/fall rejects text");

  // /light: метры, тусклый по умолчанию вдвое больше яркого.
  const dnd::ChatCommand torch = parse("/light 6");
  Expect(torch.kind == ChatCommandKind::kLight &&
             torch.light_bright_meters == 6 && torch.light_dim_meters == 12,
         "/light defaults the dim radius to twice the bright one");
  const dnd::ChatCommand lantern = parse("/light 6 15");
  Expect(lantern.light_bright_meters == 6 && lantern.light_dim_meters == 15,
         "/light keeps both radii");
  const dnd::ChatCommand no_light = parse("/light off");
  Expect(no_light.kind == ChatCommandKind::kLight &&
             no_light.light_bright_meters == 0 &&
             no_light.light_dim_meters == 0,
         "/light off turns the light off");
  Expect(parse("/light 0").error == ChatCommandError::kBadLight,
         "/light rejects zero");
  Expect(parse("/light 9 4").error == ChatCommandError::kBadLight,
         "/light rejects a dim radius smaller than the bright one");
  Expect(parse("/light").error == ChatCommandError::kBadLight,
         "/light without radii is an error");

  // /time: по умолчанию минуты, суффиксы s/m/h.
  const dnd::ChatCommand minutes = parse("/time 10");
  Expect(minutes.kind == ChatCommandKind::kTime && minutes.value == 600,
         "/time defaults to minutes");
  Expect(parse("/time 30s").value == 30, "/time accepts seconds");
  Expect(parse("/time 2h").value == 7200, "/time accepts hours");
  Expect(parse("/time").error == ChatCommandError::kBadTime,
         "/time without an interval is an error");
  Expect(parse("/time 10x").error == ChatCommandError::kBadTime,
         "/time rejects unknown suffixes");
  Expect(parse("/time 0").error == ChatCommandError::kBadTime,
         "/time rejects zero");

  // Снаряжение: id предмета и переключатели доспеха и щита.
  const dnd::ChatCommand equip = parse("/equip longsword");
  Expect(equip.kind == ChatCommandKind::kEquip && equip.text == "longsword",
         "/equip keeps the item id");
  Expect(parse("/unequip").kind == ChatCommandKind::kUnequip,
         "/unequip takes no arguments");
  Expect(parse("/equip").error == ChatCommandError::kBadEquip,
         "/equip without an id is an error");
  const dnd::ChatCommand unarmored = parse("/armor off");
  Expect(unarmored.kind == ChatCommandKind::kArmor && unarmored.text.empty(),
         "/armor off clears the armour");
  Expect(parse("/armor").error == ChatCommandError::kBadArmor,
         "/armor without an id or off is an error");
  const dnd::ChatCommand shield_on = parse("/shield on");
  Expect(shield_on.kind == ChatCommandKind::kShield && shield_on.shield,
         "/shield on raises the shield");
  Expect(parse("/shield").error == ChatCommandError::kBadShield,
         "/shield without on or off is an error");

  // Вдохновение героя: выдать или снять.
  const dnd::ChatCommand inspiration = parse("/inspiration");
  Expect(inspiration.kind == ChatCommandKind::kInspiration &&
             !inspiration.inspiration_off,
         "/inspiration grants heroic inspiration");
  const dnd::ChatCommand inspiration_off = parse("/inspiration off");
  Expect(inspiration_off.kind == ChatCommandKind::kInspiration &&
             inspiration_off.inspiration_off,
         "/inspiration off removes it");
  Expect(
      parse("/inspiration лишнее").error == ChatCommandError::kBadInspiration,
      "/inspiration rejects extra arguments");
}

auto TestSessionLog() -> void {
  const dnd::LogLine chat{
      .author = "alice",
      .text = "привет",
      .timestamp = 1763650000,
  };
  const std::string formatted = dnd::FormatSessionLogLine(chat);
  Expect(formatted.size() > 19 && formatted.front() == '[' &&
             formatted.find("] alice: привет\n") != std::string::npos,
         "session log line carries time, author and text");
  Expect(dnd::FormatSessionLogLine(dnd::LogLine{.text = "без времени"}) ==
             "без времени\n",
         "session log line without time stays plain");

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_session.log";
  std::filesystem::remove(path);
  {
    dnd::SessionLog log;
    Expect(log.Open(path.string(), 1763650000), "session log opens");
    Expect(log.IsOpen(), "session log reports the open file");
    log.Append(chat);
    log.Append(dnd::LogLine{.text = "вторая строка"});
    log.Flush();
    log.Close();
    Expect(!log.IsOpen(), "session log closes the file");
  }
  {
    // Повторный запуск дописывает, а не стирает прошлую сессию.
    dnd::SessionLog log;
    Expect(log.Open(path.string(), 1763651000), "session log reopens");
    log.Append(chat);
    log.Close();
  }
  std::ifstream in(path, std::ios::binary);
  const std::string content{std::istreambuf_iterator<char>(in),
                            std::istreambuf_iterator<char>()};
  Expect(content.find("=== сессия ") != std::string::npos,
         "session log marks its start");
  Expect(content.find("вторая строка\n") != std::string::npos,
         "session log stores system lines");
  std::size_t author_hits = 0;
  for (std::size_t at = content.find("alice: привет"); at != std::string::npos;
       at = content.find("alice: привет", at + 1)) {
    ++author_hits;
  }
  Expect(author_hits == 2, "session log appends to the previous file");
  in.close();
  std::filesystem::remove(path);

  dnd::SessionLog broken;
  Expect(!broken.Open((std::filesystem::temp_directory_path() /
                       "dnd_core_tests_no_such_dir" / "session.log")
                          .string(),
                      1763650000) &&
             !broken.IsOpen(),
         "unwritable session log reports failure");
}

auto TestSessionLogHistory() -> void {
  const std::string content =
      "\n=== сессия 2026-11-20 18:40:12 ===\n"
      "[2026-11-20 18:40:13] alice: привет\n"
      "[2026-11-20 18:40:14] bob: бросок d20\n"
      "без времени\n"
      "\n=== сессия 2026-11-21 10:00:00 ===\n"
      "[2026-11-21 10:00:01] DM: Огонь по площади\n";
  const std::vector<dnd::HistoryLine> lines =
      dnd::ParseSessionLog(content, 100);
  Expect(lines.size() == 6, "session history parses every non-empty line");
  Expect(lines[0].header && lines[0].time == "2026-11-20 18:40:12",
         "session history keeps the session header");
  Expect(lines[1].time == "2026-11-20 18:40:13" && lines[1].author == "alice" &&
             lines[1].text == "привет",
         "session history splits time and author");
  Expect(!lines[3].header && lines[3].author.empty() &&
             lines[3].text == "без времени",
         "session history keeps untimed system lines");
  Expect(lines[4].header && lines[5].author == "DM",
         "session history parses later sessions");

  std::vector<std::size_t> found = dnd::SearchSessionLog(lines, "ПРИВЕТ");
  Expect(found == std::vector<std::size_t>{0, 1},
         "search is case-insensitive and keeps the session header");
  found = dnd::SearchSessionLog(lines, "огонь");
  Expect(found == std::vector<std::size_t>{4, 5},
         "search finds a line from a past session");
  found = dnd::SearchSessionLog(lines, "d20");
  Expect(found == std::vector<std::size_t>{0, 2},
         "search skips sessions without matches");
  Expect(dnd::SearchSessionLog(lines, "abc").empty(),
         "search returns nothing for an absent word");
  Expect(dnd::SearchSessionLog(lines, "").size() == lines.size(),
         "empty search shows the whole journal");

  const std::vector<dnd::HistoryLine> tail = dnd::ParseSessionLog(content, 2);
  Expect(tail.size() == 2 && tail.back().text == "Огонь по площади",
         "history keeps only the requested tail");

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_history.log";
  {
    std::ofstream out(path, std::ios::binary);
    out << content;
  }
  const std::vector<dnd::HistoryLine> loaded =
      dnd::LoadSessionLog(path.string(), 100);
  Expect(loaded.size() == lines.size() && loaded[1].text == "привет",
         "history reader loads a session log file");
  Expect(dnd::LoadSessionLog(path.string() + ".missing", 100).empty(),
         "missing session log loads as empty");
  std::filesystem::remove(path);
}

auto TestPing() -> void {
  const dnd::GridMap map(10, 10);
  const dnd::GameSnapshot snapshot{.map = map, .next_token_id = 1};
  dnd::GameServer server(snapshot, 6, 7);

  const dnd::CommandOutcome ping =
      server.HandleCommand(dnd::PingAt{.cell = CellAt(3, 4)}, "alice", false);
  Expect(ping.accepted && ping.events.size() == 1 &&
             std::holds_alternative<dnd::PingMarker>(ping.events.front()),
         "ping is accepted and becomes a marker event");
  if (!ping.events.empty() &&
      std::holds_alternative<dnd::PingMarker>(ping.events.front())) {
    const auto& marker = std::get<dnd::PingMarker>(ping.events.front());
    Expect(marker.cell == CellAt(3, 4) && marker.author == "alice",
           "ping keeps the cell and the author");
    Expect(server.EventVisibleTo(ping.events.front(), "alice"),
           "ping is visible to every player");
  }
  Expect(
      !server.HandleCommand(dnd::PingAt{.cell = CellAt(10, 0)}, "alice", false)
           .accepted,
      "off-map ping is rejected");

  dnd::ClientView view;
  for (const dnd::Event& event : ping.events) {
    view.Apply(event);
  }
  Expect(view.Pings().size() == 1 &&
             view.Pings().front().cell == CellAt(3, 4) &&
             view.Pings().front().author == "alice",
         "client view stores the ping");
  const std::uint32_t created = view.Pings().front().created_at;
  view.PrunePings(created + dnd::kPingSeconds - 1);
  Expect(view.Pings().size() == 1, "fresh ping survives pruning");
  view.PrunePings(created + dnd::kPingSeconds);
  Expect(view.Pings().empty(), "expired ping is pruned");

  view.Apply(dnd::PingMarker{.cell = CellAt(2, 2), .author = "bob"});
  view.Apply(dnd::ViewUpdated{
      .snapshot = server.ClientSnapshot("alice"),
      .fog = server.FogState("alice"),
  });
  Expect(view.Pings().empty(), "world refresh clears pings");
}

auto TestMapBackground() -> void {
  Expect(dnd::IsSafeImageName("dungeon.png"), "a plain png name is safe");
  Expect(dnd::IsSafeImageName("Dungeon.JPG"),
         "extensions are case-insensitive");
  Expect(dnd::IsSafeImageName("map-1.jpeg"),
         "hyphens are allowed in image names");
  Expect(!dnd::IsSafeImageName(""), "an empty image name is unsafe");
  Expect(!dnd::IsSafeImageName("../secret.png"),
         "parent directory escapes are rejected");
  Expect(!dnd::IsSafeImageName("maps/dungeon.png"), "directories are rejected");
  Expect(!dnd::IsSafeImageName("C:\\dungeon.png"),
         "windows paths are rejected");
  Expect(!dnd::IsSafeImageName("dungeon.exe"),
         "unknown extensions are rejected");
  Expect(!dnd::IsSafeImageName(std::string(200, 'a') + ".png"),
         "overlong image names are rejected");

  Expect(dnd::IsValidMapBackground(dnd::MapBackground{}),
         "no image with default opacity and scale is valid");
  Expect(dnd::IsValidMapBackground(dnd::MapBackground{
             .image = "dungeon.png",
             .opacity = 40,
             .scale = 150,
         }),
         "a normal background is valid");
  Expect(!dnd::IsValidMapBackground(
             dnd::MapBackground{.image = "dungeon.png", .opacity = 101}),
         "opacity above 100 is rejected");
  Expect(!dnd::IsValidMapBackground(
             dnd::MapBackground{.image = "dungeon.png", .opacity = -1}),
         "negative opacity is rejected");
  Expect(!dnd::IsValidMapBackground(
             dnd::MapBackground{.image = "dungeon.png", .scale = 5}),
         "scale below the minimum is rejected");
  Expect(
      !dnd::IsValidMapBackground(dnd::MapBackground{.image = "../dungeon.png"}),
      "an unsafe image name makes the background invalid");

  // Директивы редактора повторяют хвост /map: тот же разбор и та же подложка.
  dnd::MapBackground edited;
  Expect(dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/map cave.png")) &&
             edited.image == "cave.png",
         "the editor applies an image name");
  Expect(
      dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/map opacity 60")) &&
          edited.opacity == 60 && edited.image == "cave.png",
      "the editor changes opacity and keeps the image");
  Expect(
      dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/map scale 150")) &&
          edited.scale == 150,
      "the editor changes scale");
  Expect(dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/map off")) &&
             edited.image.empty() && edited.opacity == 100 &&
             edited.scale == 100,
         "off resets the whole background");
  Expect(!dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/map ../x.png")),
         "an unsafe image is refused");
  Expect(!dnd::ApplyMapCommand(edited, dnd::ParseChatCommand("/roll d20")),
         "a non-map command changes nothing");

  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(8, 6),
      .next_token_id = 1,
  };
  dnd::GameServer server(snapshot, 6, 11);
  const dnd::MapBackground background{
      .image = "dungeon.png",
      .opacity = 45,
      .scale = 160,
  };

  const dnd::CommandOutcome player_change = server.HandleCommand(
      dnd::SetMapBackground{.background = background}, "alice", false);
  Expect(!player_change.accepted, "only the DM changes the map background");
  Expect(server.State().Background().image.empty(),
         "a rejected background does not change the world");

  const dnd::CommandOutcome dm_change = server.HandleCommand(
      dnd::SetMapBackground{.background = background}, "dm", true);
  Expect(dm_change.accepted, "the DM sets the map background");
  Expect(server.State().Background().image == "dungeon.png" &&
             server.State().Background().opacity == 45 &&
             server.State().Background().scale == 160,
         "the background is stored in the world");
  Expect(dm_change.events.size() == 1 &&
             std::holds_alternative<dnd::MapBackgroundUpdated>(
                 dm_change.events.front()),
         "setting the background emits an update event");
  if (!dm_change.events.empty() &&
      std::holds_alternative<dnd::MapBackgroundUpdated>(
          dm_change.events.front())) {
    Expect(server.EventVisibleTo(dm_change.events.front(), "alice"),
           "the background update reaches players");
    dnd::ClientView view;
    view.Apply(dm_change.events.front());
    Expect(view.Background().image == "dungeon.png" &&
               view.Background().opacity == 45 &&
               view.Background().scale == 160,
           "the client view keeps the background");
  }

  const dnd::CommandOutcome invalid = server.HandleCommand(
      dnd::SetMapBackground{
          .background =
              dnd::MapBackground{.image = "dungeon.png", .opacity = 200},
      },
      "dm", true);
  Expect(!invalid.accepted, "an out-of-range background is rejected");

  const dnd::CommandOutcome removed = server.HandleCommand(
      dnd::SetMapBackground{.background = dnd::MapBackground{}}, "dm", true);
  Expect(removed.accepted && server.State().Background().image.empty(),
         "an empty background removes the image");

  const dnd::Command command{dnd::SetMapBackground{.background = background}};
  const std::vector<std::uint8_t> bytes = dnd::EncodeCommand(command);
  const std::optional<dnd::Command> decoded =
      dnd::DecodeCommand(bytes.data(), bytes.size());
  Expect(
      decoded.has_value() &&
          std::holds_alternative<dnd::SetMapBackground>(*decoded) &&
          std::get<dnd::SetMapBackground>(*decoded).background.image ==
              "dungeon.png" &&
          std::get<dnd::SetMapBackground>(*decoded).background.opacity == 45 &&
          std::get<dnd::SetMapBackground>(*decoded).background.scale == 160,
      "map background command survives serialization");

  const dnd::Event event{dnd::MapBackgroundUpdated{.background = background}};
  const std::vector<std::uint8_t> event_bytes = dnd::EncodeEvent(event);
  const std::optional<dnd::Event> event_decoded =
      dnd::DecodeEvent(event_bytes.data(), event_bytes.size());
  Expect(
      event_decoded.has_value() &&
          std::holds_alternative<dnd::MapBackgroundUpdated>(*event_decoded) &&
          std::get<dnd::MapBackgroundUpdated>(*event_decoded)
                  .background.image == "dungeon.png" &&
          std::get<dnd::MapBackgroundUpdated>(*event_decoded)
                  .background.scale == 160,
      "map background event survives serialization");
}

auto TestTokenPortrait() -> void {
  const dnd::GameSnapshot snapshot{
      .map = dnd::GridMap(8, 8),
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .owner = "alice",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(1, 1),
              },
              dnd::Token{
                  .id = 2,
                  .name = "goblin",
                  .owner = "dm",
                  .kind = dnd::TokenKind::kMonster,
                  .cell = CellAt(2, 1),
              },
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 6, 13);

  const dnd::CommandOutcome owner_change = server.HandleCommand(
      dnd::SetTokenPortrait{.id = 1, .portrait = "hero.png"}, "alice", false);
  Expect(owner_change.accepted, "the owner sets a character portrait");
  Expect(owner_change.events.size() == 1 &&
             std::holds_alternative<dnd::TokenUpdated>(
                 owner_change.events.front()),
         "a portrait change updates the token");
  if (!owner_change.events.empty() &&
      std::holds_alternative<dnd::TokenUpdated>(owner_change.events.front())) {
    Expect(std::get<dnd::TokenUpdated>(owner_change.events.front())
                   .token.portrait == "hero.png",
           "the token keeps the portrait file name");
  }
  Expect(server.State().Tokens().front().portrait == "hero.png",
         "the world stores the portrait");

  const dnd::CommandOutcome stranger_change = server.HandleCommand(
      dnd::SetTokenPortrait{.id = 1, .portrait = "other.png"}, "bob", false);
  Expect(!stranger_change.accepted,
         "a stranger cannot change someone else's portrait");

  const dnd::CommandOutcome dm_change = server.HandleCommand(
      dnd::SetTokenPortrait{.id = 2, .portrait = "goblin.jpg"}, "dm", true);
  Expect(dm_change.accepted, "the DM changes any portrait");

  const dnd::CommandOutcome unsafe = server.HandleCommand(
      dnd::SetTokenPortrait{.id = 1, .portrait = "../secret.png"}, "dm", true);
  Expect(!unsafe.accepted, "an unsafe portrait name is rejected");

  const dnd::CommandOutcome cleared = server.HandleCommand(
      dnd::SetTokenPortrait{.id = 1, .portrait = ""}, "alice", false);
  Expect(cleared.accepted && server.State().Tokens().front().portrait.empty(),
         "an empty portrait clears the image");

  const dnd::Command command{
      dnd::SetTokenPortrait{.id = 1, .portrait = "hero.png"}};
  const std::vector<std::uint8_t> bytes = dnd::EncodeCommand(command);
  const std::optional<dnd::Command> decoded =
      dnd::DecodeCommand(bytes.data(), bytes.size());
  Expect(decoded.has_value() &&
             std::holds_alternative<dnd::SetTokenPortrait>(*decoded) &&
             std::get<dnd::SetTokenPortrait>(*decoded).id == 1 &&
             std::get<dnd::SetTokenPortrait>(*decoded).portrait == "hero.png",
         "portrait command survives serialization");

  const std::vector<std::uint8_t> unsafe_bytes{
      28,  1,   0,   0,   0,   13,  0,   0,   0,   '.', '.',
      '/', 's', 'e', 'c', 'r', 'e', 't', '.', 'p', 'n', 'g',
  };
  Expect(
      !dnd::DecodeCommand(unsafe_bytes.data(), unsafe_bytes.size()).has_value(),
      "an unsafe portrait is rejected by the decoder");
}

auto TestChatSuggest() -> void {
  const auto names = [](dnd::ChatSuggest& suggest) -> std::vector<std::string> {
    std::vector<std::string> result;
    for (const std::size_t index : suggest.Matches()) {
      result.emplace_back(dnd::ChatCommands()[index].name);
    }
    return result;
  };
  const auto contains = [](const std::vector<std::string>& list,
                           std::string_view name) -> bool {
    return std::ranges::find(list, name) != list.end();
  };

  // Без ведущего «/» подсказки нет.
  dnd::ChatSuggest suggest;
  suggest.Update("roll", true);
  Expect(!suggest.Open() && suggest.Matches().empty(),
         "suggest stays closed without a leading slash");
  suggest.Update("", true);
  Expect(!suggest.Open(), "an empty field has no suggestions");

  // «/» — весь список роли: DM видит и мастерские команды.
  suggest.Update("/", true);
  Expect(suggest.Open(), "a slash opens the command list");
  Expect(suggest.Matches().size() == dnd::ChatCommands().size(),
         "the DM sees every command");
  Expect(
      !suggest.Move(-1) || suggest.Selected() == suggest.Matches().size() - 1,
      "the up arrow wraps to the last row");

  // Игрок не видит DM-команд.
  suggest.Update("/", false);
  const std::vector<std::string> player_all = names(suggest);
  Expect(!contains(player_all, "/kick") && !contains(player_all, "/xp") &&
             !contains(player_all, "/scene") &&
             !contains(player_all, "/owner") && !contains(player_all, "/aoe"),
         "the player does not see DM commands");
  Expect(contains(player_all, "/roll") && contains(player_all, "/cast"),
         "the player sees their own commands");
  suggest.Update("/k", false);
  Expect(suggest.Matches().empty() && !suggest.Open(),
         "a DM command prefix yields nothing for a player");
  suggest.Update("/k", true);
  Expect(names(suggest) == std::vector<std::string>{"/kick"},
         "the same prefix finds the command for the DM");

  // Префикс в одну букву и несколько совпадений.
  suggest.Update("/r", true);
  const std::vector<std::string> r_commands = names(suggest);
  Expect(contains(r_commands, "/roll") && contains(r_commands, "/rename") &&
             contains(r_commands, "/rest") && contains(r_commands, "/reveal"),
         "one-letter prefix keeps every matching command");
  Expect(!contains(r_commands, "/light"), "a non-matching command is dropped");
  suggest.Update("/re", true);
  Expect(
      names(suggest) == std::vector<std::string>{"/rename", "/rest", "/reveal"},
      "a longer prefix narrows the list");
  suggest.Update("/roll", false);
  Expect(names(suggest) == std::vector<std::string>{"/roll"},
         "the full name matches only that command");
  suggest.Update("/zzz", false);
  Expect(suggest.Matches().empty() && !suggest.Open(),
         "no match closes the list");

  // Регистр не важен.
  suggest.Update("/RO", false);
  Expect(names(suggest) == std::vector<std::string>{"/roll"},
         "case does not matter in the prefix");

  // Enter подставляет команду: с пробелом для команд с аргументом.
  std::string accepted;
  suggest.Update("/ro", false);
  Expect(suggest.Accept(accepted) && accepted == "/roll ",
         "a command with arguments is inserted with a trailing space");
  Expect(!suggest.Open(), "accepting closes the list");
  suggest.Update("/roll ", false);
  Expect(!suggest.Open(), "the inserted text does not reopen the list");
  suggest.Update("/cl", false);
  Expect(suggest.Accept(accepted) && accepted == "/claim",
         "a command without arguments is inserted as is");

  // Esc закрывает до следующей правки текста.
  suggest.Update("/lo", true);
  Expect(suggest.Open(), "the list opens again on a new text");
  suggest.Close();
  Expect(!suggest.Open() && !suggest.Move(1),
         "Esc closes the list and releases the arrows");
  suggest.Update("/lo", true);
  Expect(!suggest.Open(), "the same text stays closed after Esc");

  // Выбор стрелками и окно прокрутки.
  suggest.Update("/", true);
  const std::size_t total = suggest.Matches().size();
  Expect(suggest.FirstRow() == 0, "the window starts at the first row");
  for (std::size_t i = 0; i < dnd::kChatSuggestVisibleRows; ++i) {
    suggest.Move(1);
  }
  Expect(suggest.Selected() == dnd::kChatSuggestVisibleRows &&
             suggest.FirstRow() == 1,
         "moving past the window scrolls it by one row");
  Expect(suggest.FirstRow() + dnd::kChatSuggestVisibleRows <= total,
         "the window stays inside the list");

  // Полоса прокрутки подсказки: длинный список виден окном с бегунком.
  suggest.Update("/", true);
  const std::size_t all = suggest.Matches().size();
  Expect(all > dnd::kChatSuggestVisibleRows,
         "the full command list is longer than the window");
  const dnd::ScrollbarMetrics long_bar = dnd::ComputeScrollbar(
      all, dnd::kChatSuggestVisibleRows, suggest.FirstRow(), 10.0F, 20.0F,
      dnd::kScrollbarWidth, 100.0F);
  Expect(long_bar.visible && long_bar.total == all &&
             long_bar.window == dnd::kChatSuggestVisibleRows &&
             long_bar.max_offset == all - dnd::kChatSuggestVisibleRows,
         "a long suggestion list gets a scrollbar");
  suggest.SetFirstRow(1);
  Expect(suggest.FirstRow() == 1 && suggest.Selected() >= suggest.FirstRow() &&
             suggest.Selected() <
                 suggest.FirstRow() + dnd::kChatSuggestVisibleRows,
         "the scrollbar offset moves the window and keeps the selection");
  suggest.Scroll(1);
  Expect(suggest.FirstRow() == 2, "the wheel moves the same window by one row");
  suggest.SetFirstRow(all * 2);
  Expect(suggest.FirstRow() == all - dnd::kChatSuggestVisibleRows,
         "the scrollbar offset stops at the last page");
  suggest.SetFirstRow(0);
  Expect(suggest.FirstRow() == 0, "the offset returns to the top");
  const dnd::ScrollbarMetrics short_bar =
      dnd::ComputeScrollbar(2, dnd::kChatSuggestVisibleRows, 0, 10.0F, 20.0F,
                            dnd::kScrollbarWidth, 100.0F);
  Expect(!short_bar.visible, "a short suggestion list draws no scrollbar");

  // Мышь: строка окна выбирается по индексу, окно следует за выбором.
  suggest.Update("/", true);
  Expect(
      suggest.Select(2) && suggest.Selected() == 2 && suggest.FirstRow() == 0,
      "selecting a visible row moves the selection only");
  Expect(suggest.Select(suggest.Matches().size() - 1) &&
             suggest.Selected() == suggest.Matches().size() - 1 &&
             suggest.FirstRow() ==
                 suggest.Matches().size() - dnd::kChatSuggestVisibleRows,
         "selecting the last row scrolls the window to it");
  Expect(!suggest.Select(suggest.Matches().size()) &&
             suggest.Selected() == suggest.Matches().size() - 1,
         "an index outside the list changes nothing");
  suggest.Close();
  Expect(!suggest.Select(0), "a closed suggestion list ignores selection");

  // Таблица имён по алфавиту: в этом же порядке идут строки подсказки.
  const std::span<const dnd::ChatCommandInfo> commands = dnd::ChatCommands();
  for (std::size_t i = 1; i < commands.size(); ++i) {
    Expect(commands[i - 1].name < commands[i].name,
           "the command table is sorted alphabetically");
  }
  // Полный список подсказки — та же алфавитная таблица.
  suggest.Update("/", true);
  Expect(names(suggest).size() >= 2 && names(suggest).front() == "/aoe" &&
             names(suggest).back() == "/xp",
         "the full suggestion list starts with /aoe and ends with /xp");

  // Таблица имён и разбор не расходятся: каждое имя узнаётся своим видом.
  for (const dnd::ChatCommandInfo& info : dnd::ChatCommands()) {
    const dnd::ChatCommand parsed = dnd::ParseChatCommand(info.name);
    Expect(parsed.kind == info.kind,
           "every listed command name parses to its listed kind");
    Expect(!dnd::ChatCommandName(info.kind).empty() ||
               dnd::ChatCommandName(info.kind, 1) == info.name,
           "every listed command name is reachable by its kind");
  }
  Expect(dnd::ChatCommandName(dnd::ChatCommandKind::kRest) == "/rest",
         "/rest is the primary name of rest");
  Expect(dnd::ChatCommandName(dnd::ChatCommandKind::kRest, 1) == "/longrest",
         "/longrest is the second name of rest");
  Expect(dnd::ChatCommandName(dnd::ChatCommandKind::kSay).empty(),
         "a kind without a name yields an empty name");
}

}  // namespace

auto RunChatTests() -> void {
  TestChatAndDice();
  TestChatCommandParsing();
  TestChatSuggest();
  TestSessionLog();
  TestSessionLogHistory();
  TestPing();
  TestMapBackground();
  TestTokenPortrait();
}
