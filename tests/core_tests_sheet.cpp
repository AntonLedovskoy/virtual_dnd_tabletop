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
#include "core/serialization.h"
#include "core/session_crypto.h"
#include "core/session_log.h"
#include "core/sha256.h"
#include "core/sheet.h"
#include "core/sheet_layout.h"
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
auto TestSkills() -> void {
  using dnd::Skill;
  Expect(dnd::ParseSkill("Восприятие") == Skill::kPerception,
         "a Russian skill name is parsed");
  Expect(dnd::ParseSkill("STEALTH") == Skill::kStealth,
         "an English skill name is parsed without case");
  Expect(dnd::ParseSkill("уход за животными") == Skill::kAnimalHandling,
         "a two-word skill name is parsed");
  Expect(!dnd::ParseSkill("телепортация").has_value(),
         "an unknown skill name is rejected");
  Expect(dnd::SkillAbility(Skill::kAthletics) == dnd::Ability::kStrength,
         "Athletics belongs to Strength");
  Expect(dnd::SkillName(Skill::kMedicine) == "Медицина",
         "a skill has a Russian name");

  dnd::Token token;
  token.skill_bonus = 3;
  token.skill_proficiency =
      dnd::SkillBit(Skill::kPerception) | dnd::SkillBit(Skill::kAthletics);
  // Уровень 1 даёт бонус мастерства +2: владение прибавляется к основе.
  Expect(dnd::SkillCheckBonus(token, Skill::kPerception) == 5,
         "proficiency adds the proficiency bonus");
  Expect(dnd::SkillCheckBonus(token, Skill::kStealth) == 3,
         "an untrained skill keeps the sheet bonus");
  Expect(dnd::PassiveSkillScore(token, Skill::kPerception) == 15,
         "passive Perception is 10 plus the modifier");
  Expect(dnd::PassiveSkillScore(token, Skill::kPerception, true) == 10,
         "disadvantage lowers passive Perception by 5");
  token.conditions.emplace_back(std::string(dnd::kExhaustion));
  Expect(dnd::SkillCheckBonus(token, Skill::kPerception) == 3 &&
             dnd::PassiveSkillScore(token, Skill::kPerception) == 13,
         "exhaustion lowers checks and passive Perception");
  Expect(
      dnd::FormatSkillMask(token.skill_proficiency) == "Атлетика, Восприятие",
      "skill proficiency is printed in enum order");
  Expect(dnd::ParseSkillMask("восприятие, Атлетика") == token.skill_proficiency,
         "a proficiency list is parsed back");
  const std::optional<std::uint32_t> empty_mask = dnd::ParseSkillMask("");
  Expect(dnd::ParseSkillMask("—") == 0, "an em dash clears proficiencies");
  Expect(empty_mask.has_value() && empty_mask.value_or(1U) == 0,
         "an empty list clears proficiencies");
  Expect(!dnd::ParseSkillMask("Восприятие, ерунда").has_value(),
         "an unknown skill in the list is rejected");

  const dnd::ChatCommand check = dnd::ParseChatCommand("/check скрытность 18");
  Expect(check.kind == dnd::ChatCommandKind::kCheck &&
             check.skill == Skill::kStealth && check.save_dc == 18,
         "/check parses a skill and a DC");
  const dnd::ChatCommand default_dc =
      dnd::ParseChatCommand("/check уход за животными");
  Expect(default_dc.kind == dnd::ChatCommandKind::kCheck &&
             default_dc.skill == Skill::kAnimalHandling &&
             default_dc.save_dc == dnd::kDefaultSkillDc,
         "/check without a DC uses the default 15");
  Expect(dnd::ParseChatCommand("/check ерунда").error ==
             dnd::ChatCommandError::kBadCheck,
         "/check rejects an unknown skill");
}

