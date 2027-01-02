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
#include "core/class_catalog.h"
#include "core/class_rules.h"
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
auto TestBestiary() -> void {
  const auto& bestiary = dnd::DefaultBestiary();
  Expect(bestiary.size() >= 9, "bestiary has at least nine templates");
  Expect(!bestiary.empty(), "bestiary is not empty");
  std::vector<std::string> ids;
  for (const dnd::MonsterTemplate& monster : bestiary) {
    Expect(!monster.id.empty(), "bestiary entries have ids");
    Expect(std::ranges::find(ids, monster.id) == ids.end(),
           "bestiary ids are unique");
    ids.push_back(monster.id);
  }
  if (!bestiary.empty()) {
    Expect(!bestiary.front().name.empty(), "bestiary entries have names");
    Expect(bestiary.front().ac > 0, "у записей бестиария есть КД");
    Expect(dnd::MonsterMaxHp(bestiary.front().hit_dice_count,
                             bestiary.front().hit_die,
                             bestiary.front().con_modifier) > 0,
           "bestiary entries have HP");
    Expect(!bestiary.front().damage.empty(),
           "bestiary entries have damage expressions");
  }
  for (const dnd::MonsterTemplate& monster : bestiary) {
    Expect(!monster.name.empty() && monster.ac > 0 &&
               dnd::MonsterMaxHp(monster.hit_dice_count, monster.hit_die,
                                 monster.con_modifier) > 0 &&
               !monster.damage.empty() && !monster.notes.empty(),
           "every bestiary template is complete");
  }
  // Кости шаблонов дают те же HP, что раньше стояли в блоках статов.
  constexpr std::array<int, 9> expected_hp{7, 11, 11, 13, 59, 22, 15, 5, 26};
  for (std::size_t i = 0; i < bestiary.size() && i < expected_hp.size(); ++i) {
    const dnd::MonsterTemplate& monster = bestiary[i];
    Expect(dnd::MonsterMaxHp(monster.hit_dice_count, monster.hit_die,
                             monster.con_modifier) == expected_hp[i],
           "the template's hit dice reproduce its stat block HP");
  }
  Expect(dnd::DefaultConditions().size() >= 8,
         "default conditions are available");

  // Тесту нужен повторяемый поток, а не криптостойкость.
  // NOLINTNEXTLINE(bugprone-random-generator-seed)
  std::mt19937 rng(7);
  bool saw_minimum = false;
  bool saw_maximum = false;
  for (int i = 0; i < 200; ++i) {
    const int size = dnd::MonsterGroupSize(rng);
    Expect(size >= dnd::kMinMonsterGroup && size <= dnd::kMaxMonsterGroup,
           "group size stays within 3..5");
    saw_minimum = saw_minimum || size == dnd::kMinMonsterGroup;
    saw_maximum = saw_maximum || size == dnd::kMaxMonsterGroup;
  }
  Expect(saw_minimum && saw_maximum, "group size covers the whole range");

  dnd::GridMap map(6, 6);
  map.SetBlocked(CellAt(1, 1), true);
  const std::vector<dnd::Token> tokens{
      dnd::Token{.id = 1, .name = "hero", .cell = CellAt(3, 3)},
  };
  const std::vector<dnd::Cell> cells =
      dnd::MonsterGroupCells(map, CellAt(3, 3), 3, tokens);
  Expect(cells.empty(), "a group cannot start on an occupied cell");

  const std::vector<dnd::Cell> around =
      dnd::MonsterGroupCells(map, CellAt(2, 2), 4, tokens);
  Expect(around.size() == 4 && around.front() == CellAt(2, 2),
         "the group starts at the cursor and fills the neighbourhood");
  Expect(std::ranges::find(around, CellAt(1, 1)) == around.end(),
         "walls are skipped when placing a group");
  Expect(std::ranges::find(around, CellAt(3, 3)) == around.end(),
         "tokens are skipped when placing a group");

  const std::vector<dnd::Cell> squeezed =
      dnd::MonsterGroupCells(dnd::GridMap(1, 1), CellAt(0, 0), 5, {});
  Expect(squeezed.size() == 1, "a tiny map fits only the cursor cell");
  Expect(dnd::MonsterGroupCells(map, CellAt(9, 9), 3, {}).empty(),
         "an off-map origin places nothing");
}

