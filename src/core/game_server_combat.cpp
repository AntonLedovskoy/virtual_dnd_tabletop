#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/attack.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/game_server.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_light.h"
#include "core/server_text.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

namespace dnd {

namespace {
constexpr int kMaxDiceCount = 20;

constexpr int kMinDiceSides = 2;

constexpr int kMaxDiceSides = 100;

constexpr std::size_t kMaxChatLength = 256;

constexpr std::size_t kMaxTokenName = 64;

constexpr std::size_t kMaxNotes = 512;

constexpr std::size_t kMaxDamageExpression = 64;

constexpr std::size_t kMaxRollLabel = 64;

constexpr int kMaxHp = 1000000;

constexpr int kMaxAc = 1000;

constexpr int kMaxSpeed = 1000;

constexpr int kMaxBonus = 100;

constexpr int kMaxTempHp = 1000;

constexpr std::size_t kMaxConditions = 16;

constexpr std::size_t kMaxConditionLength = 32;
}  // namespace

auto GameServer::TurnRejectReason(const Token& token,
                                  bool can_control_all) const -> const char* {
  // Монстры, NPC и ещё не взятые персонажи остаются мастерскими: DM ведёт их
  // без очереди. Взятый DM-ом персонаж играет по правилам игрока.
  if (!FollowsPlayerRules(token, can_control_all)) {
    return nullptr;
  }
  // Недееспособный персонаж не действует ни в свой ход, ни в чужой.
  if (IsIncapacitated(token)) {
    return "персонаж недееспособен";
  }
  if (state_.EncounterState().active && state_.ActiveTokenId() != token.id) {
    return "сейчас не ваш ход";
  }
  return nullptr;
}

auto GameServer::HandleDamage(const DamageToken& command,
                              const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (command.amount <= 0 || command.amount > kMaxHp) {
    return CommandOutcome{.reject_reason = "некорректный урон"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  // Удар по токену, который ещё не в бою, втягивает его: он бросает
  // инициативу и встаёт в конец раунда.
  (void)JoinEncounterIfNeeded(command.id, outcome.events);
  DamageAndLog(command.id, command.amount, false, command.damage_type, actor,
               outcome.events);
  return outcome;
}

auto GameServer::DamageAndLog(TokenId id, int amount, bool critical,
                              DamageType damage_type, const std::string& actor,
                              std::vector<Event>& events, bool knockout)
    -> void {
  const Token* token = FindToken(id);
  if (token == nullptr) {
    return;
  }
  const std::string name = token->name;
  // Сопротивление, уязвимость и иммунитет цели (SRD 5.2.1).
  DamageProfile profile = EffectiveDamageProfile(*token);
  // Полностью погружённый получает сопротивление огню (2024). Погружением
  // считаем глубокую воду: слоя плавания над мелководьем нет.
  bool submerged_fire = false;
  if (damage_type == DamageType::kFire) {
    const CellProps& target_props = state_.Map().PropsAt(token->cell);
    if (target_props.water == WaterDepth::kDeep ||
        state_.Map().TerrainAt(token->cell) == Terrain::kWater) {
      profile.resist |= DamageTypeBit(DamageType::kFire);
      submerged_fire = true;
    }
  }
  const int dealt = AdjustedDamage(amount, damage_type, profile);
  const std::uint32_t type_bit =
      damage_type == DamageType::kNone ? 0 : DamageTypeBit(damage_type);
  const bool immune = type_bit != 0 && (profile.immune & type_bit) != 0;
  const bool resisted = type_bit != 0 && (profile.resist & type_bit) != 0;
  const bool vulnerable = type_bit != 0 && (profile.vulnerable & type_bit) != 0;

  std::ostringstream text;
  text << name << " получил " << dealt << " урона";
  if (damage_type != DamageType::kNone) {
    text << " (" << DamageTypeName(damage_type) << ")";
  }
  if (resisted && !immune) {
    text << "; сопротивление";
    if (submerged_fire) {
      text << " огню (под водой)";
    }
  }
  if (vulnerable && !immune) {
    text << "; уязвимость";
  }
  if (immune) {
    text << "; иммунитет";
  }
  if (dealt <= 0) {
    events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = text.str(),
                        .timestamp = CurrentTimeSeconds()},
    });
    return;
  }
  const int temp_before = token->temp_hp;
  const int hp_before = token->hp;
  const bool was_dead = HasCondition(*token, kDead);
  const bool concentrating = HasCondition(*token, kConcentration);
  std::optional<Token> damaged =
      state_.DamageToken(id, dealt, critical, knockout);
  if (!damaged.has_value()) {
    return;
  }
  Token current = std::move(*damaged);
  // Любой прошедший урон выдаёт скрытного: скрытность снимается.
  if (current.hidden) {
    if (const std::optional<Token> unhidden = state_.SetTokenHidden(id, 0);
        unhidden.has_value()) {
      current = *unhidden;
    }
  }
  // Смерть, 0 HP и недееспособность рвут концентрацию без спасброска.
  bool concentration_broken = false;
  if (concentrating && IsIncapacitated(current)) {
    if (std::optional<Token> without =
            state_.RemoveTokenCondition(id, kConcentration)) {
      current = std::move(*without);
      concentration_broken = true;
    }
  }
  const bool died = !was_dead && HasCondition(current, kDead);
  const int absorbed = std::min(temp_before, dealt);
  if (absorbed > 0) {
    text << " (" << absorbed << " из временных HP)";
  }
  if (died) {
    text << "; " << name << " погиб";
  } else if (knockout && hp_before > 0 && current.hp > 0 &&
             HasCondition(current, kUnconscious)) {
    text << "; " << name << " без сознания и стабилен (нокаут)";
  } else if (hp_before > 0 && current.hp == 0) {
    text << "; " << name << " без сознания";
  }
  events.emplace_back(TokenUpdated{.token = current});
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  if (!concentrating) {
    return;
  }
  if (concentration_broken) {
    events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = name + ": концентрация сорвана",
                        .timestamp = CurrentTimeSeconds()},
    });
    return;
  }
  // Проверка концентрации: d20 + спасбросок Телосложения против 10 или
  // половины полученного урона, но не выше 30. Провал снимает состояние
  // «концентрация» (2024).
  const int dc = ConcentrationDc(dealt);
  const SaveOutcome save = RollSave(id, Ability::kConstitution, dc, 0,
                                    "проверка концентрации", &events);
  std::ostringstream check;
  check << name << ": " << save.text;
  if (!save.success) {
    check << " — сорвана";
    if (std::optional<Token> without =
            state_.RemoveTokenCondition(id, kConcentration)) {
      events.emplace_back(TokenUpdated{.token = std::move(*without)});
    }
  } else {
    check << " — удержана";
  }
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = check.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
}

