#pragma once

#include <cstdint>
#include <string>
#include <variant>

#include "core/aoe.h"
#include "core/damage.h"
#include "core/encounter.h"
#include "core/grid_map.h"
#include "core/map_background.h"
#include "core/skills.h"
#include "core/token.h"

namespace dnd {

// Намерения клиента, отправляемые серверу. Сервер проверяет их и превращает
// в события; команды никогда не меняют состояние клиента напрямую.
struct MoveToken {
  TokenId id = 0;
  Cell target{};
  // Ползти, не вставая из «сбит с ног»; каждый фут стоит два.
  bool crawl = false;
  // Прыжок по прямой до 10 футов: пропасть и воду можно перепрыгнуть.
  bool jump = false;
};

// Обычная строка чата, отображаемая в общем логе.
struct Say {
  std::string text;
};

// Запрос броска, например {count = 2, sides = 6} для 2d6. Бросается на
// сервере, чтобы все клиенты видели одинаковый результат.
struct RollDice {
  int count = 1;
  int sides = 20;
};

// Бросок выражения вида d20+5, 2d6+3 или adv d20+5. label — необязательная
// подпись в логе, например «Атака» или «Спасбросок».
struct RollExpression {
  std::string expression;
  std::string label;
};

// Только DM: создать токен (пустое имя заменяется автоматическим). Токены
// персонажей по умолчанию свободны, затем игрок может их забрать.
struct AddToken {
  std::string name;
  Cell cell{};
  std::string owner;
  TokenKind kind = TokenKind::kMonster;
  int max_hp = 10;
  // Кости хитов и режим «максимум HP по костям»: у персонажа уровень берётся
  // из опыта, у монстра — из hit_dice_count (core/hit_points).
  int hit_die = 8;
  int con_modifier = 0;
  int hit_dice_count = 0;
  bool auto_hp = false;
  int ac = 10;
  int speed = 9;
  std::string notes;
  int attack_bonus = 0;
  int save_bonus = 0;
  std::string damage;
  // Дальнобойная атака и защита от урона монстра из шаблона бестиария.
  int attack_range = 0;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
};

// Только DM: удалить токен.
struct RemoveToken {
  TokenId id = 0;
};

// Владелец или DM: изменить токен.
struct SetTokenHp {
  TokenId id = 0;
  int hp = 0;
};

struct SetInitiative {
  TokenId id = 0;
  int value = 0;
};

// Игрок: забрать свободного персонажа. Сервер подставляет имя игрока.
struct ClaimToken {
  TokenId id = 0;
};

// Владелец: освободить своего персонажа, чтобы можно было взять другого.
struct ReleaseToken {
  TokenId id = 0;
};

// Только DM: назначить или очистить (пустой owner) владельца токена.
struct SetTokenOwner {
  TokenId id = 0;
  std::string owner;
};

// Только DM: переименовать токен.
struct RenameToken {
  TokenId id = 0;
  std::string name;
};

// Владелец или DM: изменить максимум HP; текущее HP ограничивается им.
struct SetTokenMaxHp {
  TokenId id = 0;
  int max_hp = 10;
};

// Только DM: задать цвет токена 0xRRGGBB (0 — автоматический цвет).
struct SetTokenColor {
  TokenId id = 0;
  std::uint32_t color = 0;
};

// Владелец или DM: картинка-портрет рядом с .exe; пусто — цвет и инициалы.
struct SetTokenPortrait {
  TokenId id = 0;
  std::string portrait;
};

// Предел модификатора Телосложения в листе персонажа.
inline constexpr int kMaxConModifier = 20;

// Владелец или DM: редактировать лист персонажа или монстра в интерфейсе.
struct UpdateTokenSheet {
  TokenId id = 0;
  int ac = 10;
  int speed = 9;
  std::string notes;
  int attack_bonus = 0;
  int save_bonus = 0;
  int initiative_bonus = 0;
  std::string damage;
  int temp_hp = 0;
  // Кость хитов (d6/d8/d10/d12) и модификатор Телосложения: по ним считается
  // максимум HP в авто-режиме и прирост при повышении уровня.
  int hit_die = 8;
  int con_modifier = 0;
  // Максимум HP в ручном режиме; в авто игнорируется.
  int max_hp = 10;
  bool auto_hp = false;
  // Число костей хитов монстра; 0 — «по уровню» (у персонажей).
  int hit_dice_count = 0;
  // Дальнобойная атака в клетках (0 — без ограничения) и маски защиты.
  int attack_range = 0;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
  // Скорости плавания и лазания в клетках; 0 — их нет.
  int swim_speed = 0;
  int climb_speed = 0;
  // Тёмное зрение в клетках; 0 — его нет.
  int darkvision_cells = 0;
  // Проверки способностей: общий модификатор и маска владений навыками.
  int skill_bonus = 0;
  std::uint32_t skill_proficiency = 0;
  // Характеристики 2024, режим расчёта по ним и маска владений спасбросками.
  AbilityScores abilities{};
  bool ability_mode = false;
  std::uint32_t save_proficiency = 0;
};

// Владелец или DM: свет, который носит токен. Радиусы в клетках, 0 — свет
// выключен. Тусклый свет обычно вдвое больше яркого.
struct SetTokenLight {
  TokenId id = 0;
  int bright_cells = 0;
  int dim_cells = 0;
};

// Атака одним токеном другого: сервер бросает d20 + бонус атаки против КД
// цели и при попадании применяет урон из листа. 20 на d20 — критическое
// попадание с удвоенными костями, 1 — промах. advantage/disadvantage
// соответствуют броскам с преимуществом и помехой. reaction — атака по
// возможности вне своего хода: тратит реакцию и бьёт только соседнюю цель.
// knockout — нокаут 2024: попадание в ближнем бою оставляет цель на 1 HP без
// сознания и стабильной вместо смертельного урона.
struct AttackToken {
  TokenId attacker = 0;
  TokenId target = 0;
  bool advantage = false;
  bool disadvantage = false;
  bool reaction = false;
  bool knockout = false;
};

// Действие хода по правилам 2024. Экономику ведёт сервер: действие и
// бонусное действие сбрасываются в начале хода токена, реакция — там же.
enum class TurnActionKind : std::uint8_t {
  kDash = 0,
  kDisengage = 1,
  kDodge = 2,
  kHelp = 3,
  kHide = 4,
  kSearch = 5,
  kStudy = 6,
  kUseObject = 7,
  kReady = 8,
};

inline constexpr int kTurnActionCount = 9;

[[nodiscard]] constexpr auto IsValidTurnAction(TurnActionKind kind) -> bool {
  return static_cast<std::uint8_t>(kind) <
         static_cast<std::uint8_t>(kTurnActionCount);
}

// Владелец или DM: потратить действие на один из стандартных приёмов.
// target — союзник для «Помощи»; dc — КС для «Поиска» и «Изучения»
// (0 — КС 15 по умолчанию). Остальные приёмы target и dc игнорируют.
struct UseTurnAction {
  TokenId id = 0;
  TurnActionKind kind = TurnActionKind::kDash;
  TokenId target = 0;
  int dc = 0;
};

// Только DM: проверка способности (навыка) выбранного токена против КС.
// d20 + модификатор проверок + бонус мастерства за владение − истощение;
// «Помощь» союзнику даёт преимущество и тратится.
struct SkillCheck {
  TokenId id = 0;
  Skill skill = Skill::kPerception;
  int dc = kDefaultSkillDc;
};

// Владелец или DM: нанести урон. Временные HP принимают удар первыми, при
// нуле HP сервер ставит состояние «без сознания». Тип урона включает
// сопротивление, уязвимость и иммунитет цели; kNone — урон без типа.
struct DamageToken {
  TokenId id = 0;
  int amount = 1;
  DamageType damage_type = DamageType::kNone;
};

// Владелец или DM: вылечить токен, но не выше максимума HP.
struct HealToken {
  TokenId id = 0;
  int amount = 1;
};

// Только DM: отдых партии. Короткий (1 час) тратит кости хитов персонажей на
// восстановление HP, длинный (8 часов) — все HP, кости хитов и состояния,
// снимает временные HP. hit_dice > 0 ограничивает трату костей каждым
// персонажем, 0 — до полного HP. Отдых двигает игровое время, поэтому срочные
// состояния истекают. Длинный отдых сервер разрешает не чаще чем раз в
// 16 часов.
struct RestParty {
  bool long_rest = false;
  int hit_dice = 0;
};

// Только DM: падение выбранного токена с высоты feet (1d6 за 10 футов,
// максимум 20d6). Если урон прошёл, токен получает «сбит с ног».
struct FallToken {
  TokenId id = 0;
  int feet = 0;
};

// Только DM и только вне боя: прокрутить игровое время. Срочные состояния
// всех токенов уменьшаются на seconds, истёкшие снимаются.
struct AdvanceTime {
  int seconds = 0;
};

// Только DM: урон по токенам под текущим шаблоном области. Спасбросок
// против save_dc уменьшает урон вдвое.
struct AoeDamage {
  std::string expression;
  int save_dc = 15;
  DamageType damage_type = DamageType::kNone;
};

// Владелец или DM: спасбросок от смерти у токена с нулём HP.
struct DeathSave {
  TokenId id = 0;
};

// Только DM: проверка Медицины КС 10 стабилизирует лежачего на 0 HP.
struct Stabilize {
  TokenId id = 0;
};

// Только DM: начислить опыт одному персонажу (id) или всей партии (party).
inline constexpr int kMaxXpAward = 100000;
struct AwardXp {
  TokenId id = 0;
  int amount = 0;
  bool party = false;
};

// Владелец или DM: заменить список состояний токена.
struct UpdateTokenCombat {
  TokenId id = 0;
  std::vector<Condition> conditions;
};

// Управление боем, доступное только DM.
struct StartEncounter {};
struct EndEncounter {};
struct NextTurn {};
// Правка состава идущего боя: joined=true добавляет токена в конец раунда,
// false выводит его из боя. Инициатива при вступлении бросается заново.
struct SetEncounterComposition {
  TokenId id = 0;
  bool joined = false;
};

// DM показывает столу шаблон области; kNone убирает его с карты.
struct SetAoe {
  AoeTemplate aoe;
};

// Любой участник ставит метку «сюда»: все, включая DM, видят её на карте
// несколько секунд. Метка не меняет мир и не сохраняется.
struct PingAt {
  Cell cell{};
};

// Только DM: картинка под сеткой. Пустое image убирает подложку.
struct SetMapBackground {
  MapBackground background;
};

// Только DM: открыть столу круг клеток вокруг cell навсегда, закрыть такой
// же круг или снять все открытия. Радиус в клетках.
inline constexpr int kRevealRadiusCells = 4;
inline constexpr int kMaxRevealRadiusCells = 64;
struct RevealArea {
  Cell cell{};
  int radius = 0;
};
struct HideArea {
  Cell cell{};
  int radius = 0;
};
struct ClearRevealed {};

// Владелец или DM: взять оружие из контента по id. Пустой item_id снимает
// оружие: в режиме характеристик остаётся безоружный удар. В бою оружие
// меняется один раз за ход (Token::equip_used).
struct EquipWeapon {
  TokenId id = 0;
  std::string item_id;
};

// Владелец или DM: надеть или снять (пустой item_id) доспех. Щит меняется
// той же командой с shield=true; профиль обязан совпадать со слотом. В бою
// снаряжение не меняется: надевание по правилам 2024 занимает минуты.
struct SetArmor {
  TokenId id = 0;
  std::string item_id;
  bool shield = false;
};

// Владелец или DM: щит отдельным слотом, on=false снимает.
struct SetShield {
  TokenId id = 0;
  bool on = false;
};

// Владелец или DM: выбрать профиль атаки — индекс в списке оружия токена.
struct SelectAttack {
  TokenId id = 0;
  int index = 0;
};

// Владелец или DM: добавить заклинание из библиотеки в книгу токена по id
// (пусто — снять не даёт; дубликат по имени профиля не добавляется).
// Панель `Z` и страница листа вызывают ту же команду.
struct AddSpell {
  TokenId id = 0;
  std::string spell_id;
};

// Сотворить заклинание из книги токена: spell_index — индекс в списке
// известных (−1 — найти/добавить по spell_id из каталога), slot_level —
// уровень ячейки (0 — заговор без траты), target — цель (0 — клетка cell
// или «себя» для self_only), cell — клетка сотворения/начала площади.
struct CastSpell {
  TokenId token = 0;
  int spell_index = -1;
  int slot_level = 0;
  // Пусто при spell_index >= 0; при −1 — найти/добавить по id из каталога.
  std::string spell_id;
  TokenId target = 0;
  Cell cell{};
};

// Только DM: выдать или снять «Вдохновение героя» (2024). В игре оно
// тратится заранее: владелец включает его, и следующий бросок d20 токена
// идёт дважды с лучшим результатом.
struct SetInspiration {
  TokenId id = 0;
  bool on = true;
};

// Владелец или DM: потратить «Вдохновение героя» — следующий бросок d20
// токена идёт дважды и берётся лучший результат.
struct SpendInspiration {
  TokenId id = 0;
};

using Command = std::variant<
    MoveToken, Say, RollDice, RollExpression, AddToken, RemoveToken, SetTokenHp,
    SetInitiative, ClaimToken, ReleaseToken, SetTokenOwner, RenameToken,
    SetTokenMaxHp, SetTokenColor, UpdateTokenSheet, UpdateTokenCombat,
    StartEncounter, EndEncounter, NextTurn, SetEncounterComposition, SetAoe,
    AttackToken, DamageToken, HealToken, RestParty, FallToken, AdvanceTime,
    AoeDamage, DeathSave, Stabilize, PingAt, SetMapBackground, SetTokenPortrait,
    RevealArea, HideArea, ClearRevealed, AwardXp, UseTurnAction, SetTokenLight,
    SkillCheck, EquipWeapon, SetArmor, SetShield, SelectAttack, AddSpell,
    CastSpell, SetInspiration, SpendInspiration>;

}  // namespace dnd