// Контент лежит рядом с exe: post-build CMake копирует его в каталог сборки,
// поэтому ctest находит файл по относительному пути; запасные пути нужны,
// если тест запускают из корня репозитория.

auto TestContentParser() -> void {
  const std::string shipped = ReadContentAsset();
  Expect(!shipped.empty(), "the shipped content file is readable");

  dnd::ContentFile file;
  std::string error;
  Expect(dnd::ParseContent(shipped, dnd::MonsterContentSchemas(), file, error),
         "the shipped content parses");
  Expect(file.format == 1 && file.sections.size() == 9,
         "the shipped content has format 1 and nine monsters");
  Expect(file.sections.front().id == "goblin" &&
             file.sections.front().Find("name") != nullptr &&
             file.sections.front().Find("name")->value == "Гоблин",
         "a section carries its id and values");

  const std::string with_bom =
      "\xEF\xBB\xBF"
      "format = 1\r\n"
      "# комментарий\r\n"
      "[monster test]\r\n"
      "name = Тест\r\n";
  dnd::ContentFile bom_file;
  Expect(dnd::ParseContent(with_bom, dnd::MonsterContentSchemas(), bom_file,
                           error),
         "BOM and CRLF are accepted");
  Expect(
      bom_file.sections.size() == 1 && bom_file.sections.front().id == "test",
      "BOM does not leak into the first key");

  dnd::ContentFile bad_file;
  error.clear();
  Expect(!dnd::ParseContent("format = 1\n[monster test]\narmor = 15\n",
                            dnd::MonsterContentSchemas(), bad_file, error) &&
             error.find("строка 3") != std::string::npos &&
             error.find("armor") != std::string::npos,
         "an unknown key is an error with a line number");

  error.clear();
  Expect(!dnd::ParseContent("[monster test]\nname = x\n",
                            dnd::MonsterContentSchemas(), bad_file, error) &&
             !error.empty(),
         "format is required");

  error.clear();
  Expect(!dnd::ParseContent("format = 1\n[spell fireball]\nname = x\n",
                            dnd::MonsterContentSchemas(), bad_file, error),
         "an unknown section type is rejected");

  error.clear();
  Expect(!dnd::ParseContent("format = 1\n[monster test]\nname = x\nname = y\n",
                            dnd::MonsterContentSchemas(), bad_file, error),
         "a repeated key is rejected");
}

auto TestMonsterCatalog() -> void {
  const std::string shipped = ReadContentAsset();
  std::string error;
  const auto monsters = dnd::ParseMonsterContent(shipped, error);
  Expect(monsters.has_value() && monsters->size() == 9,
         "the shipped file gives nine monsters");
  if (monsters.has_value()) {
    std::vector<std::string> ids;
    for (const dnd::MonsterTemplate& monster : *monsters) {
      Expect(!monster.id.empty() && !monster.name.empty() && monster.ac > 0 &&
                 monster.hit_dice_count > 0 && !monster.damage.empty(),
             "every shipped monster is complete");
      Expect(std::ranges::find(ids, monster.id) == ids.end(),
             "shipped monster ids are unique");
      ids.push_back(monster.id);
    }
    const auto skeleton = std::ranges::find_if(
        *monsters, [](const dnd::MonsterTemplate& monster) -> bool {
          return monster.id == "skeleton";
        });
    Expect(skeleton != monsters->end() &&
               skeleton->vulnerable ==
                   dnd::DamageTypeBit(dnd::DamageType::kBludgeoning) &&
               skeleton->immune == dnd::DamageTypeBit(dnd::DamageType::kPoison),
           "shipped defences are parsed");
  }

  const std::string minimal{MinimalMonsterContent()};
  const auto parsed = dnd::ParseMonsterContent(minimal, error);
  Expect(parsed.has_value() && parsed->size() == 1 &&
             parsed->front().id == "x" && parsed->front().hit_die == 8,
         "a minimal monster parses");

  const auto fails = [](const std::string& text) -> bool {
    std::string parse_error;
    return !dnd::ParseMonsterContent(text, parse_error).has_value() &&
           !parse_error.empty();
  };
  std::string broken_die = minimal;
  broken_die.replace(broken_die.find("d8"), 2, "d7");
  Expect(fails(broken_die), "unknown hit dice are rejected");
  std::string broken_damage = minimal;
  broken_damage.replace(broken_damage.find("1d6"), 3, "2x6");
  Expect(fails(broken_damage), "broken damage expressions are rejected");
  Expect(fails(minimal + "resist = пух\n"),
         "unknown damage types are rejected");
  const std::string duplicate =
      minimal + minimal.substr(minimal.find("[monster x]"));
  Expect(fails(duplicate), "duplicate monster ids are rejected");
  std::string empty_name = minimal;
  empty_name.replace(empty_name.find("name = X"), 8, "name = ");
  Expect(fails(empty_name), "empty monster names are rejected");
}