auto GameServer::InspiredRollDice(TokenId id, const DiceExpression& expression,
                                  std::vector<Event>* events)
    -> DiceRollResult {
  const DiceRollResult first = RollDiceExpression(expression, rng_);
  const Token* token = FindToken(id);
  if (token == nullptr || !token->inspiration_armed) {
    return first;
  }
  const DiceRollResult second = RollDiceExpression(expression, rng_);
  if (const std::optional<Token> cleared =
          state_.SetTokenInspirationArmed(id, false);
      cleared.has_value() && events != nullptr) {
    events->emplace_back(TokenUpdated{.token = *cleared});
  }
  return second.total > first.total ? second : first;
}

auto GameServer::RollSave(TokenId id, Ability ability, int dc, int extra_bonus,
                          std::string_view label, std::vector<Event>* events)
    -> SaveOutcome {
  SaveOutcome outcome;
  const Token* token = FindToken(id);
  if (token == nullptr) {
    return outcome;
  }
  const SaveRollModes modes = SaveRollModesFor(*token, ability);
  outcome.auto_fail = modes.auto_fail;
  outcome.advantage = modes.advantage;
  outcome.disadvantage = modes.disadvantage;
  const std::string prefix(label);
  if (outcome.auto_fail) {
    // Автопровал: кубик не бросается, вдохновение героя не тратится.
    outcome.text = prefix + " — автопровал («" +
                   std::string(AutoFailSaveCondition(*token, ability)) +
                   "») против КС " + std::to_string(dc);
    return outcome;
  }
  const DiceExpression expression{
      .count = 1,
      .sides = 20,
      .modifier = SaveBonus(*token, ability) + extra_bonus,
      .advantage = outcome.advantage,
      .disadvantage = outcome.disadvantage,
  };
  const DiceRollResult roll = InspiredRollDice(id, expression, events);
  outcome.total = roll.total;
  outcome.success = outcome.total >= dc;
  std::ostringstream text;
  text << prefix;
  if (outcome.advantage) {
    text << " с преимуществом";
  } else if (outcome.disadvantage) {
    text << " с помехой";
  }
  if (outcome.advantage || outcome.disadvantage) {
    text << ": " << roll.breakdown << " = " << outcome.total;
  } else {
    text << " " << outcome.total;
  }
  text << " против КС " << dc;
  outcome.text = text.str();
  return outcome;
}

