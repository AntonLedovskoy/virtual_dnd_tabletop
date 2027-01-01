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
auto TestDamageTypesAndDefenses() -> void {
  using dnd::DamageType;
  using dnd::DamageTypeBit;
  const dnd::DamageProfile profile{
      .resist = DamageTypeBit(DamageType::kFire),
      .vulnerable = DamageTypeBit(DamageType::kCold),
      .immune = DamageTypeBit(DamageType::kPoison),
  };
  Expect(dnd::AdjustedDamage(11, DamageType::kFire, profile) == 5,
         "resistance halves damage, rounding down");
  Expect(dnd::AdjustedDamage(11, DamageType::kCold, profile) == 22,
         "vulnerability doubles damage");
  Expect(dnd::AdjustedDamage(11, DamageType::kPoison, profile) == 0,
         "immunity removes damage");
  Expect(dnd::AdjustedDamage(11, DamageType::kSlashing, profile) == 11,
         "untyped defence leaves damage alone");
  const dnd::DamageProfile both{
      .resist = DamageTypeBit(DamageType::kFire),
      .vulnerable = DamageTypeBit(DamageType::kFire),
  };
  Expect(dnd::AdjustedDamage(25, DamageType::kFire, both) == 24,
         "resistance halves first, vulnerability doubles after");

  dnd::DiceExpression expression;
  DamageType type = DamageType::kNone;
  Expect(dnd::ParseDamageProfile("1d8+2 огонь", expression, type) &&
             type == DamageType::kFire && expression.modifier == 2,
         "damage sheet holds an expression and a type");
  Expect(dnd::IsDamageProfilePrefix("1d8+2 ого"),
         "a partially typed damage type is accepted");
  Expect(!dnd::IsDamageProfilePrefix("1d8+2 огоx"),
         "an unknown damage type is rejected");
  std::uint32_t mask = 0;
  Expect(!dnd::ParseDamageTypeList("огонь, холод и", mask),
         "an unknown name rejects the whole list");
  Expect(dnd::ParseDamageTypeList("огонь, холод", mask) &&
             dnd::FormatDamageTypeList(mask) == "холод, огонь",
         "damage type lists round-trip");

  const dnd::GridMap map(8, 8);
  const dnd::GameSnapshot snapshot{
      .map = map,
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "alice",
                         .hp = 40,
                         .max_hp = 40,
                         .damage = "1d4 огонь",
                         .resist = DamageTypeBit(DamageType::kFire),
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(1, 1)},
              dnd::Token{.id = 2,
                         .name = "skeleton",
                         .owner = "dm",
                         .hp = 20,
                         .max_hp = 20,
                         .vulnerable = DamageTypeBit(DamageType::kFire),
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(2, 1)},
              dnd::Token{.id = 3,
                         .name = "statue",
                         .owner = "dm",
                         .hp = 20,
                         .max_hp = 20,
                         .conditions = {dnd::Condition{"окаменел"}},
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(4, 4)},
          },
      .next_token_id = 4,
  };
  dnd::GameServer server(snapshot, 6, 7);
  const dnd::CommandOutcome resisted = server.HandleCommand(
      dnd::DamageToken{.id = 1, .amount = 10, .damage_type = DamageType::kFire},
      "alice", false);
  Expect(resisted.accepted && TokenOf(server.State(), 1).hp == 35,
         "fire resistance halves the damage");
  const dnd::CommandOutcome vulnerable = server.HandleCommand(
      dnd::DamageToken{.id = 2, .amount = 10, .damage_type = DamageType::kFire},
      "", true);
  Expect(vulnerable.accepted && TokenOf(server.State(), 2).hp == 0,
         "a vulnerable target takes doubled fire damage");
  const dnd::CommandOutcome statue_poison = server.HandleCommand(
      dnd::DamageToken{
          .id = 3, .amount = 10, .damage_type = DamageType::kPoison},
      "", true);
  Expect(statue_poison.accepted && TokenOf(server.State(), 3).hp == 20,
         "a petrified target is immune to poison");
  Expect(std::ranges::any_of(
             statue_poison.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "иммунитет") != std::string::npos;
             }),
         "immunity is written to the log");
  const dnd::CommandOutcome statue_fire = server.HandleCommand(
      dnd::DamageToken{.id = 3, .amount = 10, .damage_type = DamageType::kFire},
      "", true);
  Expect(statue_fire.accepted && TokenOf(server.State(), 3).hp == 15,
         "a petrified target resists all typed damage");

  // Временные HP не складываются: остаётся большее значение.
  const auto sheet = [&server](int temp_hp) -> dnd::CommandOutcome {
    return server.HandleCommand(
        dnd::UpdateTokenSheet{.id = 1,
                              .ac = 10,
                              .speed = 9,
                              .notes = "",
                              .attack_bonus = 0,
                              .save_bonus = 0,
                              .initiative_bonus = 0,
                              .damage = "1d4 огонь",
                              .temp_hp = temp_hp,
                              .hit_die = 8,
                              .con_modifier = 0,
                              .attack_range = 0,
                              .resist = DamageTypeBit(DamageType::kFire)},
        "", true);
  };
  Expect(sheet(5).accepted && TokenOf(server.State(), 1).temp_hp == 5,
         "temporary HP can be granted");
  Expect(sheet(3).accepted && TokenOf(server.State(), 1).temp_hp == 5,
         "a smaller amount of temporary HP does not replace the pool");
  Expect(sheet(8).accepted && TokenOf(server.State(), 1).temp_hp == 8,
         "a bigger amount of temporary HP replaces the pool");

  // Атака с типом урона сообщает сопротивление в логе.
  const dnd::GameSnapshot attack_snapshot{
      .map = map,
      .tokens = {dnd::Token{.id = 1,
                            .name = "mage",
                            .owner = "alice",
                            .hp = 10,
                            .max_hp = 10,
                            .attack_bonus = 100,
                            .damage = "1d4 холод",
                            .kind = dnd::TokenKind::kPlayer,
                            .cell = CellAt(1, 1)},
                 dnd::Token{.id = 2,
                            .name = "yeti",
                            .owner = "dm",
                            .hp = 1000,
                            .max_hp = 1000,
                            .ac = 10,
                            .resist = DamageTypeBit(DamageType::kCold),
                            .kind = dnd::TokenKind::kMonster,
                            .cell = CellAt(2, 1)}},
      .next_token_id = 3,
  };
  dnd::GameServer attack_server(attack_snapshot, 6, 11);
  bool saw_resistance = false;
  for (int i = 0; i < 20 && !saw_resistance; ++i) {
    const dnd::CommandOutcome outcome = attack_server.HandleCommand(
        dnd::AttackToken{.attacker = 1, .target = 2}, "alice", false);
    Expect(outcome.accepted, "a typed attack is accepted");
    for (const dnd::Event& event : outcome.events) {
      if (const auto* line = std::get_if<dnd::LogLineAdded>(&event)) {
        saw_resistance =
            saw_resistance ||
            line->line.text.find("сопротивление") != std::string::npos;
      }
    }
  }
  Expect(saw_resistance, "an attack with a damage type respects resistance");
}