auto TestBuiltinMatchesShipped() -> void {
  const std::string shipped = ReadContentAsset();
  std::string error;
  const auto monsters = dnd::ParseMonsterContent(shipped, error);
  Expect(monsters.has_value(), "the shipped file parses for the comparison");
  if (!monsters.has_value()) {
    return;
  }
  const auto& builtin = dnd::DefaultBestiary();
  Expect(monsters->size() == builtin.size(),
         "the shipped file lists every built-in monster");
  for (std::size_t i = 0; i < builtin.size() && i < monsters->size(); ++i) {
    const dnd::MonsterTemplate& a = builtin[i];
    const dnd::MonsterTemplate& b = (*monsters)[i];
    Expect(a.id == b.id && a.name == b.name && a.ac == b.ac &&
               a.hit_die == b.hit_die && a.con_modifier == b.con_modifier &&
               a.hit_dice_count == b.hit_dice_count && a.speed == b.speed &&
               a.attack_bonus == b.attack_bonus &&
               a.save_bonus == b.save_bonus && a.damage == b.damage &&
               a.notes == b.notes && a.attack_range == b.attack_range &&
               a.resist == b.resist && a.vulnerable == b.vulnerable &&
               a.immune == b.immune,
           "the built-in bestiary matches the shipped content");
  }
}

auto TestClassCatalog() -> void {
  const auto text = ReadContentAsset("classes.dndcontent");
  std::string error;
  const auto classes = dnd::ParseClassContent(text, error);
  Expect(classes && classes->size() == 3 && error.empty(),
         "Три класса поставки");
  if (!classes || classes->size() != 3) {
    return;
  }
  const auto& fighter = classes->at(0);
  Expect(
      fighter.id == "fighter" && fighter.hit_die == 10 &&
          fighter.saves == (dnd::AbilitySaveBit(dnd::Ability::kStrength) |
                            dnd::AbilitySaveBit(dnd::Ability::kConstitution)) &&
          std::ranges::count(fighter.features, dnd::ClassEffect::kAsi,
                             &dnd::ClassFeature::effect) == 6 &&
          fighter.features.back().attacks == 4,
      "Повышения и атаки воина");
  const auto& barbarian = classes->at(1);
  Expect(barbarian.hit_die == 12 && !barbarian.features.empty() &&
             barbarian.features.front().ability == dnd::Ability::kConstitution,
         "Защита варвара");
  const auto& wizard = classes->at(2);
  Expect(wizard.spellcasting == dnd::Ability::kIntelligence &&
             wizard.slots[0][0] == 2 && wizard.slots[4][2] == 2 &&
             wizard.slots[10] == wizard.slots[11] && wizard.slots[19][8] == 1 &&
             wizard.slots[19][6] == 2,
         "Ячейки волшебника с 1 по 20 уровень");
  const auto reject = [&](std::string_view from, std::string_view to) -> void {
    auto bad = text;
    bad.replace(bad.find(from), from.size(), to);
    Expect(!dnd::ParseClassContent(bad, error) &&
               error.find("строка") != std::string::npos,
           "Ошибка класса с номером строки");
  };
  reject("barbarian", "fighter");
  reject("class = fighter", "class = missing");
  reject("class = fighter", "class = wizard\nfeatures = 3:unknown");
  reject("subclass champion", "subclass evoker");
  Expect(!dnd::ParseClassContent(text + "\nfeatures = 2:asi\n", error),
         "Эффект до открытия подкласса запрещён");
  reject("d10", "d4");
  reject("str con", "str str");
  reject("skill_options = acrobatics", "skill_options = unknown");
  reject("skills = 2", "skills = 0");
  reject("4:asi", "21:asi");
  reject("4:asi", "4:unknown");
  reject("4:asi", "4:asi 4:asi");
  reject("1:spell_slots", "1:asi");
  reject("1 1:2", "2 1:2");
  reject("1 1:2", "1 1:2 1:3");
  reject("1 1:2", "1 1:0");
}

