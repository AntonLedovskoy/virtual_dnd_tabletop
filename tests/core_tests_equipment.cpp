#include "test_support.h"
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

namespace {
auto TestEquipmentRules() -> void {
  // Каталог из поставки разбирается тем же парсером, что и монстры.
  std::string error;
  const std::optional<dnd::EquipmentCatalog> catalog =
      dnd::ParseEquipmentContent(
          "format = 1\n"
          "[weapon test-blade]\n"
          "name = Тестовый клинок\n"
          "damage = 1d8\n"
          "type = slashing\n"
          "ability = finesse\n"
          "properties = reach, light\n"
          "reach_cells = 2\n"
          "weight_lb = 3\n"
          "[armor test-mail]\n"
          "name = Тестовая кольчуга\n"
          "ac_base = 16\n"
          "dex_cap = 0\n"
          "strength_req = 13\n"
          "stealth_disadvantage = да\n"
          "weight_lb = 55\n",
          error);
  Expect(catalog.has_value() && error.empty() && catalog->weapons.size() == 1 &&
             catalog->armors.size() == 1,
         "a valid equipment file parses without a warning");
  Expect(catalog.has_value() &&
             catalog->weapons.front().profile.reach_cells == 2 &&
             catalog->weapons.front().profile.ability ==
                 dnd::WeaponAbility::kFinesse &&
             dnd::HasWeaponProperty(catalog->weapons.front().profile,
                                    dnd::WeaponProperty::kReach),
         "weapon reach, ability and properties survive parsing");

  std::string broken_error;
  const std::optional<dnd::EquipmentCatalog> broken =
      dnd::ParseEquipmentContent(
          "format = 1\n[weapon x]\nname = X\n"
          "damage = 1d8\ntype = slashing\nability = str\n"
          "dex_cap = -2\n",
          broken_error);
  Expect(!broken.has_value() && !broken_error.empty(),
         "a broken equipment file reports a line");

  // КД из доспеха и щита; старый лист остаётся ручным.
  dnd::Token hero;
  hero.abilities = dnd::AbilityScores{.strength = 10,
                                      .dexterity = 16,
                                      .constitution = 12,
                                      .intelligence = 10,
                                      .wisdom = 10,
                                      .charisma = 10};
  hero.ability_mode = true;
  hero.ac = 13;
  Expect(dnd::EffectiveArmorClass(hero) == 13,
         "the manual armour class stays without equipment");
  hero.auto_ac = true;
  Expect(dnd::EffectiveArmorClass(hero) == 13,
         "an unarmoured character uses 10 + Dexterity");
  hero.armor = dnd::ArmorProfile{
      .name = "Кожаный доспех", .ac_base = 11, .dex_cap = -1, .weight_lb = 10};
  Expect(dnd::EffectiveArmorClass(hero) == 14,
         "light armour keeps the full Dexterity modifier");
  hero.armor = dnd::ArmorProfile{.name = "Кольчужная рубаха",
                                 .ac_base = 13,
                                 .dex_cap = 2,
                                 .weight_lb = 20};
  Expect(dnd::EffectiveArmorClass(hero) == 15,
         "medium armour caps the Dexterity modifier");
  hero.armor = dnd::ArmorProfile{.name = "Кольчуга",
                                 .ac_base = 16,
                                 .dex_cap = 0,
                                 .strength_req = 13,
                                 .stealth_disadvantage = true,
                                 .weight_lb = 55};
  Expect(dnd::EffectiveArmorClass(hero) == 16 &&
             dnd::ArmorSpeedPenaltyCells(hero) == 1,
         "heavy armour ignores Dexterity and slows a weak wearer");
  hero.abilities.strength = 13;
  Expect(dnd::ArmorSpeedPenaltyCells(hero) == 0,
         "enough Strength removes the heavy armour penalty");
  hero.shield = true;
  Expect(dnd::EffectiveArmorClass(hero) == 18 &&
             dnd::ArmorStealthDisadvantage(hero) &&
             dnd::SkillCheckDisadvantage(hero, dnd::Skill::kStealth) &&
             !dnd::SkillCheckDisadvantage(hero, dnd::Skill::kAthletics),
         "the shield adds two and scale mail costs Stealth");

  // Профиль атаки: фехтовальное оружие берёт лучшую характеристику.
  dnd::Token fighter = hero;
  fighter.shield = false;
  fighter.armor = dnd::ArmorProfile{};
  fighter.attacks = {
      dnd::AttackProfile{.name = "Рапира",
                         .ability = dnd::WeaponAbility::kFinesse,
                         .damage = "1d8",
                         .damage_type = dnd::DamageType::kPiercing,
                         .reach_cells = 1,
                         .weight_lb = 2}};
  fighter.attack_index = 0;
  fighter.xp = 0;
  const dnd::AttackDamageProfile rapier = dnd::AttackDamageFor(fighter);
  Expect(rapier.valid && rapier.expression.modifier == 3 &&
             rapier.type == dnd::DamageType::kPiercing,
         "finesse adds the better ability modifier to damage");
  Expect(dnd::AttackBonusFor(fighter) == 5,
         "finesse adds the modifier and proficiency to the attack");
  Expect(dnd::IsAttackInReach(fighter, 1) && !dnd::IsAttackInReach(fighter, 2),
         "a dagger reaches one cell only");

  fighter.attacks.front() = dnd::AttackProfile{
      .name = "Глефа",
      .ability = dnd::WeaponAbility::kStrength,
      .damage = "1d10",
      .damage_type = dnd::DamageType::kSlashing,
      .reach_cells = 2,
      .properties = static_cast<dnd::WeaponProperties>(
          dnd::WeaponProperty::kReach | dnd::WeaponProperty::kTwoHanded),
      .weight_lb = 6};
  Expect(dnd::IsAttackInReach(fighter, 2) && !dnd::IsAttackInReach(fighter, 3),
         "the Reach property adds a second cell");
  Expect(dnd::AttackNormalRangeCells(fighter) == 0,
         "melee weapons have no normal range");

  fighter.attacks.front() = dnd::AttackProfile{
      .name = "Короткий лук",
      .ability = dnd::WeaponAbility::kDexterity,
      .damage = "1d6",
      .damage_type = dnd::DamageType::kPiercing,
      .reach_cells = 1,
      .normal_range_cells = 16,
      .long_range_cells = 64,
      .properties = static_cast<dnd::WeaponProperties>(
          dnd::WeaponProperty::kAmmunition | dnd::WeaponProperty::kTwoHanded),
      .weight_lb = 2};
  Expect(dnd::AttackNormalRangeCells(fighter) == 16 &&
             dnd::IsAttackInReach(fighter, 64) &&
             !dnd::IsAttackInReach(fighter, 65),
         "a bow reaches its long range but no farther");

  // Безоружный удар в режиме характеристик и старый ручной лист.
  dnd::Token unarmed = fighter;
  unarmed.attacks.clear();
  const dnd::AttackDamageProfile fists = dnd::AttackDamageFor(unarmed);
  Expect(fists.valid && fists.expression.modifier == 1 &&
             fists.type == dnd::DamageType::kBludgeoning &&
             dnd::AttackBonusFor(unarmed) == 3 &&
             dnd::IsAttackInReach(unarmed, 1),
         "an unarmed strike deals 1 + Strength and uses proficiency");
  unarmed.ability_mode = false;
  unarmed.attack_bonus = 7;
  unarmed.damage = "2d6+1";
  unarmed.attack_range = 3;
  Expect(dnd::AttackBonusFor(unarmed) == 7 &&
             dnd::AttackNormalRangeCells(unarmed) == 3,
         "the manual sheet keeps its attack numbers");

  // Лёгкое оружие: бонусная атака не прибавляет положительный модификатор
  // характеристики (2024), обычная — прибавляет.
  dnd::Token light = fighter;
  light.abilities.strength = 14;
  light.abilities.dexterity = 10;
  light.attacks = {dnd::AttackProfile{
      .name = "Кинжал",
      .ability = dnd::WeaponAbility::kFinesse,
      .damage = "1d4",
      .damage_type = dnd::DamageType::kPiercing,
      .reach_cells = 1,
      .properties =
          static_cast<dnd::WeaponProperties>(dnd::WeaponProperty::kLight),
      .weight_lb = 1}};
  light.attack_index = 0;
  const dnd::AttackDamageProfile swing = dnd::AttackDamageFor(light);
  const dnd::AttackDamageProfile off_hand = dnd::AttackDamageFor(light, true);
  Expect(swing.expression.modifier == 2 && off_hand.expression.modifier == 0,
         "the light bonus attack drops the positive ability modifier");

  // Перегруз: сверх 15 × Сила фунтов.
  dnd::Token loaded = hero;
  loaded.abilities.strength = 10;
  loaded.armor = dnd::ArmorProfile{.name = "Латы",
                                   .ac_base = 18,
                                   .dex_cap = 0,
                                   .strength_req = 15,
                                   .weight_lb = 65};
  loaded.shield = true;
  loaded.items = {
      dnd::ItemEntry{.name = "Мешок", .quantity = 2, .weight_lb = 40}};
  Expect(dnd::CarriedWeightPounds(loaded) == 151 && dnd::IsEncumbered(loaded),
         "armour, shield and items count toward the carried weight");

  // Доспех отменяет помеху Скрытности и снижает скорость через условия.
  loaded.speed = 9;
  Expect(dnd::EffectiveSpeedCells(loaded) == dnd::SpeedToCells(9) - 1,
         "heavy armour slows a weak wearer's speed");

  // Редактор берёт предметы теми же функциями, что и сервер: оружие
  // добавляется в руки, доспех включает авто-КД.
  dnd::Token edited;
  const dnd::WeaponTemplate club{
      .id = "club",
      .profile =
          dnd::AttackProfile{.name = "Дубина",
                             .damage = "1d4",
                             .damage_type = dnd::DamageType::kBludgeoning,
                             .reach_cells = 1,
                             .weight_lb = 2}};
  dnd::ApplyWeaponTemplate(edited, club);
  dnd::ApplyWeaponTemplate(edited, club);
  Expect(edited.attacks.size() == 1 && edited.attack_index == 0,
         "the editor selects an already held weapon instead of duplicating it");
  const dnd::ArmorTemplate leather{
      .id = "leather",
      .profile = dnd::ArmorProfile{.name = "Кожаный доспех",
                                   .ac_base = 11,
                                   .dex_cap = -1,
                                   .weight_lb = 10}};
  dnd::ApplyArmorTemplate(edited, leather);
  Expect(edited.armor.name == "Кожаный доспех" && edited.auto_ac,
         "the editor turns on the automatic armour class");
  const dnd::ArmorTemplate shield_item{
      .id = "shield",
      .profile = dnd::ArmorProfile{
          .name = "Щит", .ac_base = 2, .shield = true, .weight_lb = 6}};
  dnd::ApplyArmorTemplate(edited, shield_item);
  Expect(edited.shield && edited.armor.name == "Кожаный доспех",
         "the shield is a separate slot from the armour");
}


auto TestEquipmentCommands() -> void {
  // Игрок с характеристиками, без оружия и доспеха.
  const dnd::GameSnapshot base{
      .map = dnd::GridMap(6, 3),
      .tokens =
          {
              dnd::Token{.id = 1,
                         .name = "hero",
                         .owner = "hero",
                         .hp = 30,
                         .max_hp = 30,
                         .attack_bonus = 0,
                         .kind = dnd::TokenKind::kPlayer,
                         .cell = CellAt(0, 0),
                         .abilities = dnd::AbilityScores{.strength = 16,
                                                         .dexterity = 14,
                                                         .constitution = 12,
                                                         .intelligence = 10,
                                                         .wisdom = 10,
                                                         .charisma = 10},
                         .ability_mode = true},
              dnd::Token{.id = 2,
                         .name = "dummy",
                         .owner = "dm",
                         .hp = 1000,
                         .max_hp = 1000,
                         .ac = 5,
                         .kind = dnd::TokenKind::kMonster,
                         .cell = CellAt(2, 0)},
          },
      .next_token_id = 3,
  };
  dnd::GameServer server(base, 6, 11);

  const dnd::CommandOutcome glaive = server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "glaive"}, "hero", false);
  Expect(glaive.accepted, "the owner equips a weapon from the catalog");
  Expect(TokenOf(server.State(), 1).attacks.size() == 1 &&
             TokenOf(server.State(), 1).attacks.front().name == "Глефа",
         "the weapon profile is copied into the token");
  const dnd::CommandOutcome shield =
      server.HandleCommand(dnd::SetShield{.id = 1, .on = true}, "hero", false);
  Expect(!shield.accepted,
         "a shield is refused while wielding a two-handed weapon");
  const dnd::CommandOutcome sword = server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "longsword"}, "hero", false);
  Expect(sword.accepted && TokenOf(server.State(), 1).attacks.size() == 2,
         "a second weapon joins the attack profiles");
  const dnd::CommandOutcome equip_again = server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "longsword"}, "hero", false);
  Expect(equip_again.accepted && TokenOf(server.State(), 1).attacks.size() == 2,
         "re-equipping the same weapon only selects its profile");
  const dnd::CommandOutcome shield_ok =
      server.HandleCommand(dnd::SetShield{.id = 1, .on = true}, "hero", false);
  Expect(shield_ok.accepted && TokenOf(server.State(), 1).shield,
         "a one-handed weapon allows the shield");
  const dnd::CommandOutcome armor = server.HandleCommand(
      dnd::SetArmor{.id = 1, .item_id = "chain-mail", .shield = false}, "hero",
      false);
  Expect(armor.accepted &&
             TokenOf(server.State(), 1).armor.name == "Кольчуга" &&
             TokenOf(server.State(), 1).auto_ac,
         "armour turns on the automatic armour class");
  Expect(dnd::EffectiveArmorClass(TokenOf(server.State(), 1)) == 18,
         "chain mail and a shield give КД 18");

  // Чужой токен: владелец не он, и DM-права не выданы.
  const dnd::CommandOutcome stranger = server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "dagger"}, "villain", false);
  Expect(!stranger.accepted, "a stranger cannot re-equip another character");

  // Доспех в бою не меняется.
  dnd::GameSnapshot combat = base;
  combat.encounter = dnd::Encounter{
      .active = true, .round = 1, .order = {1, 2}, .turn_index = 0};
  dnd::GameServer combat_server(combat, 6, 12);
  const dnd::CommandOutcome combat_armor = combat_server.HandleCommand(
      dnd::SetArmor{.id = 1, .item_id = "leather", .shield = false}, "hero",
      false);
  Expect(!combat_armor.accepted, "armour does not change in combat");
  const dnd::CommandOutcome combat_weapon = combat_server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "dagger"}, "hero", false);
  Expect(combat_weapon.accepted, "the weapon changes once per turn");
  const dnd::CommandOutcome combat_again = combat_server.HandleCommand(
      dnd::EquipWeapon{.id = 1, .item_id = "rapier"}, "hero", false);
  Expect(!combat_again.accepted,
         "a second weapon change in the same turn is refused");

  // Лук: выстрел тратит боеприпас, второй без стрел запрещён.
  dnd::GameSnapshot archer = base;
  archer.tokens[0].attacks = {dnd::AttackProfile{
      .name = "Короткий лук",
      .ability = dnd::WeaponAbility::kDexterity,
      .damage = "1d6",
      .damage_type = dnd::DamageType::kPiercing,
      .reach_cells = 1,
      .normal_range_cells = 16,
      .long_range_cells = 64,
      .properties = static_cast<dnd::WeaponProperties>(
          dnd::WeaponProperty::kAmmunition | dnd::WeaponProperty::kTwoHanded),
      .weight_lb = 2}};
  archer.tokens[0].ammo = 1;
  dnd::GameServer archer_server(archer, 6, 13);
  const dnd::CommandOutcome shot = archer_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "hero", false);
  Expect(shot.accepted, "a bow shoots at the target two cells away");
  Expect(TokenOf(archer_server.State(), 1).ammo == 0 &&
             TokenOf(archer_server.State(), 1).ammo_spent == 1,
         "the shot spends one piece of ammunition");
  const dnd::CommandOutcome dry = archer_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "hero", false);
  Expect(!dry.accepted && dry.reject_reason == "нет боеприпасов",
         "an empty quiver blocks the next shot");

  // Лёгкое оружие: вторая атака бонусным действием после атаки действием.
  dnd::GameSnapshot light = combat;
  light.tokens[0].attacks = {dnd::AttackProfile{
      .name = "Кинжал",
      .ability = dnd::WeaponAbility::kFinesse,
      .damage = "1d4",
      .damage_type = dnd::DamageType::kPiercing,
      .reach_cells = 1,
      .properties =
          static_cast<dnd::WeaponProperties>(dnd::WeaponProperty::kLight),
      .weight_lb = 1}};
  light.tokens[0].action_used = true;
  light.tokens[1].cell = CellAt(1, 0);
  dnd::GameServer light_server(light, 6, 14);
  const dnd::CommandOutcome off_hand = light_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "hero", false);
  Expect(off_hand.accepted, "a light weapon allows the bonus-action attack");
  Expect(TokenOf(light_server.State(), 1).bonus_action_used,
         "the bonus attack spends the bonus action");
  const dnd::CommandOutcome third = light_server.HandleCommand(
      dnd::AttackToken{.attacker = 1, .target = 2}, "hero", false);
  Expect(!third.accepted, "the third attack waits for the next turn");

  // Выбор профиля и сериализация новых команд.
  const dnd::CommandOutcome pick = server.HandleCommand(
      dnd::SelectAttack{.id = 1, .index = 1}, "hero", false);
  Expect(pick.accepted && TokenOf(server.State(), 1).attack_index == 1,
         "SelectAttack switches the profile");
  const dnd::CommandOutcome bad_pick = server.HandleCommand(
      dnd::SelectAttack{.id = 1, .index = 9}, "hero", false);
  Expect(!bad_pick.accepted, "an out-of-range profile index is rejected");

  const std::array<dnd::Command, 4> commands{
      dnd::Command{dnd::EquipWeapon{.id = 3, .item_id = "glaive"}},
      dnd::Command{
          dnd::SetArmor{.id = 3, .item_id = "chain-mail", .shield = false}},
      dnd::Command{dnd::SetShield{.id = 3, .on = true}},
      dnd::Command{dnd::SelectAttack{.id = 3, .index = 2}},
  };
  const bool all_survive =
      std::ranges::all_of(commands, [](const dnd::Command& command) -> bool {
        const std::vector<std::uint8_t> bytes = dnd::EncodeCommand(command);
        const std::optional<dnd::Command> decoded =
            dnd::DecodeCommand(bytes.data(), bytes.size());
        if (!decoded.has_value()) {
          return false;
        }
        if (const auto* equip = std::get_if<dnd::EquipWeapon>(&*decoded);
            equip != nullptr) {
          return equip->id == 3 && equip->item_id == "glaive";
        }
        if (const auto* armor = std::get_if<dnd::SetArmor>(&*decoded);
            armor != nullptr) {
          return armor->id == 3 && armor->item_id == "chain-mail" &&
                 !armor->shield;
        }
        if (const auto* shield = std::get_if<dnd::SetShield>(&*decoded);
            shield != nullptr) {
          return shield->id == 3 && shield->on;
        }
        if (const auto* select = std::get_if<dnd::SelectAttack>(&*decoded);
            select != nullptr) {
          return select->id == 3 && select->index == 2;
        }
        return false;
      });
  Expect(all_survive, "equipment commands survive serialization");
}

}  // namespace

auto RunEquipmentTests() -> void {
  TestEquipmentRules();
  TestEquipmentCommands();
}