auto GameServer::HandleSetInspiration(const SetInspiration& command,
                                      bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "вдохновение выдаёт только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  const std::string name = token->name;
  const std::optional<Token> updated =
      state_.SetTokenInspiration(command.id, command.on);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось изменить вдохновение"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{.author = "DM",
                  .text = name + (command.on ? ": получено «Вдохновение героя»"
                                             : ": «Вдохновение героя» снято"),
                  .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::HandleSpendInspiration(const SpendInspiration& command,
                                        const std::string& actor,
                                        bool can_control_all)
    -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (!token->heroic_inspiration) {
    return CommandOutcome{.reject_reason = "у токена нет «Вдохновения героя»"};
  }
  if (token->inspiration_armed) {
    return CommandOutcome{.reject_reason =
                              "вдохновение уже ждёт следующего броска"};
  }
  const std::string name = token->name;
  const std::optional<Token> updated = state_.SpendTokenInspiration(command.id);
  if (!updated.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось потратить вдохновение"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(TokenUpdated{.token = *updated});
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{.author = AuthorName(actor),
                  .text = name + ": «Вдохновение героя» потрачено — следующий "
                                 "бросок d20 дважды с лучшим результатом",
                  .timestamp = CurrentTimeSeconds()},
  });
  return outcome;
}

auto GameServer::CollectOpportunities(TokenId mover_id, Cell from,
                                      std::vector<Event>& events) -> void {
  if (!state_.EncounterState().active) {
    return;
  }
  const Token* mover = FindToken(mover_id);
  if (mover == nullptr || mover->cell == from) {
    return;
  }
  for (const Token& reactor : state_.Tokens()) {
    if (reactor.id == mover_id || reactor.reaction_used ||
        IsIncapacitated(reactor) || !AreAdjacent(reactor.cell, from) ||
        AreAdjacent(reactor.cell, mover->cell)) {
      continue;
    }
    const bool known = std::ranges::any_of(
        pending_opportunities_, [&](const PendingOpportunity& entry) -> bool {
          return entry.reactor == reactor.id && entry.mover == mover_id;
        });
    if (known) {
      continue;
    }
    pending_opportunities_.push_back(PendingOpportunity{
        .reactor = reactor.id,
        .mover = mover_id,
        .from = from,
    });
    events.emplace_back(LogLineAdded{
        .line = LogLine{.author = "DM",
                        .text = reactor.name +
                                ": возможна атака по возможности по " +
                                mover->name + " — реакция, A по цели",
                        .timestamp = CurrentTimeSeconds()},
    });
  }
}

auto GameServer::TriggerHazards(TokenId id, std::uint8_t trigger,
                                const std::string& actor,
                                std::vector<Event>& events) -> void {
  const Token* token = FindToken(id);
  if (token == nullptr) {
    return;
  }
  const Cell cell = token->cell;
  const HazardProfile* hazard = state_.Map().HazardAt(cell);
  if (hazard == nullptr || hazard->damage.empty() ||
      (hazard->triggers & trigger) == 0) {
    return;
  }
  const std::uint8_t index = state_.Map().PropsAt(cell).hazard;
  if (std::ranges::find(token->hazards_done, index) !=
      token->hazards_done.end()) {
    return;
  }
  DiceExpression expression;
  if (!ParseDiceExpression(hazard->damage, expression)) {
    return;
  }
  const DiceRollResult roll = RollDiceExpression(expression, rng_);
  int damage = std::max(0, roll.total);
  std::ostringstream text;
  text << token->name << ": свойство клетки " << hazard->damage << " = "
       << damage;
  if (damage > 0 && hazard->save_dc > 0) {
    const SaveOutcome save = RollSave(id, Ability::kDexterity, hazard->save_dc,
                                      0, "спасбросок", &events);
    const bool success = save.success;
    if (success && hazard->half_on_success) {
      damage /= 2;
    }
    text << ", " << save.text << (success ? " — успех" : " — провал") << ", "
         << damage << " урона";
  }
  if (std::optional<Token> marked = state_.MarkHazardDone(id, index)) {
    events.emplace_back(TokenUpdated{.token = std::move(*marked)});
  }
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  if (damage > 0) {
    DamageAndLog(id, damage, false, hazard->type, actor, events);
  }
}