auto TestCharacterChoices() -> void {
  dnd::Token hero{.id = 1, .owner = "Alice", .kind = dnd::TokenKind::kPlayer};
  dnd::GameServer server({.tokens = {hero}}, 6);
  const auto choose = [&](const std::string& action,
                          const std::string& actor = "Alice") -> bool {
    return server
        .HandleCommand(dnd::Say{.text = "/choose 1 " + action}, actor, false)
        .accepted;
  };
  Expect(!choose("/class fighter 9", "Bob") && !choose("/class fighter 1") &&
             !choose("/class fighter 5") && !choose("/class missing 9"),
         "Права, число навыков и ID класса");
  Expect(choose("/class fighter 9") && !choose("/class wizard 9") &&
             !choose("/subclass champion"),
         "Один класс и ограничение уровня подкласса");
  Expect(choose("/species tiefling") && choose("/background farmer") &&
             !choose("/feat resilient_wis"),
         "Происхождение и отказ без повышения");
  Expect(server.HandleCommand(dnd::AwardXp{.id = 1, .amount = 6500}, "", true)
                 .accepted &&
             !choose("/subclass evoker") && choose("/subclass champion") &&
             !choose("/asi 06") && choose("/asi 01") &&
             !choose("/feat resilient_wis"),
         "Подкласс своего класса и единый бюджет");
  const auto updated = server.Snapshot().tokens.front();
  Expect(updated.abilities.strength == 12 &&
             updated.abilities.dexterity == 11 &&
             dnd::AttacksPerAction(updated) == 2,
         "Два повышения по одному очку и вторая атака");
  dnd::GameServer empty({}, 6);
  const dnd::Say create{.text = "/create 0 0 wizard 36 halfling farmer"};
  Expect(!empty.HandleCommand(create, "Alice", false).accepted &&
             !empty
                  .HandleCommand(
                      dnd::Say{.text = "/create 0 0 fighter 3 halfling farmer"},
                      "", true)
                  .accepted &&
             empty.Snapshot().tokens.empty(),
         "Отказ не оставляет незавершённого персонажа");
  Expect(empty.HandleCommand(create, "", true).accepted &&
             empty.Snapshot().tokens.front().slots_max[0] == 2,
         "Создание волшебника с ячейками");
}