auto TestAbilities() -> void {
  using dnd::Ability;
  Expect(dnd::AbilityModifier(1) == -5 && dnd::AbilityModifier(10) == 0 &&
             dnd::AbilityModifier(11) == 0 && dnd::AbilityModifier(15) == 2 &&
             dnd::AbilityModifier(30) == 10,
         "an ability modifier follows (score - 10) / 2");
  Expect(dnd::IsValidAbilityScore(1) && dnd::IsValidAbilityScore(30) &&
             !dnd::IsValidAbilityScore(0) && !dnd::IsValidAbilityScore(31),
         "ability scores are kept between 1 and 30");
  Expect(dnd::ParseAbility("Сила") == Ability::kStrength &&
             dnd::ParseAbility("DEX") == Ability::kDexterity &&
             dnd::ParseAbility("con") == Ability::kConstitution &&
             !dnd::ParseAbility("телепатия").has_value(),
         "ability names are parsed in both languages");
  Expect(dnd::AbilityName(Ability::kWisdom) == "Мудрость" &&
             dnd::AbilityShortName(Ability::kWisdom) == "МДР",
         "an ability has a full and a short Russian name");

  const std::uint32_t mask = dnd::AbilitySaveBit(Ability::kConstitution) |
                             dnd::AbilitySaveBit(Ability::kWisdom);
  Expect(dnd::FormatSaveMask(mask) == "Телосложение, Мудрость",
         "save proficiency is printed in enum order");
  Expect(dnd::ParseSaveMask("мудрость, Тел") == mask,
         "a save proficiency list is parsed back by short names");
  Expect(dnd::ParseSaveMask("") == 0 && dnd::ParseSaveMask("нет") == 0,
         "an empty save list clears proficiencies");
  Expect(!dnd::ParseSaveMask("Сила, ерунда").has_value(),
         "an unknown save proficiency is rejected");
  Expect(!dnd::IsValidSaveMask(0xFFU),
         "bits outside the six saves are rejected");

  dnd::Token token;
  token.ability_mode = true;
  token.abilities = dnd::AbilityScores{.strength = 16,
                                       .dexterity = 14,
                                       .constitution = 12,
                                       .intelligence = 8,
                                       .wisdom = 18,
                                       .charisma = 10};
  token.save_proficiency = dnd::AbilitySaveBit(Ability::kConstitution);
  token.skill_proficiency = dnd::SkillBit(dnd::Skill::kPerception);
  token.initiative_bonus = 1;
  token.xp = 0;
  Expect(dnd::SaveBonus(token, Ability::kConstitution) == 3 &&
             dnd::SaveBonus(token, Ability::kDexterity) == 2,
         "an ability save adds the modifier and proficiency");
  Expect(dnd::AbilityCheckBase(token, Ability::kStrength) == 3,
         "a check uses the ability modifier in ability mode");
  Expect(dnd::InitiativeBonus(token) == 3,
         "initiative is Dexterity plus the sheet correction");
  Expect(dnd::EffectiveConModifier(token) == 1,
         "Constitution comes from the score in ability mode");
  Expect(dnd::SpellSaveDc(token) == 8 + 2 - 1,
         "spell DC is 8 + proficiency + the spell ability");
  Expect(dnd::PassivePerception(token) == 16,
         "passive Perception uses Wisdom and proficiency");
  Expect(dnd::CarryCapacityPounds(token) == 15 * 16 &&
             dnd::JumpDistanceFeet(token, true) == 16 &&
             dnd::JumpDistanceFeet(token, false) == 8,
         "carry and jump derive from Strength");
  Expect(dnd::JumpReachCells(token, true) == 3 &&
             dnd::JumpReachCells(token, false) == 1,
         "jump reach is measured in five-foot cells");
  token.conditions.emplace_back(std::string(dnd::kExhaustion));
  Expect(dnd::SaveBonus(token, Ability::kConstitution) == 1 &&
             dnd::InitiativeBonus(token) == 1,
         "exhaustion lowers saves and initiative in ability mode");

  // Старый лист: режим выключен, все расчёты идут по ручным полям.
  dnd::Token legacy;
  legacy.abilities = token.abilities;
  legacy.save_bonus = 5;
  legacy.initiative_bonus = 2;
  legacy.con_modifier = 3;
  legacy.skill_bonus = 4;
  Expect(dnd::SaveBonus(legacy, Ability::kStrength) == 5 &&
             dnd::InitiativeBonus(legacy) == 2 &&
             dnd::EffectiveConModifier(legacy) == 3 &&
             dnd::AbilityCheckBase(legacy, Ability::kStrength) == 4,
         "a legacy sheet keeps its manual bonuses");
  Expect(dnd::JumpDistanceFeet(legacy, true) == 10 &&
             dnd::JumpReachCells(legacy, true) == 2,
         "a legacy sheet keeps the fixed ten-foot jump");
}

auto TestSheetFields() -> void {
  dnd::Token token;
  token.name = "hero";
  token.ac = 15;
  token.speed = 9;
  token.hit_die = 10;
  token.max_hp = 24;
  token.auto_hp = false;
  token.notes = "заметки";
  token.abilities = dnd::AbilityScores{.strength = 14,
                                       .dexterity = 15,
                                       .constitution = 13,
                                       .intelligence = 12,
                                       .wisdom = 11,
                                       .charisma = 10};
  token.ability_mode = true;
  token.save_proficiency = dnd::AbilitySaveBit(dnd::Ability::kDexterity);
  const dnd::SheetText text = dnd::FormatSheetText(token);
  Expect(text.hit_die == "d10" && text.ability_mode == "да",
         "the sheet prints the hit die and the ability mode");
  Expect(dnd::SheetPageOf(dnd::SheetField::kStrength) ==
                 dnd::SheetPage::kAbilities &&
             dnd::SheetPageOf(dnd::SheetField::kAc) == dnd::SheetPage::kMain,
         "the active field selects the sheet page");
  Expect(dnd::SheetFieldLocked(text, dnd::SheetField::kCon) &&
             dnd::SheetFieldLocked(text, dnd::SheetField::kSkill) &&
             !dnd::SheetFieldLocked(text, dnd::SheetField::kAc),
         "derived fields are read-only in ability mode");
  Expect(dnd::NextSheetPage(dnd::SheetPage::kMain, 1) ==
                 dnd::SheetPage::kAbilities &&
             dnd::NextSheetPage(dnd::SheetPage::kAbilities, 1) ==
                 dnd::SheetPage::kEquipment &&
             dnd::NextSheetPage(dnd::SheetPage::kEquipment, 1) ==
                 dnd::SheetPage::kSpells &&
             dnd::NextSheetPage(dnd::SheetPage::kSpells, 1) ==
                 dnd::SheetPage::kMain &&
             dnd::NextSheetPage(dnd::SheetPage::kSpells, -1) ==
                 dnd::SheetPage::kEquipment,
         "pages wrap around");
  Expect(dnd::FirstSheetField(dnd::SheetPage::kAbilities) ==
                 dnd::SheetField::kStrength &&
             dnd::FirstSheetField(dnd::SheetPage::kEquipment) ==
                 dnd::SheetField::kEquipWeapon &&
             dnd::SheetPageOf(dnd::SheetField::kEquipArmor) ==
                 dnd::SheetPage::kEquipment,
         "the ability page starts at Strength");

  dnd::SheetValues values;
  Expect(dnd::ParseSheetValues(text, values) == dnd::SheetError::kNone,
         "a formatted sheet parses back");
  Expect(values.hit_die == 10 && values.abilities.strength == 14 &&
             !values.auto_hp && values.ability_mode,
         "parsed values keep the sheet numbers");

  dnd::Token applied;
  applied.hp = 10;
  dnd::ApplySheetValues(applied, values);
  Expect(applied.ac == 15 && applied.abilities.dexterity == 15 &&
             applied.max_hp == 24 && applied.notes == "заметки",
         "parsed values are applied to a token");

  dnd::SheetText broken = text;
  broken.strength = "31";
  Expect(
      dnd::ParseSheetValues(broken, values) == dnd::SheetError::kAbilityScore,
      "an out-of-range ability score is rejected");
  broken = text;
  broken.save_proficiencies = "Сила, ерунда";
  Expect(dnd::ParseSheetValues(broken, values) ==
             dnd::SheetError::kSaveProficiency,
         "an unknown save proficiency blocks saving");
  broken = text;
  broken.ability_mode = "может быть";
  Expect(dnd::ParseSheetValues(broken, values) == dnd::SheetError::kAbilityMode,
         "an unclear ability mode flag is rejected");
}