auto TestRangedAttackAndSurprise() -> void {
  // Клетки: стрелок, соседний союзник и цель на дистанции.
  const dnd::GridMap map(10, 1);
  const auto make_snapshot = [&map](int target_x) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = map,
        .tokens =
            {
                dnd::Token{.id = 1,
                           .name = "archer",
                           .owner = "alice",
                           .hp = 10,
                           .max_hp = 10,
                           .ac = 10,
                           .attack_bonus = 100,
                           .damage = "1d4",
                           .attack_range = 2,
                           .kind = dnd::TokenKind::kPlayer,
                           .cell = CellAt(0, 0)},
                dnd::Token{.id = 2,
                           .name = "buddy",
                           .owner = "alice",
                           .hp = 10,
                           .max_hp = 10,
                           .kind = dnd::TokenKind::kPlayer,
                           .cell = CellAt(1, 0)},
                dnd::Token{.id = 3,
                           .name = "goblin",
                           .owner = "dm",
                           .hp = 1000,
                           .max_hp = 1000,
                           .ac = 10,
                           .kind = dnd::TokenKind::kMonster,
                           .cell = CellAt(target_x, 0)},
            },
        .next_token_id = 4,
    };
  };
  dnd::GameServer out_of_range(make_snapshot(5), 6, 21);
  const dnd::CommandOutcome long_shot = out_of_range.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 3}, "alice", false);
  Expect(!long_shot.accepted &&
             long_shot.reject_reason.find("пределами") != std::string::npos,
         "a target out of range is beyond reach");
  dnd::GameServer near_server(make_snapshot(4), 6, 21);
  const dnd::CommandOutcome shot = near_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 3}, "alice", false);
  Expect(shot.accepted, "an attack at long range is allowed");
  Expect(std::ranges::any_of(
             shot.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "с помехой") != std::string::npos;
             }),
         "a ranged attack beyond normal range has disadvantage");
  // Цель вплотную, но рядом свой: на дистанции 1 вторая цель тоже сосед.
  dnd::GameServer point_blank(make_snapshot(2), 6, 21);
  const dnd::CommandOutcome close_shot = point_blank.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 3}, "alice", false);
  Expect(close_shot.accepted, "a point-blank ranged attack is allowed");
  Expect(std::ranges::any_of(
             close_shot.events,
             [](const dnd::Event& event) -> bool {
               if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
                 return false;
               }
               return std::get<dnd::LogLineAdded>(event).line.text.find(
                          "с помехой") != std::string::npos;
             }),
         "a ranged attack next to another enemy has disadvantage");

  // Застигнутый врасплох бросает инициативу с помехой и теряет состояние.
  const auto initiative_snapshot =
      [&map](std::vector<dnd::Condition> conditions,
             int initiative_bonus) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = map,
        .tokens = {dnd::Token{.id = 1,
                              .name = "hero",
                              .owner = "alice",
                              .initiative_bonus = initiative_bonus,
                              .conditions = std::move(conditions),
                              .kind = dnd::TokenKind::kPlayer,
                              .cell = CellAt(0, 0)}},
        .next_token_id = 2,
    };
  };
  dnd::GameServer calm(initiative_snapshot({}, 5), 6, 42);
  dnd::GameServer surprised(
      initiative_snapshot({dnd::Condition{"застигнут врасплох"}}, 5), 6, 42);
  Expect(calm.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the calm encounter starts");
  Expect(surprised.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the surprising encounter starts");
  const int calm_initiative = TokenOf(calm.State(), 1).initiative;
  const int surprised_initiative = TokenOf(surprised.State(), 1).initiative;
  Expect(surprised_initiative <= calm_initiative,
         "surprise rolls initiative with disadvantage");
  Expect(surprised_initiative >= 1 + 5 && surprised_initiative <= 20 + 5,
         "surprise keeps the sheet bonus");
  Expect(!HasCondition(TokenOf(surprised.State(), 1), "застигнут врасплох"),
         "surprise is spent after the initiative roll");

  dnd::GameServer tired(
      initiative_snapshot(
          {dnd::Condition{"истощение"}, dnd::Condition{"истощение"}}, 5),
      6, 42);
  Expect(tired.HandleCommand(dnd::StartEncounter{}, "", true).accepted,
         "the tired encounter starts");
  Expect(TokenOf(tired.State(), 1).initiative == calm_initiative - 4,
         "exhaustion subtracts two from initiative per level");
}

auto TestDiceExpression() -> void {
  dnd::DiceExpression expression;
  Expect(dnd::ParseDiceExpression("d20+5", expression), "d20+5 is parsed");
  Expect(expression.count == 1 && expression.sides == 20 &&
             expression.modifier == 5,
         "d20+5 fields are correct");
  Expect(dnd::ParseDiceExpression("2d6-1", expression) &&
             expression.count == 2 && expression.sides == 6 &&
             expression.modifier == -1,
         "2d6-1 is parsed");
  Expect(dnd::ParseDiceExpression("adv d20+5", expression) &&
             expression.advantage && !expression.disadvantage,
         "advantage is parsed");
  Expect(dnd::ParseDiceExpression("DIS d20", expression) &&
             expression.disadvantage,
         "disadvantage is case-insensitive");

  Expect(!dnd::ParseDiceExpression("", expression), "empty expression fails");
  Expect(!dnd::ParseDiceExpression("adv 2d6", expression),
         "advantage requires d20");
  Expect(!dnd::ParseDiceExpression("d1", expression), "one-sided dice fail");
  Expect(!dnd::ParseDiceExpression("0d6", expression), "zero dice fail");
  Expect(!dnd::ParseDiceExpression("21d6", expression), "too many dice fail");
  Expect(!dnd::ParseDiceExpression("d20+101", expression),
         "too large modifier fails");

  Expect(dnd::IsDiceExpressionPrefix(""), "empty text is a valid prefix");
  Expect(dnd::IsDiceExpressionPrefix("adv "), "adv prefix is valid");
  Expect(dnd::IsDiceExpressionPrefix("d20+"), "incomplete modifier is valid");
  Expect(dnd::IsDiceExpressionPrefix("2d6+3"),
         "complete expression is a valid prefix");
  Expect(!dnd::IsDiceExpressionPrefix("x"), "letters are rejected");
  Expect(!dnd::IsDiceExpressionPrefix("advx"), "adv without space fails");
  Expect(!dnd::IsDiceExpressionPrefix("d101"),
         "too many sides is rejected while typing");
  Expect(!dnd::IsDiceExpressionPrefix("d20+101"),
         "too large modifier is rejected while typing");

  // Фиксированное зерно: тест проверяет диапазоны и арифметику, а не
  // случайность как таковую.
  // NOLINTNEXTLINE(bugprone-random-generator-seed)
  std::mt19937 rng(7);
  const dnd::DiceRollResult normal = dnd::RollDiceExpression(
      dnd::DiceExpression{.count = 2, .sides = 6, .modifier = 3}, rng);
  Expect(normal.rolls.size() == 2, "2d6 rolls two dice");
  Expect(normal.rolls[0] >= 1 && normal.rolls[0] <= 6,
         "die result is in range");
  Expect(normal.total == normal.rolls[0] + normal.rolls[1] + 3,
         "modifier is added to the total");
  Expect(!normal.breakdown.empty(), "roll has a breakdown");

  const dnd::DiceRollResult advantage = dnd::RollDiceExpression(
      dnd::DiceExpression{.sides = 20, .modifier = 1, .advantage = true}, rng);
  Expect(advantage.rolls.size() == 2, "advantage rolls two d20");
  Expect(advantage.chosen == std::max(advantage.rolls[0], advantage.rolls[1]),
         "advantage keeps the higher roll");
  Expect(advantage.total == advantage.chosen + 1,
         "advantage adds the modifier");
}

auto TestKnockoutAndUnderwaterMelee() -> void {
  const auto has_log = [](const dnd::CommandOutcome& outcome,
                          std::string_view needle) -> bool {
    return std::ranges::any_of(
        outcome.events, [&needle](const dnd::Event& event) -> bool {
          if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
            return false;
          }
          return std::get<dnd::LogLineAdded>(event).line.text.find(needle) !=
                 std::string::npos;
        });
  };
  const dnd::GridMap map(8, 4);
  const auto snapshot_for = [&map](int target_hp,
                                   int attack_range) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = map,
        .tokens =
            {
                dnd::Token{.id = 1,
                           .name = "brute",
                           .owner = "dm",
                           .hp = 30,
                           .max_hp = 30,
                           .ac = 10,
                           .attack_bonus = 100,
                           .damage = "2d6+20",
                           .attack_range = attack_range,
                           .kind = dnd::TokenKind::kMonster,
                           .cell = CellAt(0, 0)},
                dnd::Token{.id = 2,
                           .name = "victim",
                           .owner = "dm",
                           .hp = target_hp,
                           .max_hp = target_hp,
                           .ac = 10,
                           .kind = dnd::TokenKind::kMonster,
                           .cell = CellAt(1, 0)},
            },
        .next_token_id = 3,
    };
  };

  // Нокаут 2024: удар оставляет цель на 1 HP без сознания и стабильной,
  // избыток урона не убивает.
  dnd::GameServer knocked_out(snapshot_for(10, 0), 6, 5);
  const dnd::CommandOutcome ko = knocked_out.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2, .knockout = true}, "", true);
  Expect(ko.accepted, "a knockout attack is accepted");
  const dnd::Token stunned = TokenOf(knocked_out.State(), 2);
  Expect(stunned.hp == 1 && HasCondition(stunned, dnd::kUnconscious) &&
             HasCondition(stunned, dnd::kStable) &&
             !HasCondition(stunned, dnd::kDead),
         "a knockout leaves the target at 1 hp, unconscious and stable");
  Expect(has_log(ko, "нокаут"), "the log names the knockout");

  // Тот же удар без нокаута убивает избытком урона.
  dnd::GameServer lethal(snapshot_for(10, 0), 6, 5);
  const dnd::CommandOutcome kill = lethal.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(kill.accepted && HasCondition(TokenOf(lethal.State(), 2), dnd::kDead),
         "the same blow without knockout kills the target");

  // Нокаут — только ближний бой.
  dnd::GameServer ranged(snapshot_for(10, 2), 6, 5);
  const dnd::CommandOutcome ranged_ko = ranged.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2, .knockout = true}, "", true);
  Expect(!ranged_ko.accepted &&
             ranged_ko.reject_reason.find("ближнем бою") != std::string::npos,
         "a ranged knockout is refused");
  Expect(
      ranged
          .HandleCommand(dnd::AttackToken{.attacker = 1, .target = 2}, "", true)
          .accepted,
      "the same shot without knockout is allowed");

  // Под водой ближний бой с помехой, кроме кинжала, копья, короткого меча,
  // дротика и трезубца (2024).
  Expect(dnd::IsUnderwaterMeleeWeapon("Кинжал") &&
             dnd::IsUnderwaterMeleeWeapon("копьё") &&
             dnd::IsUnderwaterMeleeWeapon("Копье") &&
             dnd::IsUnderwaterMeleeWeapon("Короткий меч") &&
             dnd::IsUnderwaterMeleeWeapon("Дротик") &&
             dnd::IsUnderwaterMeleeWeapon("Трезубец") &&
             dnd::IsUnderwaterMeleeWeapon("dagger") &&
             dnd::IsUnderwaterMeleeWeapon("SPEAR") &&
             dnd::IsUnderwaterMeleeWeapon("short sword") &&
             dnd::IsUnderwaterMeleeWeapon("trident") &&
             dnd::IsUnderwaterMeleeWeapon("javelin"),
         "the underwater whitelist covers the 2024 weapons");
  Expect(!dnd::IsUnderwaterMeleeWeapon("Дубина") &&
             !dnd::IsUnderwaterMeleeWeapon("Длинный меч") &&
             !dnd::IsUnderwaterMeleeWeapon(""),
         "other weapons are not on the underwater whitelist");

  dnd::GridMap deep = map;
  dnd::CellProps wet = deep.PropsAt(CellAt(0, 0));
  wet.water = dnd::WaterDepth::kDeep;
  deep.SetProps(CellAt(0, 0), wet);
  const auto weapon_snapshot = [&deep](std::string name) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = deep,
        .tokens =
            {
                dnd::Token{.id = 1,
                           .name = "diver",
                           .owner = "dm",
                           .hp = 30,
                           .max_hp = 30,
                           .attack_bonus = 100,
                           .kind = dnd::TokenKind::kMonster,
                           .cell = CellAt(0, 0),
                           .attacks = {dnd::AttackProfile{
                               .name = std::move(name),
                               .ability = dnd::WeaponAbility::kStrength,
                               .damage = "1d4",
                               .damage_type = dnd::DamageType::kBludgeoning,
                               .reach_cells = 1}},
                           .attack_index = 0},
                dnd::Token{.id = 2,
                           .name = "victim",
                           .owner = "dm",
                           .hp = 30,
                           .max_hp = 30,
                           .ac = 10,
                           .kind = dnd::TokenKind::kMonster,
                           .cell = CellAt(1, 0)},
            },
        .next_token_id = 3,
    };
  };
  dnd::GameServer club(weapon_snapshot("Дубина"), 6, 5);
  const dnd::CommandOutcome club_swing = club.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(club_swing.accepted && has_log(club_swing, "с помехой"),
         "an underwater melee attack with a club has disadvantage");
  dnd::GameServer dagger(weapon_snapshot("Кинжал"), 6, 5);
  const dnd::CommandOutcome dagger_stab = dagger.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "", true);
  Expect(dagger_stab.accepted && !has_log(dagger_stab, "с помехой"),
         "a dagger ignores the underwater melee disadvantage");
}