auto TestOrigins() -> void {
  std::string error;
  dnd::OriginCatalog catalog;
  const auto classes = dnd::ParseClassContent(
      ReadContentAsset("classes.dndcontent"), error, {}, &catalog);
  Expect(classes && catalog.species.size() == 2 && catalog.feats.size() == 3,
         "Поставка происхождений");
  if (!classes || classes->empty()) {
    return;
  }
  const auto& fighter = classes->front();
  dnd::Token hero;
  hero.kind = dnd::TokenKind::kPlayer;
  hero.class_name = fighter.name;
  dnd::ApplyClass(hero, fighter);
  Expect(dnd::ChooseSpecies(hero, catalog, "tiefling") && hero.speed == 6 &&
             hero.resist != 0 && hero.darkvision_cells == 12 &&
             !dnd::ChooseSpecies(hero, catalog, "halfling"),
         "Вид и защиты");
  Expect(dnd::ChooseBackground(hero, catalog, "farmer") && hero.max_hp == 13 &&
             hero.abilities.strength == 11 &&
             hero.abilities.constitution == 12 && hero.skill_proficiency != 0 &&
             hero.feats.size() == 1 &&
             !dnd::ChooseBackground(hero, catalog, "farmer"),
         "Предыстория и черта происхождения");
  Expect(!dnd::TakeFeat(hero, catalog, "resilient_wis"), "Нет повышений");
  hero.xp = dnd::XpForLevel(4);
  hero.hp -= 3;
  dnd::ApplyClass(hero, fighter);
  dnd::ApplyClass(hero, fighter);
  Expect(
      hero.max_hp == 40 && hero.hp == 37 && hero.abilities.constitution == 12,
      "Бонус HP на каждом уровне без повторного начисления");
  Expect(!dnd::TakeFeat(hero, catalog, "tough") &&
             !dnd::TakeFeat(hero, catalog, "fortitude") &&
             dnd::AsiPending(hero) == 1,
         "Дубликат и ранний дар не тратят повышение");
  auto alternate = hero;
  const auto con = dnd::Ability::kConstitution;
  const auto str = dnd::Ability::kStrength;
  Expect(dnd::SpendAsi(alternate, con, con) &&
             alternate.abilities.constitution == 14 && alternate.max_hp == 44 &&
             !dnd::SpendAsi(alternate, str, str),
         "Два очка в Телосложение и пересчёт HP");
  alternate = hero;
  alternate.abilities.constitution = 20;
  Expect(!dnd::SpendAsi(alternate, str, con) &&
             alternate.abilities.strength == 11 &&
             dnd::SpendAsi(alternate, str, dnd::Ability::kDexterity) &&
             alternate.abilities.strength == 12 &&
             alternate.abilities.dexterity == 11,
         "Раздельное повышение применяется целиком");
  hero.abilities.wisdom = 20;
  Expect(!dnd::TakeFeat(hero, catalog, "resilient_wis") &&
             dnd::AsiPending(hero) == 1,
         "Предел характеристики");
  hero.abilities.wisdom = 10;
  Expect(dnd::TakeFeat(hero, catalog, "resilient_wis") &&
             hero.abilities.wisdom == 11 &&
             (hero.save_proficiency &
              dnd::AbilitySaveBit(dnd::Ability::kWisdom)) != 0 &&
             dnd::AsiPending(hero) == 0,
         "Черта за повышение");
  hero.xp = dnd::XpForLevel(19);
  dnd::ApplyClass(hero, fighter);
  Expect(dnd::TakeFeat(hero, catalog, "fortitude"), "Дар за 19 уровень");
  dnd::ApplyClass(hero, fighter);
  catalog.feats["another"] = catalog.feats.at("fortitude");
  catalog.feats.at("another").effects.name = "Другой дар";
  Expect(!dnd::TakeFeat(hero, catalog, "another"), "Один дар после пересчёта");
  for (const auto* bad : {
           "[feat tough]\nname = Замена\ncategory = general",
           "[feat bad]\nname = Черта\ncategory = general\nbonuses = str:1 "
           "str:2",
           "[species bad]\nname = Вид\nsize = medium\nspeed = 9\nresist = "
           "unknown",
       }) {
    Expect(!dnd::ParseClassContent(std::string("format = 1\n") + bad, error, {},
                                   &catalog) &&
               catalog.feats.at("tough").effects.hp_per_level == 2,
           "Ошибка отменяет замену каталога");
  }
}

auto TestLevelHpByClass() -> void {
  std::string error;
  const auto classes =
      dnd::ParseClassContent(ReadContentAsset("classes.dndcontent"), error);
  if (!classes) {
    Expect(false, "Каталог для проверки HP");
    return;
  }
  auto entry = classes->front();
  for (const int die : {6, 8, 10, 12}) {
    entry.hit_die = die;
    dnd::Token hero{
        .hp = 8,
        .kind = dnd::TokenKind::kPlayer,
        .class_name = entry.name,
    };
    hero.abilities.constitution = 14;
    for (int level = 1; level <= 20; ++level) {
      hero.xp = dnd::XpForLevel(level);
      dnd::ApplyClass(hero, entry);
      const int hp = die + 2 + (level - 1) * (die / 2 + 3);
      Expect(hero.max_hp == hp && hero.hp == hp - 2 &&
                 hero.save_proficiency == entry.saves,
             "Кость класса и Телосложение сохраняют полученный урон");
    }
  }
}