auto TestHelpReadyAndSkillCheck() -> void {
  const dnd::GridMap map(12, 3);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .initiative = 20,
                         .ac = 10,
                         .speed = 9,
                         .attack_bonus = 100,
                         .initiative_bonus = 100,
                         .skill_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "rival",
                         .owner = "bob",
                         .initiative = 10,
                         .ac = 1,
                         .speed = 9,
                         .attack_bonus = 100,
                         .initiative_bonus = 0,
                         .skill_bonus = 1000,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 1)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(snapshot, 12, 7);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "a help encounter starts");
  Expect(server.State().ActiveTokenId() == 1, "the hero acts first");

  // «Помощь» — союзнику в соседней клетке; сам себе помочь нельзя.
  const dnd::CommandOutcome selfish = server.HandleCommand(
      dnd::UseTurnAction{
          .id = 1, .kind = dnd::TurnActionKind::kHelp, .target = 1},
      "alice", false);
  Expect(!selfish.accepted, "Help needs another token as the target");
  Expect(server
             .HandleCommand(
                 dnd::UseTurnAction{
                     .id = 1, .kind = dnd::TurnActionKind::kHelp, .target = 2},
                 "alice", false)
             .accepted,
         "Help spends the action");
  Expect(TokenOf(server.State(), 1).action_used &&
             TokenOf(server.State(), 2).helped,
         "Help marks the ally helped");
  // Союзник бьёт в ответ (реакция): преимущество тратится броском.
  Expect(server
             .HandleCommand(
                 dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true},
                 "bob", false)
             .accepted,
         "the helped ally attacks");
  Expect(!TokenOf(server.State(), 2).helped,
         "an attack spends the Help advantage");

  // «Подготовиться» тратит действие, а реакция исполняет отложенное действие.
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the turn passes to the rival");
  Expect(
      server
          .HandleCommand(
              dnd::UseTurnAction{.id = 2, .kind = dnd::TurnActionKind::kReady},
              "bob", false)
          .accepted,
      "Ready spends the action");
  Expect(TokenOf(server.State(), 2).readied, "Ready marks the reaction armed");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the turn returns to the hero");
  Expect(server
             .HandleCommand(
                 dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true},
                 "bob", false)
             .accepted,
         "the readied reaction attacks");
  Expect(!TokenOf(server.State(), 2).readied &&
             TokenOf(server.State(), 2).reaction_used,
         "the readied action spends the reaction");

  // Скрытность прячет токен; поиск союзника его раскрывает.
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the rival ends their turn");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the hero gets a new turn");
  Expect(server.State().ActiveTokenId() == 1, "the hero acts again");
  Expect(
      server
          .HandleCommand(
              dnd::UseTurnAction{.id = 1, .kind = dnd::TurnActionKind::kHide},
              "alice", false)
          .accepted,
      "Hide rolls Stealth");
  const dnd::Token hidden = TokenOf(server.State(), 1);
  Expect(hidden.hidden && hidden.stealth_total >= dnd::kDefaultSkillDc,
         "a high Stealth check hides the hero");
  Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the rival searches on their turn");
  Expect(server
             .HandleCommand(
                 dnd::UseTurnAction{.id = 2,
                                    .kind = dnd::TurnActionKind::kSearch,
                                    .dc = dnd::kDefaultSkillDc},
                 "bob", false)
             .accepted,
         "Search rolls Perception");
  Expect(!TokenOf(server.State(), 1).hidden,
         "a successful Search reveals a hidden neighbour");

  // Проверка способности — инструмент DM: только мастер и только по КС.
  const dnd::CommandOutcome player_check = server.HandleCommand(
      dnd::SkillCheck{.id = 1, .skill = dnd::Skill::kPerception, .dc = 15},
      "alice", false);
  Expect(!player_check.accepted, "a player cannot roll ability checks");
  const dnd::CommandOutcome bad_dc = server.HandleCommand(
      dnd::SkillCheck{.id = 1, .skill = dnd::Skill::kPerception, .dc = 0}, "",
      true);
  Expect(!bad_dc.accepted, "a zero DC is rejected");
  const dnd::CommandOutcome dm_check = server.HandleCommand(
      dnd::SkillCheck{.id = 1, .skill = dnd::Skill::kAthletics, .dc = 15}, "",
      true);
  Expect(dm_check.accepted, "the DM rolls an ability check");
  bool check_logged = false;
  for (const dnd::Event& event : dm_check.events) {
    if (const auto* line = std::get_if<dnd::LogLineAdded>(&event);
        line != nullptr) {
      check_logged = line->line.text.find("Атлетика") != std::string::npos &&
                     line->line.text.find("КС 15") != std::string::npos;
    }
  }
  Expect(check_logged, "the check log names the skill and the DC");

  // Новые поля команд переживают сериализацию.
  const std::vector<std::uint8_t> action_bytes = dnd::EncodeCommand(
      dnd::Command{dnd::UseTurnAction{.id = 7,
                                      .kind = dnd::TurnActionKind::kSearch,
                                      .target = 4,
                                      .dc = 18}});
  const std::optional<dnd::Command> action_decoded =
      dnd::DecodeCommand(action_bytes.data(), action_bytes.size());
  Expect(action_decoded.has_value() &&
             std::holds_alternative<dnd::UseTurnAction>(*action_decoded) &&
             std::get<dnd::UseTurnAction>(*action_decoded).target == 4 &&
             std::get<dnd::UseTurnAction>(*action_decoded).dc == 18,
         "a turn action keeps its target and DC");
  const std::vector<std::uint8_t> check_bytes = dnd::EncodeCommand(dnd::Command{
      dnd::SkillCheck{.id = 3, .skill = dnd::Skill::kStealth, .dc = 12}});
  const std::optional<dnd::Command> check_decoded =
      dnd::DecodeCommand(check_bytes.data(), check_bytes.size());
  Expect(check_decoded.has_value() &&
             std::holds_alternative<dnd::SkillCheck>(*check_decoded) &&
             std::get<dnd::SkillCheck>(*check_decoded).skill ==
                 dnd::Skill::kStealth &&
             std::get<dnd::SkillCheck>(*check_decoded).dc == 12,
         "a skill check command survives serialization");
}