auto GameServer::HandleAttack(const AttackToken& command,
                              const std::string& actor, bool can_control_all)
    -> CommandOutcome {
  const Token* attacker = FindToken(command.attacker);
  if (attacker == nullptr) {
    return CommandOutcome{.reject_reason = "атакующий не найден"};
  }
  const Token* target = FindToken(command.target);
  if (target == nullptr) {
    return CommandOutcome{.reject_reason = "цель не найдена"};
  }
  if (attacker->id == target->id) {
    return CommandOutcome{.reject_reason = "нельзя атаковать себя"};
  }
  if (!CanControl(*attacker, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*attacker)};
  }
  // Очарованный не атакует очаровавшего (SRD 5.2.1).
  if (IsCharmedAgainst(*attacker, target->id)) {
    return CommandOutcome{.reject_reason =
                              "очарован: нельзя атаковать очаровавшего"};
  }
  const bool encounter_active = state_.EncounterState().active;
  const bool own_turn =
      !encounter_active || state_.ActiveTokenId() == attacker->id;
  const bool is_reaction = encounter_active && !own_turn;
  // Провокация (2024): цель вышла из соседней клетки, а у атакующего есть
  // свободная реакция. Удар идёт по клетке, из которой цель вышла.
  std::optional<PendingOpportunity> opportunity;
  if (is_reaction && !AreAdjacent(attacker->cell, target->cell)) {
    const auto it = std::ranges::find_if(
        pending_opportunities_, [&](const PendingOpportunity& entry) -> bool {
          return entry.reactor == attacker->id && entry.mover == target->id;
        });
    if (it != pending_opportunities_.end()) {
      opportunity = *it;
    }
  }
  const Cell target_cell =
      opportunity.has_value() ? opportunity->from : target->cell;
  // Взятый DM-ом персонаж бьёт по правилам игрока; остальные мастерские токены
  // DM — без счёта действий и реакций.
  const bool player_rules = FollowsPlayerRules(*attacker, can_control_all);
  // Лёгкое оружие (2024): после атаки действием вторая атака идёт бонусным.
  bool uses_bonus_action = false;
  if (player_rules) {
    if (IsIncapacitated(*attacker)) {
      return CommandOutcome{.reject_reason = "персонаж недееспособен"};
    }
    if (is_reaction) {
      if (!command.reaction) {
        return CommandOutcome{.reject_reason = "сейчас не ваш ход"};
      }
      if (attacker->reaction_used) {
        return CommandOutcome{.reject_reason = "реакция уже потрачена"};
      }
      if (!AreAdjacent(attacker->cell, target->cell) &&
          !opportunity.has_value()) {
        return CommandOutcome{.reject_reason =
                                  "реакция — только по соседней цели"};
      }
    } else if (attacker->action_used) {
      const AttackProfile* active = ActiveAttackProfile(*attacker);
      if (active == nullptr ||
          !HasWeaponProperty(*active, WeaponProperty::kLight) ||
          attacker->bonus_action_used) {
        return CommandOutcome{.reject_reason = "действие уже потрачено"};
      }
      uses_bonus_action = true;
    }
  }
  // Игрок не бьёт то, чего не видит: иначе командой вручную можно нащупать
  // монстра в тумане. DM видит весь стол. Ослеплённый бьёт вслепую (помеху
  // даёт состояние): карта у него чёрная, но соседа он знает на ощупь.
  if (!can_control_all && !HasCondition(*attacker, kBlinded) &&
      !IsVisibleTo(actor, target->cell)) {
    return CommandOutcome{.reject_reason = "цель не видна"};
  }
  // Скрытную цель игрок не выбирает, пока её не выдало пассивное Восприятие.
  if (!can_control_all && target->hidden && !NoticesHidden(actor, *target)) {
    return CommandOutcome{.reject_reason = "цель не видна"};
  }
  if (command.advantage && command.disadvantage) {
    return CommandOutcome{.reject_reason =
                              "нельзя одновременно преимущество и помеху"};
  }
  const int distance_cells =
      std::max(std::abs(attacker->cell.x - target_cell.x),
               std::abs(attacker->cell.y - target_cell.y));
  // Оружие токена: Reach даёт вторую клетку, дальняя атака ограничена длинной
  // дистанцией, помеха — за обычной (SRD 5.2.1). Старый ручной лист живёт на
  // attack_range, пока профилей нет.
  const AttackProfile* weapon = ActiveAttackProfile(*attacker);
  const int normal_range = AttackNormalRangeCells(*attacker);
  if (command.knockout && normal_range > 0) {
    return CommandOutcome{.reject_reason =
                              "нокаут — только удар в ближнем бою"};
  }
  if (!IsAttackInReach(*attacker, distance_cells)) {
    std::string reason = normal_range > 0 ? "цель за пределами дистанции"
                                          : "цель дальше 1 клетки";
    if (weapon != nullptr && normal_range == 0) {
      reason = "цель вне досягаемости";
    }
    return CommandOutcome{.reject_reason = std::move(reason)};
  }
  if (weapon != nullptr) {
    if (HasWeaponProperty(*weapon, WeaponProperty::kTwoHanded) &&
        attacker->shield) {
      return CommandOutcome{.reject_reason =
                                "двуручное оружие не сочетается со щитом"};
    }
    if (HasWeaponProperty(*weapon, WeaponProperty::kLoading) &&
        encounter_active && attacker->loading_used) {
      return CommandOutcome{.reject_reason = "перезарядка: уже стреляли"};
    }
    if (HasWeaponProperty(*weapon, WeaponProperty::kAmmunition) &&
        attacker->ammo <= 0) {
      return CommandOutcome{.reject_reason = "нет боеприпасов"};
    }
  }
  // Дальнобойная атака в 5 футах от другого противника идёт с помехой.
  // Враждебность в токенах не хранится, поэтому учитывается любой сосед,
  // кроме самой цели: упрощение проекта.
  bool threatened = false;
  if (normal_range > 0) {
    for (const Token& other : state_.Tokens()) {
      if (other.id != attacker->id && other.id != target->id &&
          AreAdjacent(other.cell, attacker->cell)) {
        threatened = true;
        break;
      }
    }
  }
  // Преимущество и помеха от состояний 2024 складываются с ручными и взаимно
  // гасятся (SRD 5.2.1). Взгляд через дым и тьму считается по свету сцены.
  // Скрытный атакующий невидим для цели, скрытную цель не видно атакующему;
  // «Помощь» союзнику даёт преимущество на эту атаку.
  const bool sees_target =
      CanSeeForAttack(state_.Map(), light_, *attacker, target_cell) &&
      !target->hidden;
  const bool target_sees_attacker =
      CanSeeForAttack(state_.Map(), light_, *target, attacker->cell) &&
      !attacker->hidden;
  // «Испуган» даёт помеху, только пока источник страха в поле зрения.
  bool frightened_applies = true;
  if (const TokenId fear_source = FrightenedSource(*attacker);
      fear_source != 0) {
    const Token* source = FindToken(fear_source);
    frightened_applies =
        source != nullptr &&
        CanSeeCell(state_.Map(), light_, *attacker, source->cell);
  }
  const AttackRollModes modes = AttackRollModesFor(
      *attacker, *target, distance_cells, normal_range, threatened, sees_target,
      target_sees_attacker, frightened_applies);
  bool advantage = command.advantage || modes.advantage || attacker->helped;
  bool disadvantage = command.disadvantage || modes.disadvantage;
  // Под водой дальнобойная атака идёт с помехой в обычной дистанции и
  // автоматически промахивается за ней (SRD 5.2.1). Погружением считаем
  // глубокую воду: слоя плавания над мелководьем нет.
  const CellProps& attacker_props = state_.Map().PropsAt(attacker->cell);
  const bool submerged =
      attacker_props.water == WaterDepth::kDeep ||
      state_.Map().TerrainAt(attacker->cell) == Terrain::kWater;
  bool underwater_miss = false;
  if (submerged && normal_range > 0 && distance_cells > normal_range) {
    underwater_miss = true;
  } else if (submerged && normal_range > 0) {
    disadvantage = true;
  } else if (submerged && weapon != nullptr &&
             !IsUnderwaterMeleeWeapon(weapon->name)) {
    // Ближний бой под водой (2024): помеха любым оружием, кроме кинжала,
    // копья, короткого меча, дротика и трезубца. Ручной лист без профиля —
    // как раньше (упрощение).
    disadvantage = true;
  }
  if (advantage && disadvantage) {
    advantage = false;
    disadvantage = false;
  }
  // Урон выбранного оружия с модификатором характеристики; у старого ручного
  // листа — прежняя строка damage. Безоружный удар в режиме характеристик —
  // 1 + мод Силы, дробящий.
  if (attacker->damage.size() > kMaxDamageExpression) {
    return CommandOutcome{.reject_reason = "некорректное выражение урона"};
  }
  const AttackDamageProfile attack_damage =
      AttackDamageFor(*attacker, uses_bonus_action);
  const DiceExpression damage = attack_damage.expression;
  const DamageType damage_type = attack_damage.type;
  // Укрытие по стороне клетки: половина +2 к КД, три четверти +5, полное
  // укрытие не даёт выбрать цель напрямую (область при этом действует).
  // Существо на линии даёт только половину укрытия; лежащие без сознания не
  // считаются, цель и атакующий — тоже. Размеров в модели нет, поэтому любое
  // живое существо считается достаточным (упрощение 2024).
  std::vector<Cell> creatures;
  for (const Token& other : state_.Tokens()) {
    if (other.id != attacker->id && other.id != target->id &&
        !IsIncapacitated(other)) {
      creatures.push_back(other.cell);
    }
  }
  const CoverLevel cover =
      CoverBetween(state_.Map(), attacker->cell, target_cell, creatures);
  if (cover == CoverLevel::kFull) {
    return CommandOutcome{.reject_reason = "цель за полным укрытием"};
  }
  const int cover_bonus = CoverBonus(cover);
  // КД цели: доспех и щит в авто-режиме, иначе ручное поле листа.
  const int effective_ac = EffectiveArmorClass(*target) + cover_bonus;

  // Истощение уже учтено в AttackBonusFor: −2 ко всем d20 за уровень.
  const int exhaustion = ExhaustionPenalty(*attacker);
  const int effective_bonus = AttackBonusFor(*attacker);

  const DiceExpression attack{
      .count = 1,
      .sides = 20,
      .modifier = effective_bonus,
      .advantage = advantage,
      .disadvantage = disadvantage,
  };
  CommandOutcome outcome;
  outcome.accepted = true;
  const DiceRollResult roll =
      InspiredRollDice(attacker->id, attack, &outcome.events);
  const AttackCheck check =
      CheckAttack(roll.chosen, effective_bonus, effective_ac);
  const bool critical =
      !underwater_miss &&
      (check.critical ||
       (check.hit && IsAutoCriticalOnHit(*target, distance_cells)));
  std::ostringstream text;
  text << "Атака" << (is_reaction ? " (реакция)" : "") << ": " << attacker->name
       << " по " << target->name;
  if (advantage) {
    text << " с преимуществом";
  } else if (disadvantage) {
    text << " с помехой";
  }
  if (exhaustion > 0) {
    text << " (истощение −" << exhaustion << ")";
  }
  text << ": d20" << (effective_bonus >= 0 ? " + " : " - ")
       << std::abs(effective_bonus) << " = " << roll.breakdown;
  if (roll.breakdown != std::to_string(roll.total)) {
    text << " = " << roll.total;
  }
  text << " против КД " << effective_ac;
  if (cover_bonus > 0) {
    text << " (укрытие +" << cover_bonus << ")";
  }

  // Даже промах — это шум: цель, которая ещё не в бою, вступает в него.
  (void)JoinEncounterIfNeeded(command.target, outcome.events);
  int applied_damage = 0;
  const TokenId target_id = target->id;
  if (underwater_miss) {
    text << " — промах (под водой за обычной дистанцией)";
  } else if (!check.hit) {
    text << " — промах";
  } else if (!attack_damage.valid) {
    text << " — попадание, урон не задан";
  } else {
    const DiceRollResult damage_roll = RollAttackDamage(damage, critical, rng_);
    text << (critical ? " — критическое попадание, урон "
                      : " — попадание, урон ")
         << damage_roll.breakdown;
    if (damage_roll.breakdown != std::to_string(damage_roll.total)) {
      text << " = " << damage_roll.total;
    }
    applied_damage = std::max(0, damage_roll.total);
  }

  outcome.events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  // «Помощь» и скрытность тратятся в любом случае: бросок уже состоялся.
  const bool was_helped = attacker->helped;
  const bool was_hidden = attacker->hidden;
  if (was_helped) {
    (void)state_.ClearTokenHelped(attacker->id);
  }
  if (was_hidden) {
    (void)state_.SetTokenHidden(attacker->id, 0);
  }
  // Выстрел расходует боеприпас и закрывает Loading до конца хода; промах —
  // тоже выстрел.
  bool equipment_changed = false;
  if (weapon != nullptr) {
    if (HasWeaponProperty(*weapon, WeaponProperty::kLoading) &&
        encounter_active && !attacker->loading_used) {
      (void)state_.SetEquipmentFlags(attacker->id, attacker->equip_used, true);
      equipment_changed = true;
    }
    if (HasWeaponProperty(*weapon, WeaponProperty::kAmmunition) &&
        attacker->ammo > 0) {
      (void)state_.SetTokenAmmo(attacker->id, attacker->ammo - 1,
                                attacker->ammo_spent + 1);
      equipment_changed = true;
    }
  }
  if (player_rules && encounter_active) {
    // Атака исполняет отложенное действие и расходует действие, бонусное
    // действие (лёгкое оружие) или реакцию.
    std::optional<Token> spent;
    if (is_reaction) {
      if (opportunity.has_value()) {
        std::erase_if(pending_opportunities_,
                      [&](const PendingOpportunity& entry) -> bool {
                        return entry.reactor == attacker->id &&
                               entry.mover == target->id;
                      });
      }
      spent = state_.SpendReaction(attacker->id);
    } else if (uses_bonus_action) {
      spent = state_.SpendBonusAction(attacker->id);
    } else {
      spent = state_.SpendAction(attacker->id);
    }
    if (spent.has_value()) {
      outcome.events.emplace_back(TokenUpdated{.token = *spent});
    }
  } else if (was_helped || was_hidden || equipment_changed) {
    if (const std::optional<Token> current = state_.TokenCopy(attacker->id);
        current.has_value()) {
      outcome.events.emplace_back(TokenUpdated{.token = *current});
    }
  }
  if (applied_damage > 0) {
    DamageAndLog(target_id, applied_damage, critical, damage_type, actor,
                 outcome.events, command.knockout);
  }
  return outcome;
}