auto TestFeatures() -> void {
  dnd::Token hero{
      .id = 1,
      .name = "Герой",
      .kind = dnd::TokenKind::kPlayer,
      .class_name = "Волшебник",
  };
  hero.slots_used[0] = 1;
  dnd::GameServer server({.tokens = {hero}}, 6);
  Expect(server.Snapshot().tokens.front().slots_max[0] == 2,
         "Ячейки первого уровня");
  const auto outcome = server.HandleCommand(
      dnd::AwardXp{.id = 1, .amount = dnd::XpForLevel(5)}, "DM", true);
  const auto wizard = server.Snapshot().tokens.front();
  Expect(outcome.accepted && wizard.slots_max[2] == 2 &&
             wizard.slots_used[0] == 1 && wizard.max_hp == 22 &&
             dnd::AsiPending(wizard) == 1,
         "Переход сразу на пятый уровень");
  Expect(std::ranges::any_of(
             outcome.events,
             [](const dnd::Event& event) -> bool {
               const auto* change = std::get_if<dnd::TokenUpdated>(&event);
               return change != nullptr && change->token.slots_max[2] == 2;
             }),
         "Событие включает новые ячейки");
  hero.class_name = "Варвар";
  hero.abilities.dexterity = 14;
  hero.abilities.constitution = 16;
  hero.shield = true;
  server.Reset({.tokens = {hero}});
  auto barbarian = server.Snapshot().tokens.front();
  Expect(dnd::EffectiveArmorClass(barbarian) == 17, "Защита варвара со щитом");
  barbarian.armor.name = "Латы";
  barbarian.armor.ac_base = 18;
  barbarian.armor.dex_cap = 0;
  Expect(dnd::EffectiveArmorClass(barbarian) == 20,
         "Доспех исключает защиту варвара");

  std::string error;
  const auto base =
      dnd::ParseClassContent(ReadContentAsset("classes.dndcontent"), error);
  if (!base) {
    Expect(false, "База для подкласса");
    return;
  }
  auto local = dnd::ParseClassContent(
      "format = 1\n[subclass adept]\nclass = fighter\nname = Адепт\nfeatures = "
      "3:spell_slots\nspellcasting = wis\nslots = 3 1:2\n",
      error, *base);
  if (!local) {
    Expect(false, "Локальный подкласс ссылается на поставку");
    return;
  }
  server.SetClassCatalog(std::move(*local));
  hero.class_name = "Воин";
  hero.subclass_name = "Адепт";
  hero.slots_used = {};
  server.Reset({.tokens = {hero}});
  Expect(server.Snapshot().tokens.front().slots_max[0] == 0,
         "Подкласс ещё закрыт");
  const auto result = server.HandleCommand(
      dnd::AwardXp{.id = 1, .amount = dnd::XpForLevel(6)}, "DM", true);
  const auto fighter = server.Snapshot().tokens.front();
  Expect(result.accepted && fighter.slots_max[0] == 2 &&
             fighter.casting_ability == dnd::Ability::kWisdom &&
             dnd::AttacksPerAction(fighter) == 2 &&
             dnd::AsiPending(fighter) == 2,
         "Эффекты класса и подкласса");
  Expect(std::ranges::count_if(
             result.events,
             [](const dnd::Event& event) -> bool {
               const auto* log = std::get_if<dnd::LogLineAdded>(&event);
               return log != nullptr &&
                      log->line.text.find("требуется выбор") !=
                          std::string::npos;
             }) == 2,
         "Журнал напоминает о выборе на 4 и 6 уровнях");
}

constexpr std::array kAsiLevels = {6, 8, 12, 14, 16};
constexpr std::array kAttackLevels = {5, 11, 20};

auto TestAsiBudget() -> void {
  dnd::Token hero{
      .id = 1,
      .kind = dnd::TokenKind::kPlayer,
      .class_name = "Воин",
  };
  dnd::GameServer server({}, 6);
  for (int level = 1; level <= 20; ++level) {
    hero.xp = dnd::XpForLevel(level);
    hero.asi_taken = level >= 4 ? 1 : 0;
    server.Reset({.tokens = {hero}});
    const auto fighter = server.Snapshot().tokens.front();
    const auto reached = [level](int target) -> bool {
      return level >= target;
    };
    Expect(dnd::AsiPending(fighter) ==
                   std::ranges::count_if(kAsiLevels, reached) &&
               dnd::HasEpicBoon(fighter) == (level >= 19) &&
               dnd::AttacksPerAction(fighter) ==
                   1 + std::ranges::count_if(kAttackLevels, reached),
           "Рубежи воина и уже потраченное повышение");
  }
}