auto TestHiddenTokenVisibility() -> void {
  const dnd::GridMap map(12, 2);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .ac = 10,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 0)},
              dnd::Token{
                  .id = 2,
                  .name = "scout",
                  .owner = "bob",
                  .ac = 10,
                  .skill_bonus = 6,
                  .skill_proficiency = dnd::SkillBit(dnd::Skill::kPerception),
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(6, 0)},
              dnd::Token{.id = 3,
                         .name = "goblin",
                         .owner = "dm",
                         .ac = 10,
                         .skill_bonus = 100,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(4, 0),
                         .hidden = true,
                         .stealth_total = 15},
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 12);
  // Пассивное Восприятие следопыта: 10 + 6 + 2 = 18, оно перебивает 15.
  bool alice_sees = false;
  bool bob_sees = false;
  for (const dnd::Token& token : server.ClientSnapshot("alice").tokens) {
    alice_sees = alice_sees || token.id == 3;
  }
  for (const dnd::Token& token : server.ClientSnapshot("bob").tokens) {
    bob_sees = bob_sees || token.id == 3;
  }
  Expect(!alice_sees, "passive Perception 10 does not notice Stealth 15");
  Expect(bob_sees, "passive Perception 18 notices Stealth 15");
  bool dm_sees = false;
  for (const dnd::Token& token : server.DmSnapshot().tokens) {
    dm_sees = dm_sees || token.id == 3;
  }
  Expect(dm_sees, "the DM always sees hidden tokens");

  // Скрытный токен с более высоким результатом не виден никому из игроков.
  Expect(
      server
          .HandleCommand(
              dnd::UseTurnAction{.id = 3, .kind = dnd::TurnActionKind::kHide},
              "", true)
          .accepted,
      "the DM hides a monster with a Stealth check");
  const dnd::Token goblin = TokenOf(server.State(), 3);
  Expect(goblin.hidden, "the goblin is hidden after the check");
}

auto TestMovementPathsAndDiagonals() -> void {
  const dnd::GridMap corridor(6, 1);
  const dnd::GameSnapshot snapshot{
      .map = corridor,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0)},
              dnd::Token{.id = 2,
                         .name = "goblin",
                         .owner = "dm",
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(3, 0)},
              dnd::Token{.id = 3,
                         .name = "ally",
                         .owner = "bob",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 0)},
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 6, 5);

  Expect(!server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(1, 0)},
                             "alice", false)
              .accepted,
         "a move cannot end on an allied character");
  const dnd::CommandOutcome through_monster = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(5, 0)}, "alice", false);
  Expect(!through_monster.accepted, "a monster blocks the path outside combat");
  const dnd::CommandOutcome onto_monster = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(3, 0)}, "alice", false);
  Expect(
      !onto_monster.accepted && onto_monster.reject_reason == "клетка занята",
      "players cannot end a move on an occupied cell");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 0)},
                            "alice", false)
             .accepted,
         "allied characters do not block the path");
  Expect(TokenOf(server.State(), 1).movement_used == 0,
         "outside combat movement is not charged");

  // Диагональ по SRD 5.2.1 стоит 1 клетку, как и ортогональный шаг.
  const dnd::GridMap open(6, 6);
  const dnd::GameSnapshot diagonal_snapshot{
      .map = open,
      .tokens = {dnd::Token{.id = 1,
                            .name = "hero",
                            .owner = "alice",
                            .speed = 6,
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(0, 0)}},
      .next_token_id = 2,
  };
  dnd::GameServer diagonals(diagonal_snapshot, 6, 7);
  Expect(diagonals.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "encounter starts for the diagonal test");
  const auto step = [&diagonals](dnd::Cell cell) -> bool {
    return diagonals
        .HandleCommand(dnd::MoveToken{.id = 1, .target = cell}, "alice", false)
        .accepted;
  };
  Expect(step(CellAt(1, 1)), "the first diagonal costs 5 feet");
  Expect(TokenOf(diagonals.State(), 1).movement_used == 1,
         "a diagonal spends one cell");
  Expect(step(CellAt(2, 2)), "the second diagonal also costs 5 feet");
  Expect(TokenOf(diagonals.State(), 1).movement_used == 2,
         "each diagonal spends one cell");
  Expect(step(CellAt(3, 3)) && step(CellAt(4, 4)),
         "the remaining diagonals fit the budget");
  Expect(TokenOf(diagonals.State(), 1).movement_used == 4,
         "the full speed is spent after four diagonals");
  Expect(!step(CellAt(4, 5)), "a spent budget blocks the next step");
  Expect(diagonals.HandleCommand(dnd::NextTurn{}, "", true).accepted,
         "the turn passes to the next token");
  Expect(diagonals.HandleCommand(dnd::EndEncounter{}, "", true).accepted,
         "the encounter ends");
}