auto GameServer::HandleUseTurnAction(const UseTurnAction& command,
                                     const std::string& actor,
                                     bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  if (!IsValidTurnAction(command.kind)) {
    return CommandOutcome{.reject_reason = "неизвестное действие"};
  }
  if (const char* reason = TurnRejectReason(*token, can_control_all)) {
    return CommandOutcome{.reject_reason = reason};
  }
  if (FollowsPlayerRules(*token, can_control_all) && token->action_used) {
    return CommandOutcome{.reject_reason = "действие уже потрачено"};
  }

  // Цель «Помощи» проверяется до траты действия: промах по клетке не должен
  // стоить хода.
  TokenId help_target = 0;
  std::string help_name;
  if (command.kind == TurnActionKind::kHelp) {
    const Token* ally = FindToken(command.target);
    if (ally == nullptr || ally->id == token->id) {
      return CommandOutcome{.reject_reason = "выберите союзника под курсором"};
    }
    if (!AreAdjacent(token->cell, ally->cell)) {
      return CommandOutcome{.reject_reason =
                                "помощь — только соседнему союзнику"};
    }
    help_target = ally->id;
    help_name = ally->name;
  }
  const int dc =
      command.dc > 0 ? command.dc : static_cast<int>(kDefaultSkillDc);
  if ((command.kind == TurnActionKind::kSearch ||
       command.kind == TurnActionKind::kStudy) &&
      dc > kMaxSaveDc) {
    return CommandOutcome{.reject_reason = "некорректная КС проверки"};
  }

  const std::string name = token->name;
  const bool helped_before = token->helped;
  const std::optional<Token> acted =
      state_.UseTurnAction(command.id, command.kind, help_target);
  if (!acted.has_value()) {
    return CommandOutcome{.reject_reason = "не удалось выполнить действие"};
  }

  CommandOutcome outcome;
  outcome.accepted = true;
  std::vector<TokenId> changed{command.id};
  std::vector<std::string> extra_lines;
  std::string effect = TurnActionEffect(command.kind, *acted);

  switch (command.kind) {
    case TurnActionKind::kHelp:
      effect = " — помогает " + help_name +
               ": преимущество на следующую атаку или проверку";
      changed.push_back(help_target);
      break;
    case TurnActionKind::kHide: {
      // Скрытность против КС 15; преимущество от «Помощи» тратится.
      const int bonus = SkillCheckBonus(*acted, Skill::kStealth);
      const DiceExpression check{
          .count = 1,
          .sides = 20,
          .modifier = bonus,
          .advantage = helped_before,
          .disadvantage = SkillCheckDisadvantage(*acted, Skill::kStealth)};
      const DiceRollResult roll =
          InspiredRollDice(command.id, check, &outcome.events);
      (void)state_.ClearTokenHelped(command.id);
      const bool success = roll.total >= dc;
      (void)state_.SetTokenHidden(command.id, success ? roll.total : 0);
      effect = " — Скрытность " + FormatD20Roll(bonus, roll) + " против КС " +
               std::to_string(dc) + ": " +
               std::string(CheckOutcomeWord(roll.total, dc));
      break;
    }
    case TurnActionKind::kSearch: {
      // Восприятие ищет скрытных существ в 30 футах: результат выше их
      // Скрытности снимает скрытность.
      const int bonus = SkillCheckBonus(*acted, Skill::kPerception);
      const DiceExpression check{.count = 1,
                                 .sides = 20,
                                 .modifier = bonus,
                                 .advantage = helped_before};
      const DiceRollResult roll =
          InspiredRollDice(command.id, check, &outcome.events);
      (void)state_.ClearTokenHelped(command.id);
      std::ostringstream line;
      line << " — Восприятие " << FormatD20Roll(bonus, roll) << " против КС "
           << dc << ": " << CheckOutcomeWord(roll.total, dc);
      for (const Token& other : state_.Tokens()) {
        if (other.id == command.id || !other.hidden) {
          continue;
        }
        const int distance = std::max(std::abs(other.cell.x - acted->cell.x),
                                      std::abs(other.cell.y - acted->cell.y));
        if (distance > kSearchRadiusCells || other.stealth_total > roll.total) {
          continue;
        }
        (void)state_.SetTokenHidden(other.id, 0);
        changed.push_back(other.id);
        extra_lines.push_back(name + " замечает: " + other.name);
      }
      effect = line.str();
      break;
    }
    case TurnActionKind::kStudy: {
      const int bonus = SkillCheckBonus(*acted, Skill::kInvestigation);
      const DiceExpression check{.count = 1,
                                 .sides = 20,
                                 .modifier = bonus,
                                 .advantage = helped_before};
      const DiceRollResult roll =
          InspiredRollDice(command.id, check, &outcome.events);
      (void)state_.ClearTokenHelped(command.id);
      effect = " — Расследование " + FormatD20Roll(bonus, roll) +
               " против КС " + std::to_string(dc) + ": " +
               std::string(CheckOutcomeWord(roll.total, dc));
      break;
    }
    case TurnActionKind::kDash:
    case TurnActionKind::kDisengage:
    case TurnActionKind::kDodge:
    case TurnActionKind::kUseObject:
    case TurnActionKind::kReady:
      break;
  }
  // Скрытность и помощь могли измениться: стол получает итоговые токены.
  for (const TokenId id : changed) {
    if (const std::optional<Token> current = state_.TokenCopy(id);
        current.has_value()) {
      outcome.events.emplace_back(TokenUpdated{.token = *current});
    }
  }
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{.author = AuthorName(actor),
                  .text = name + ": " + TurnActionName(command.kind) + effect,
                  .timestamp = CurrentTimeSeconds()},
  });
  for (std::string& line : extra_lines) {
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = std::move(line),
                        .timestamp = CurrentTimeSeconds()},
    });
  }
  return outcome;
}

}  // namespace dnd