auto TestAsiDraft() -> void {
  using dnd::Ability;
  const dnd::Token hero{
      .id = 1,
      .xp = dnd::XpForLevel(6),
      .kind = dnd::TokenKind::kPlayer,
      .abilities =
          {
              .strength = 18,
              .dexterity = 19,
              .constitution = 20,
              .intelligence = 30,
          },
      .class_name = "Воин",
  };
  dnd::GameServer server({.tokens = {hero}}, 6);
  const auto token = server.Snapshot().tokens.front();
  const auto& scores = token.abilities;
  dnd::AsiDraft draft;
  draft.Decrease(Ability::kStrength);
  Expect(dnd::CanAllocateAsi(token) && draft.Remaining() == 2 &&
             !draft.Choice() &&
             !draft.CanIncrease(scores, Ability::kConstitution) &&
             !draft.CanIncrease(scores, Ability::kIntelligence),
         "Два очка на одно повышение, включая случай со значениями от 20");
  draft.Increase(scores, Ability::kDexterity);
  draft.Increase(scores, Ability::kDexterity);
  Expect(draft.Bonus(Ability::kDexterity) == 1 && draft.Remaining() == 1 &&
             !draft.Choice(),
         "Значение 19 принимает одно очко, неполное повышение недоступно");
  draft.Increase(scores, Ability::kStrength);
  draft.Increase(scores, Ability::kWisdom);
  const auto split = draft.Choice();
  Expect(split && split->id == "10" && draft.Bonus(Ability::kWisdom) == 0,
         "Два разных значения и запрет третьего очка");
  draft.Decrease(Ability::kDexterity);
  Expect(!draft.Choice() && draft.Remaining() == 1,
         "Возврат очка снова блокирует подтверждение");
  draft.Increase(scores, Ability::kStrength);
  const auto same = draft.Choice();
  Expect(same && same->id == "00" && scores.strength == 18 &&
             server
                 .HandleCommand(
                     dnd::Say{
                         .text = "/choose 1 " + same->action + " " + same->id,
                     },
                     "DM", true)
                 .accepted,
         "Два очка в одну характеристику применяются существующей командой");
  auto updated = server.Snapshot().tokens.front();
  Expect(updated.abilities.strength == 20 && dnd::AsiPending(updated) == 1,
         "Сервер применяет повышение и списывает один выбор");
  updated.abilities = {
      .strength = 20,
      .dexterity = 19,
      .constitution = 20,
      .intelligence = 30,
      .wisdom = 20,
      .charisma = 20,
  };
  Expect(!dnd::CanAllocateAsi(updated),
         "Повышение недоступно, если можно распределить только одно очко");
}