auto TestDmOwnsCharacter() -> void {
  // Взятый DM-ом персонаж играет по правилам игрока, а свободные персонажи,
  // монстры и NPC остаются мастерскими: DM двигает их без очереди и бюджета.
  dnd::GridMap map(12, 4);
  map.SetTerrain(CellAt(1, 2), dnd::Terrain::kWall);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "",
                         .speed = 6,
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "rival",
                         .owner = "alice",
                         .attack_bonus = 100,
                         .initiative_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(2, 1)},
              dnd::Token{.id = 3,
                         .name = "extra",
                         .owner = "",
                         .speed = 6,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(4, 3)},
              dnd::Token{.id = 4,
                         .name = "goblin",
                         .owner = std::string(dnd::kDmOwner),
                         .attack_bonus = 100,
                         .damage = "1d4",
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(8, 1)},
          },
      .next_token_id = 5,
  };
  dnd::GameServer server(snapshot, 12, 21);

  // Предикат: свободному персонажу правила игрока не нужны.
  Expect(!dnd::FollowsPlayerRules(TokenOf(server.State(), 1), true),
         "a free character stays in the DM's hands");
  Expect(!dnd::IsDmOwnedCharacter(TokenOf(server.State(), 4)),
         "a monster owned by the DM is not a character");
  Expect(dnd::FollowsPlayerRules(TokenOf(server.State(), 2), false),
         "a player's character always follows player rules");

  Expect(
      server
          .HandleCommand(
              dnd::SetTokenOwner{.id = 1, .owner = std::string(dnd::kDmOwner)},
              "", true)
          .accepted,
      "the DM takes a free character with C");
  const dnd::Token taken = TokenOf(server.State(), 1);
  Expect(dnd::IsDmOwnedCharacter(taken), "the character is now the DM's");
  Expect(dnd::FollowsPlayerRules(taken, true),
         "a DM-owned character follows player rules");
  // Взятый персонаж не создаёт игроку тумана: DM видит весь стол.
  const dnd::GameSnapshot party = server.Snapshot();
  Expect(std::ranges::none_of(party.fog,
                              [](const dnd::FogRecord& record) -> bool {
                                return dnd::SamePlayerName(record.owner,
                                                           dnd::kDmOwner);
                              }),
         "a DM-owned character adds no player fog record");

  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the encounter starts");
  Expect(server.State().ActiveTokenId() == 2, "the rival acts first");

  // Чужая очередь: ни движения, ни действия, ни атаки без реакции.
  const dnd::CommandOutcome early_move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 2)}, "", true);
  Expect(
      !early_move.accepted && early_move.reject_reason == "сейчас не ваш ход",
      "a DM-owned character waits for its turn");
  const dnd::CommandOutcome early_action = server.HandleCommand(
      dnd::UseTurnAction{.id = 1, .kind = dnd::TurnActionKind::kHide}, "",
      true);
  Expect(!early_action.accepted &&
             early_action.reject_reason == "сейчас не ваш ход",
         "a DM-owned character has no actions outside its turn");
  const dnd::CommandOutcome early_attack = server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(!early_attack.accepted &&
             early_attack.reject_reason == "сейчас не ваш ход",
         "a DM-owned character attacks outside its turn only as a reaction");
  Expect(server
             .HandleCommand(
                 dnd::AttackToken{.attacker = 1, .target = 2, .reaction = true},
                 "", true)
             .accepted,
         "the DM attacks as the character's reaction");
  Expect(TokenOf(server.State(), 1).reaction_used,
         "the character's reaction is spent");
  Expect(
      !server
           .HandleCommand(
               dnd::AttackToken{.attacker = 1, .target = 2, .reaction = true},
               "", true)
           .accepted,
      "only one reaction per round");

  for (int i = 0; i < 4 && server.State().ActiveTokenId() != 1; ++i) {
    Expect(server.HandleCommand(dnd::NextTurn{}, "", true).accepted,
           "the DM advances the turn");
  }
  Expect(server.State().ActiveTokenId() == 1, "the character gets its turn");

  // Свой ход: путь, занятая клетка и бюджет движения работают как у игрока.
  const dnd::CommandOutcome wall = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(1, 2)}, "", true);
  Expect(!wall.accepted && wall.reject_reason == "нет пути к клетке",
         "a DM-owned character cannot walk into a wall");
  const dnd::CommandOutcome occupied = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 1)}, "", true);
  Expect(!occupied.accepted && occupied.reject_reason == "клетка занята",
         "a DM-owned character cannot end a move on an occupied cell");
  const dnd::CommandOutcome far = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(10, 1)}, "", true);
  Expect(!far.accepted && far.reject_reason == "не хватает движения на ход",
         "a DM-owned character spends the movement budget");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(3, 1)}, "",
                            true)
             .accepted,
         "a legal move within the budget goes through");
  Expect(TokenOf(server.State(), 1).movement_used == 2,
         "the move is charged against the character's speed");

  Expect(server
             .HandleCommand(
                 dnd::UpdateTokenCombat{
                     .id = 1, .conditions = {dnd::Condition{"захвачен"}}},
                 "", true)
             .accepted,
         "the DM grapples the character");
  const dnd::CommandOutcome grappled = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(3, 2)}, "", true);
  Expect(!grappled.accepted &&
             grappled.reject_reason == "скорость 0: персонаж обездвижен",
         "a grappled character has speed 0 even under the DM");
  Expect(server
             .HandleCommand(dnd::UpdateTokenCombat{.id = 1, .conditions = {}},
                            "", true)
             .accepted,
         "the DM clears the condition");

  // Свободный персонаж и монстр остаются мастерскими: без очереди, бюджета
  // и проверки занятой клетки.
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 3, .target = CellAt(3, 1)}, "",
                            true)
             .accepted,
         "a free character still moves freely");
  Expect(TokenOf(server.State(), 3).movement_used == 0,
         "a free character spends no movement budget");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 4, .target = CellAt(4, 1)}, "",
                            true)
             .accepted,
         "a monster moves freely to reach the hero");
  Expect(
      server
          .HandleCommand(dnd::AttackToken{.attacker = 4, .target = 1}, "", true)
          .accepted,
      "a monster attacks without a reaction");
  Expect(!TokenOf(server.State(), 4).action_used, "a monster spends no action");

  // Отпущенный персонаж снова свободен для мастера.
  Expect(server.HandleCommand(dnd::ReleaseToken{.id = 1}, "", true).accepted,
         "the DM releases the character");
  Expect(!dnd::FollowsPlayerRules(TokenOf(server.State(), 1), true),
         "a released character is free again");
  Expect(server
             .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(2, 1)}, "",
                            true)
             .accepted,
         "a released character may be stacked by the DM");
}