auto TestOpportunityAttack() -> void {
  const auto has_log = [](const dnd::CommandOutcome& outcome,
                          std::string_view needle) -> bool {
    return std::ranges::any_of(
        outcome.events, [&needle](const dnd::Event& event) -> bool {
          if (!std::holds_alternative<dnd::LogLineAdded>(event)) {
            return false;
          }
          return std::get<dnd::LogLineAdded>(event).line.text.find(needle) !=
                 std::string::npos;
        });
  };
  const dnd::GridMap map(8, 4);
  const auto snapshot_for = [&map](dnd::Cell mover_cell) -> dnd::GameSnapshot {
    return dnd::GameSnapshot{
        .map = map,
        .tokens =
            {
                dnd::Token{.id = 1,
                           .name = "mover",
                           .owner = "alice",
                           .hp = 20,
                           .max_hp = 20,
                           .ac = 10,
                           .initiative_bonus = 100,
                           .kind = dnd::TokenKind::kPlayer,
                           .cell = mover_cell},
                dnd::Token{.id = 2,
                           .name = "guard",
                           .owner = "bob",
                           .hp = 20,
                           .max_hp = 20,
                           .ac = 10,
                           .attack_bonus = 100,
                           .initiative_bonus = -100,
                           .damage = "1d4",
                           .kind = dnd::TokenKind::kPlayer,
                           .cell = CellAt(0, 1)},
            },
        .next_token_id = 3,
    };
  };
  const dnd::GameSnapshot snapshot = snapshot_for(CellAt(1, 1));
  dnd::GameServer server(snapshot, 6, 13);
  Expect(server.HandleCommand(dnd::StartEncounter{}, "", true).accepted &&
             server.State().ActiveTokenId() == 1,
         "the encounter starts with the hero acting first");

  // Страж не в свой ход бьёт дальнюю цель без повода — реакция запрещена.
  dnd::GameServer idle(snapshot_for(CellAt(3, 1)), 6, 13);
  (void)idle.HandleCommand(dnd::StartEncounter{}, "", true);
  const dnd::CommandOutcome idle_reaction = idle.HandleCommand(
      dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true}, "bob",
      false);
  Expect(!idle_reaction.accepted &&
             idle_reaction.reject_reason.find("соседней") != std::string::npos,
         "a reaction needs an adjacent target or a provocation");

  // Уход из соседней клетки даёт возможность ударить.
  const dnd::CommandOutcome move = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(3, 1)}, "alice", false);
  Expect(move.accepted, "the hero moves away from the guard");
  Expect(has_log(move, "атака по возможности"),
         "leaving reach announces the opportunity attack");
  const dnd::CommandOutcome reaction = server.HandleCommand(
      dnd::AttackToken{.attacker = 2, .target = 1, .reaction = true}, "bob",
      false);
  Expect(reaction.accepted,
         "the guard strikes the fleeing hero with a reaction");
  Expect(has_log(reaction, "реакция"), "the log marks the reaction");
  Expect(TokenOf(server.State(), 2).reaction_used,
         "the opportunity attack spends the reaction");

  // Ушедший герой провоцирует только соседей у оставленной клетки: после
  // потраченной реакции тот же уход второй возможности не даёт.
  const dnd::CommandOutcome second = server.HandleCommand(
      dnd::MoveToken{.id = 1, .target = CellAt(5, 1)}, "alice", false);
  Expect(second.accepted && !has_log(second, "атака по возможности"),
         "a spent reaction does not provoke again");
}

}  // namespace

auto RunAttackTests() -> void {
  TestDamageTypesAndDefenses();
  TestRangedAttackAndSurprise();
  TestKnockoutAndUnderwaterMelee();
  TestOpportunityAttack();
  TestDiceExpression();
}