auto TestContentLibrary() -> void {
  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "dnd_core_tests_content";
  std::error_code remove_code;
  std::filesystem::remove_all(directory, remove_code);
  std::filesystem::create_directories(directory / "assets/content/local");
  const auto write = [&directory](std::string_view name,
                                  std::string_view text) -> void {
    std::ofstream file(directory / std::string(name),
                       std::ios::binary | std::ios::trunc);
    file << text;
  };

  const std::string local =
      "format = 1\n"
      "[monster goblin]\n"
      "name = Гоблин-вожак\n"
      "ac = 16\n"
      "hit_die = d6\n"
      "con = 1\n"
      "hit_dice = 3\n"
      "speed = 9\n"
      "attack = 5\n"
      "damage = 1d6+3 рубящий\n"
      "notes = Вожак\n"
      "[monster newt]\n"
      "name = Тритон\n"
      "ac = 11\n"
      "hit_die = d6\n"
      "con = 0\n"
      "hit_dice = 1\n"
      "speed = 6\n"
      "attack = 1\n"
      "damage = 1d4 колющий\n";
  write("assets/content/local/monsters.dndcontent", local);

  // Поставки нет: остаётся встроенный набор, local всё равно добавляет запись.
  const dnd::ContentLibrary missing = dnd::LoadContentLibrary(directory);
  Expect(!missing.warning.empty(), "a missing content file reports a warning");
  Expect(missing.monsters.size() == dnd::DefaultBestiary().size() + 1,
         "local content still merges over the built-in bestiary");
  const auto goblin = std::ranges::find_if(
      missing.monsters, [](const dnd::MonsterTemplate& monster) -> bool {
        return monster.id == "goblin";
      });
  Expect(goblin != missing.monsters.end() && goblin->name == "Гоблин-вожак",
         "local content overrides a built-in monster by id");

  // Поставка читается: предупреждения нет.
  write("assets/content/monsters.dndcontent", ReadContentAsset());
  write("assets/content/equipment.dndcontent",
        ReadContentAsset("equipment.dndcontent"));
  write("assets/content/spells.dndcontent",
        ReadContentAsset("spells.dndcontent"));
  Expect(missing.classes.size() == 3, "Встроенные классы без файлов");
  auto classes = ReadContentAsset("classes.dndcontent");
  write("assets/content/classes.dndcontent", classes);
  const dnd::ContentLibrary shipped = dnd::LoadContentLibrary(directory);
  Expect(shipped.warning.empty(), "a valid shipped file has no warning");
  Expect(shipped.monsters.size() == dnd::DefaultBestiary().size() + 1,
         "the shipped file and the local override merge");

  classes.replace(classes.find("Воин"), std::string("Воин").size(), "Боец");
  write("assets/content/local/classes.dndcontent", classes);
  const auto custom = dnd::LoadContentLibrary(directory);
  Expect(custom.warning.empty() && custom.classes.size() == 3 &&
             custom.classes.front().name == "Боец",
         "Локальный класс заменяет поставку");
  write("assets/content/local/classes.dndcontent",
        classes + "\n[class broken]\n");
  const auto invalid = dnd::LoadContentLibrary(directory);
  Expect(invalid.warning.find("local/classes") != std::string::npos &&
             invalid.classes.size() == 3 &&
             invalid.classes.front().name == "Воин",
         "Ошибка в конце файла отменяет всё локальное переопределение");

  // Битый файл поставки: предупреждение, встроенный набор и local целы.
  write("assets/content/monsters.dndcontent",
        "format = 1\n[monster goblin]\narmor = 1\n");
  const dnd::ContentLibrary broken = dnd::LoadContentLibrary(directory);
  Expect(!broken.warning.empty() &&
             broken.warning.find("armor") != std::string::npos,
         "a broken content file reports the line error");
  Expect(broken.monsters.size() == dnd::DefaultBestiary().size() + 1,
         "a broken file keeps the built-in bestiary and local content");

  // Лишний файл в каталоге не читается: список имён фиксирован.
  write("assets/content/extra.dndcontent", "не контент");
  const dnd::ContentLibrary extra = dnd::LoadContentLibrary(directory);
  Expect(extra.monsters.size() == broken.monsters.size(),
         "an extra content file is ignored");

  std::filesystem::remove_all(directory, remove_code);
}

auto TestTokenFromTemplate() -> void {
  const auto& bestiary = dnd::DefaultBestiary();
  const auto skeleton = std::ranges::find_if(
      bestiary, [](const dnd::MonsterTemplate& monster) -> bool {
        return monster.id == "skeleton";
      });
  Expect(skeleton != bestiary.end(), "the skeleton template exists");
  if (skeleton == bestiary.end()) {
    return;
  }
  const dnd::Token token = dnd::TokenFromTemplate(*skeleton, 42, CellAt(3, 4));
  Expect(token.id == 42 && token.cell == CellAt(3, 4) &&
             token.name == skeleton->name,
         "the token takes the template name, id and cell");
  Expect(token.owner == dnd::kDmOwner && token.kind == dnd::TokenKind::kMonster,
         "a spawned monster belongs to the DM");
  Expect(token.auto_hp &&
             token.max_hp == dnd::MonsterMaxHp(skeleton->hit_dice_count,
                                               skeleton->hit_die,
                                               skeleton->con_modifier) &&
             token.hp == token.max_hp,
         "the token derives HP from the template dice");
  Expect(token.ac == skeleton->ac && token.speed == skeleton->speed &&
             token.notes == skeleton->notes &&
             token.attack_bonus == skeleton->attack_bonus &&
             token.save_bonus == skeleton->save_bonus &&
             token.damage == skeleton->damage &&
             token.attack_range == skeleton->attack_range &&
             token.resist == skeleton->resist &&
             token.vulnerable == skeleton->vulnerable &&
             token.immune == skeleton->immune,
         "the token copies every stat, including range and defences");
}

}  // namespace

auto RunContentTests() -> void {
  TestBestiary();
  TestContentParser();
  TestMonsterCatalog();
  TestBuiltinMatchesShipped();
  TestClassCatalog();
  TestCharacterChoices();
  TestOrigins();
  TestLevelHpByClass();
  TestFeatures();
  TestAsiBudget();
  TestAsiDraft();
  TestContentLibrary();
  TestTokenFromTemplate();
}