auto TestCrawlJumpFall() -> void {
  // Ползание: не встаём, платим двойную цену, остаёмся «сбит с ног».
  const dnd::GridMap open(8, 8);
  const dnd::GameSnapshot prone_snapshot{
      .map = open,
      .tokens = {dnd::Token{.id = 1,
                            .name = "hero",
                            .owner = "alice",
                            .speed = 9,
                            .conditions = {dnd::Condition{"сбит с ног"}},
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 1)}},
      .next_token_id = 2,
  };
  dnd::GameServer prone_server(prone_snapshot, 6, 11);
  Expect(prone_server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the crawl encounter starts");
  const dnd::CommandOutcome crawled = prone_server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 1), .crawl = true}, "alice",
      false);
  Expect(crawled.accepted, "a prone character can crawl");
  const dnd::Token after_crawl = TokenOf(prone_server.State(), 1);
  Expect(after_crawl.cell == CellAt(2, 1), "crawling moves the token");
  Expect(HasCondition(after_crawl, "сбит с ног"),
         "crawling keeps the prone condition");
  Expect(after_crawl.movement_used == 2, "crawling costs two cells per cell");
  Expect(dnd::StandUpCostCells(after_crawl) == 3 &&
             dnd::RemainingMovementCells(after_crawl) == 1,
         "standing up costs half the speed and leaves the same reach as M");
  const dnd::CommandOutcome stands = prone_server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(2, 2)}, "alice", false);
  Expect(stands.accepted, "a normal move stands up first");
  const dnd::Token after_stand = TokenOf(prone_server.State(), 1);
  Expect(!HasCondition(after_stand, "сбит с ног"),
         "standing removes the prone condition");
  Expect(after_stand.movement_used == 6,
         "standing and the step spend half speed plus the path");

  // Прыжок: через воду можно, через стену и дальше 10 футов — нет.
  dnd::GridMap water_map(8, 8);
  // Вода стеной в три клетки: одну клетку воды можно обойти по диагонали,
  // потому что диагональ тоже стоит 1 клетку (SRD 5.2.1).
  water_map.SetTerrain(CellAt(2, 0), dnd::Terrain::kWater);
  water_map.SetTerrain(CellAt(2, 1), dnd::Terrain::kWater);
  water_map.SetTerrain(CellAt(2, 2), dnd::Terrain::kWater);
  const dnd::GameSnapshot jump_snapshot{
      .map = water_map,
      .tokens = {dnd::Token{.id = 1,
                            .name = "jumper",
                            .owner = "alice",
                            .speed = 3,
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 1)}},
      .next_token_id = 2,
  };
  dnd::GameServer jump_server(jump_snapshot, 6, 12);
  Expect(jump_server.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the jump encounter starts");
  Expect(!jump_server
              .HandleCommand(dnd::MoveToken{.id = 1, .target = CellAt(3, 1)},
                             "alice", false)
              .accepted,
         "a walk cannot cross water");
  Expect(jump_server
             .HandleCommand(
                 dnd::MoveToken{.id = 1, .target = CellAt(3, 1), .jump = true},
                 "alice", false)
             .accepted,
         "a jump crosses water");
  const dnd::Token jumped = TokenOf(jump_server.State(), 1);
  Expect(jumped.cell == CellAt(3, 1) && jumped.movement_used == 2,
         "a two-cell jump lands and spends two cells");
  Expect(!jump_server
              .HandleCommand(
                  dnd::MoveToken{.id = 1, .target = CellAt(6, 1), .jump = true},
                  "alice", false)
              .accepted,
         "a jump farther than 10 feet is rejected");

  dnd::GridMap wall_map(8, 8);
  wall_map.SetTerrain(CellAt(2, 2), dnd::Terrain::kWall);
  const dnd::GameSnapshot wall_snapshot{
      .map = wall_map,
      .tokens = {dnd::Token{.id = 1,
                            .name = "jumper",
                            .owner = "alice",
                            .speed = 9,
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 2)}},
      .next_token_id = 2,
  };
  dnd::GameServer wall_server(wall_snapshot, 6, 13);
  Expect(!wall_server
              .HandleCommand(
                  dnd::MoveToken{.id = 1, .target = CellAt(3, 2), .jump = true},
                  "alice", false)
              .accepted,
         "a wall cannot be jumped over");

  // Падение: 1d6 за каждые 10 футов, «сбит с ног» только при уроне.
  Expect(dnd::FallDamageDice(9) == 0 && dnd::FallDamageDice(10) == 1 &&
             dnd::FallDamageDice(200) == 20 && dnd::FallDamageDice(2000) == 20,
         "falling damage caps at 20d6");
  const dnd::GameSnapshot fall_snapshot{
      .map = open,
      .tokens = {dnd::Token{.id = 1,
                            .name = "faller",
                            .owner = "alice",
                            .hp = 20,
                            .max_hp = 20,
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 1)}},
      .next_token_id = 2,
  };
  dnd::GameServer fall_server(fall_snapshot, 6, 14);
  Expect(fall_server.HandleCommand(dnd::FallToken{.id = 1, .feet = 5}, "", true)
             .accepted,
         "a short fall is accepted");
  Expect(TokenOf(fall_server.State(), 1).hp == 20 &&
             !HasCondition(TokenOf(fall_server.State(), 1), "сбит с ног"),
         "a fall under 10 feet deals no damage and does not knock prone");
  Expect(
      fall_server.HandleCommand(dnd::FallToken{.id = 1, .feet = 30}, "", true)
          .accepted,
      "a 30-foot fall is accepted");
  const dnd::Token fallen = TokenOf(fall_server.State(), 1);
  Expect(fallen.hp < 20, "falling deals bludgeoning damage");
  Expect(HasCondition(fallen, "сбит с ног"),
         "taking fall damage knocks the character prone");

  // Иммунитет к дробящему урону: урона нет, «сбит с ног» тоже.
  dnd::GameSnapshot immune_snapshot = fall_snapshot;
  immune_snapshot.tokens[0].immune =
      dnd::DamageTypeBit(dnd::DamageType::kBludgeoning);
  dnd::GameServer immune_server(immune_snapshot, 6, 15);
  Expect(immune_server
             .HandleCommand(dnd::FallToken{.id = 1, .feet = 100}, "", true)
             .accepted,
         "an immune character still falls");
  const dnd::Token immune = TokenOf(immune_server.State(), 1);
  Expect(immune.hp == 20 && !HasCondition(immune, "сбит с ног"),
         "immunity to bludgeoning prevents both damage and prone");
}

auto TestSheetLayout() -> void {
  constexpr float kWindowWidth = 1280.0F;
  constexpr float kWindowHeight = 720.0F;
  constexpr float kLineHeight = 24.0F;
  const dnd::SheetPanelLayout panel =
      dnd::ComputeSheetPanelLayout(kWindowWidth, kWindowHeight);
  Expect(panel.x == 320.0F && panel.y == 40.0F && panel.left == 360.0F &&
             panel.content_width == 560.0F,
         "the sheet panel is centred in the window");

  // Центр каждого поля каждой страницы попадает в это же поле.
  for (int i = 0; i < dnd::kSheetFieldCount; ++i) {
    const auto field = static_cast<dnd::SheetField>(i);
    const dnd::SheetPage page = dnd::SheetPageOf(field);
    if (page == dnd::SheetPage::kEquipment) {
      continue;
    }
    const dnd::SheetField page_field = dnd::FirstSheetField(page);
    const std::size_t spells = page == dnd::SheetPage::kSpells ? 12 : 0;
    // Страница, которая не влезает в окно, сначала листается к полю.
    const float scroll_for =
        dnd::SheetScrollForField(panel, page_field, field, kLineHeight, spells);
    const dnd::SheetPanelLayout view =
        dnd::ComputeSheetPanelLayout(kWindowWidth, kWindowHeight, scroll_for);
    const std::optional<dnd::SheetRect> rect =
        dnd::SheetFieldRect(view, page_field, field, kLineHeight, spells);
    Expect(rect.has_value(), "every page field has a rectangle");
    if (!rect.has_value()) {
      continue;
    }
    const std::optional<dnd::SheetFieldHit> hit = dnd::SheetFieldAt(
        kWindowWidth, kWindowHeight, kLineHeight, page_field, spells,
        scroll_for, rect->x + (rect->w / 2.0F), rect->y + (rect->h / 2.0F));
    Expect(hit.has_value() && hit->field == field,
           "the centre of a field hits that field");
  }

  // Границы и промахи на основной странице.
  const std::optional<dnd::SheetRect> ac = dnd::SheetFieldRect(
      panel, dnd::SheetField::kAc, dnd::SheetField::kAc, kLineHeight, 0);
  Expect(ac.has_value() && ac->x == panel.left && ac->y == panel.y + 96.0F &&
             ac->w == dnd::kSheetColumnWidth && ac->h == dnd::kSheetFieldHeight,
         "AC sits in the first grid cell");
  if (ac.has_value()) {
    Expect(dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                             dnd::SheetField::kAc, 0, 0.0F, ac->x + 1.0F,
                             ac->y + ac->h - 1.0F)
               .has_value(),
           "a click on the field edge still hits the field");
    Expect(!dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                              dnd::SheetField::kAc, 0, 0.0F, ac->x - 1.0F,
                              ac->y + 1.0F)
                .has_value(),
           "a click one pixel left of the field misses");
    Expect(!dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                              dnd::SheetField::kAc, 0, 0.0F,
                              ac->x + (ac->w / 2.0F), ac->y - 10.0F)
                .has_value(),
           "a click on the label above the field misses");
    const std::optional<dnd::SheetFieldHit> speed = dnd::SheetFieldAt(
        kWindowWidth, kWindowHeight, kLineHeight, dnd::SheetField::kAc, 0, 0.0F,
        ac->x + dnd::kSheetColumnStep + 5.0F, ac->y + 5.0F);
    Expect(speed.has_value() && speed->field == dnd::SheetField::kSpeed,
           "the neighbouring cell hits its own field");
  }
  Expect(!dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                            dnd::SheetField::kAc, 0, 0.0F, panel.x + 10.0F,
                            panel.y + 20.0F)
              .has_value(),
         "a click on the panel header misses");
  Expect(!dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                            dnd::SheetField::kAc, 0, 0.0F, panel.x - 5.0F,
                            panel.y + 100.0F)
              .has_value(),
         "a click outside the panel misses");

  // Страница заклинаний: поле id уходит вниз за списком известных.
  const dnd::SheetSpellsLayout empty_spells =
      dnd::ComputeSheetSpellsLayout(panel, kLineHeight, 0);
  const dnd::SheetSpellsLayout full_spells =
      dnd::ComputeSheetSpellsLayout(panel, kLineHeight, 12);
  Expect(full_spells.list.y > empty_spells.list.y &&
             empty_spells.list.y > empty_spells.slots.y,
         "the spell list moves down with the known spells");
  const std::optional<dnd::SheetRect> spell_list =
      dnd::SheetFieldRect(panel, dnd::SheetField::kSpellSlots,
                          dnd::SheetField::kSpellList, kLineHeight, 12);
  Expect(spell_list.has_value() && spell_list->y == full_spells.list.y,
         "the spell list field takes its row from the spells layout");

  // Страница снаряжения: строки двух колонок и прокрутка окна.
  const dnd::SheetEquipLayout equip =
      dnd::ComputeSheetEquipLayout(panel, kLineHeight);
  Expect(equip.list_width == 270.0F && equip.right_x == panel.left + 290.0F &&
             equip.rows_top == equip.lists_top + kLineHeight + 4.0F,
         "the equipment layout is two columns");
  const float row_mid = equip.row_height / 2.0F;
  const std::optional<dnd::SheetEquipHit> weapon0 = dnd::SheetEquipRowAt(
      equip, 20, 20, 0, 0, equip.left_x + 10.0F, equip.rows_top + row_mid);
  Expect(weapon0.has_value() && !weapon0->armor && weapon0->row == 0,
         "the top left row is the first weapon");
  const std::optional<dnd::SheetEquipHit> armor1 =
      dnd::SheetEquipRowAt(equip, 20, 20, 0, 0, equip.right_x + 10.0F,
                           equip.rows_top + equip.row_height + row_mid);
  Expect(armor1.has_value() && armor1->armor && armor1->row == 1,
         "the second right row is the second armor");
  const std::optional<dnd::SheetEquipHit> scrolled = dnd::SheetEquipRowAt(
      equip, 20, 20, 5, 0, equip.left_x + 10.0F, equip.rows_top + row_mid);
  Expect(scrolled.has_value() && scrolled->row == 5,
         "the scrolled window starts at its first row");
  const std::optional<dnd::SheetEquipHit> tail = dnd::SheetEquipRowAt(
      equip, 3, 20, 50, 0, equip.left_x + 10.0F, equip.rows_top + row_mid);
  Expect(tail.has_value() && tail->row == 0,
         "a short list clamps the scroll to zero");
  Expect(!dnd::SheetEquipRowAt(equip, 20, 20, 0, 0,
                               equip.left_x + equip.list_width + 10.0F,
                               equip.rows_top + 5.0F)
              .has_value(),
         "the gap between the columns is not a row");
  Expect(!dnd::SheetEquipRowAt(equip, 20, 20, 0, 0, equip.left_x + 10.0F,
                               equip.lists_top + 2.0F)
              .has_value(),
         "the column title is not a row");
  Expect(!dnd::SheetEquipRowAt(equip, 20, 20, 0, 0, equip.left_x + 10.0F,
                               equip.rows_top + (equip.row_height * 13.0F))
              .has_value(),
         "below the visible rows there is no row");
  Expect(!dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                            dnd::SheetField::kEquipWeapon, 0, 0.0F,
                            equip.left_x + 10.0F, equip.rows_top + row_mid)
              .has_value(),
         "the equipment page has rows, not fields");

  // Строки разнесены: метка над полем не залезает на поле предыдущей строки.
  Expect(dnd::kSheetRowStep >= dnd::kSheetFieldHeight + dnd::kSheetLabelOffset,
         "the row step leaves room for the field and its label");
  Expect(dnd::kSheetWideStep >= dnd::kSheetFieldHeight + dnd::kSheetLabelOffset,
         "the wide row step leaves room for the field and its label");

  // Прокрутка содержимого страницы: шапка и подсказка остаются на месте.
  const dnd::SheetPanelLayout scrolled_panel =
      dnd::ComputeSheetPanelLayout(kWindowWidth, kWindowHeight, 10.0F);
  const std::optional<dnd::SheetRect> ac_scrolled =
      dnd::SheetFieldRect(scrolled_panel, dnd::SheetField::kAc,
                          dnd::SheetField::kAc, kLineHeight, 0);
  Expect(ac_scrolled.has_value() && ac_scrolled->y == ac->y - 10.0F,
         "the content scroll moves the grid up");
  const dnd::SheetRect viewport = dnd::SheetViewport(panel);
  Expect(viewport.y == panel.y + dnd::kSheetViewportTop &&
             viewport.h == panel.height - dnd::kSheetViewportTop -
                               dnd::kSheetFooterHeight,
         "the viewport sits between the header and the footer hint");
  Expect(
      dnd::SheetMaxScroll(panel, dnd::SheetField::kAc, kLineHeight, 0) > 0.0F,
      "the main page is taller than the viewport");
  Expect(dnd::SheetMaxScroll(panel, dnd::SheetField::kStrength, kLineHeight,
                             0) == 0.0F,
         "the ability page fits the viewport");
  Expect(ac_scrolled.has_value() &&
             dnd::SheetFieldAt(kWindowWidth, kWindowHeight, kLineHeight,
                               dnd::SheetField::kAc, 0, 10.0F,
                               ac_scrolled->x + 5.0F, ac_scrolled->y + 5.0F)
                 .has_value(),
         "a click hits the field where the scrolled page draws it");

  // Дальняя строка уводит прокрутку за собой и остаётся кликабельной.
  const float to_prof =
      dnd::SheetScrollForField(panel, dnd::SheetField::kAc,
                               dnd::SheetField::kProficiencies, kLineHeight, 0);
  Expect(to_prof > 0.0F &&
             to_prof <= dnd::SheetMaxScroll(panel, dnd::SheetField::kAc,
                                            kLineHeight, 0),
         "following a field scrolls inside the page");
  const dnd::SheetPanelLayout prof_panel =
      dnd::ComputeSheetPanelLayout(kWindowWidth, kWindowHeight, to_prof);
  const std::optional<dnd::SheetRect> prof =
      dnd::SheetFieldRect(prof_panel, dnd::SheetField::kAc,
                          dnd::SheetField::kProficiencies, kLineHeight, 0);
  Expect(prof.has_value() &&
             prof->y >= viewport.y + dnd::kSheetLabelOffset - 0.01F &&
             prof->y + prof->h <= viewport.y + viewport.h + 0.01F,
         "the followed field fits the viewport with its label");
  Expect(dnd::SheetScrollForField(prof_panel, dnd::SheetField::kAc,
                                  dnd::SheetField::kProficiencies, kLineHeight,
                                  0) == to_prof,
         "a visible field keeps the scroll as is");
  Expect(dnd::SheetMaxScroll(panel, dnd::SheetField::kSpellSlots, kLineHeight,
                             12) > 0.0F,
         "a long spell list scrolls the spell page");
}

}  // namespace

auto RunSheetTests() -> void {
  TestSkills();
  TestAbilities();
  TestSheetFields();
  TestSheetLayout();
  TestHelpReadyAndSkillCheck();
  TestHiddenTokenVisibility();
  TestMovementPathsAndDiagonals();
  TestDmOwnsCharacter();
  TestCrawlJumpFall();
}
