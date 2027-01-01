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

auto GameServer::HandleMove(const MoveToken& command, const std::string& actor,
                            bool can_control_all) -> CommandOutcome {
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!CanControl(*token, actor, can_control_all)) {
    return CommandOutcome{.reject_reason = ControlRejectReason(*token)};
  }
  // Взятый DM-ом персонаж ходит по правилам игрока: путь, клетки, бюджет.
  // Монстры, NPC и свободные персонажи для DM по-прежнему без ограничений.
  const bool player_rules = FollowsPlayerRules(*token, can_control_all);
  // В свой ход двигается только тот, чья сейчас очередь; вне боя и у DM
  // ограничений нет. Недееспособного не двигает даже владелец.
  if (const char* reason = TurnRejectReason(*token, can_control_all)) {
    return CommandOutcome{.reject_reason = reason};
  }
  // Игрок не может вслепую ткнуть в неразведанную клетку. DM двигает токены
  // свободно, а разведанная клетка остаётся допустимой, даже если сейчас
  // скрыта туманом.
  if (!can_control_all && !IsExploredTo(actor, command.target)) {
    return CommandOutcome{.reject_reason = "клетка не разведана"};
  }
  // Захваченный, опутанный, парализованный и лежащий без сознания не
  // двигаются: скорость 0 (SRD 5.2.1).
  if (player_rules && IsSpeedZeroed(*token)) {
    return CommandOutcome{.reject_reason = "скорость 0: персонаж обездвижен"};
  }
  // «Испуган»: нельзя добровольно приближаться к источнику страха (2024).
  // Правило не зависит от того, виден ли источник сейчас, — запрещает сам шаг.
  if (const TokenId fear_source = FrightenedSource(*token); fear_source != 0) {
    const Token* source = FindToken(fear_source);
    if (source != nullptr &&
        IsApproaching(token->cell, command.target, source->cell)) {
      return CommandOutcome{
          .reject_reason = "испуган: нельзя приближаться к источнику страха"};
    }
  }

  // Проверяем путь и для игрока вне боя: сквозь стены и живых монстров
  // нельзя, сквозь недееспособных — можно (2024). Свои персонажи друг друга
  // не блокируют, но встать на занятую клетку нельзя. DM по-прежнему двигает
  // токены свободно.
  const std::vector<Cell> blockers = BlockingCells(state_.Tokens(), command.id);
  bool target_occupied = false;
  for (const Token& other : state_.Tokens()) {
    if (other.id != command.id && other.cell == command.target) {
      target_occupied = true;
      break;
    }
  }
  if (player_rules && target_occupied) {
    return CommandOutcome{.reject_reason = "клетка занята"};
  }

  const bool budgeted = state_.EncounterState().active && player_rules;
  const bool prone = IsProne(*token);

  // Прыжок по прямой до длины прыжка (Сила с разбега, в старом режиме —
  // 10 футов): стену не перепрыгнуть, пропасть и воду — можно; приземляться
  // в них нельзя, это проверит ApplyCommand.
  if (command.jump) {
    if (prone) {
      return CommandOutcome{.reject_reason =
                                "сначала встаньте из положения «сбит с ног»"};
    }
    const int distance = JumpDistanceCells(token->cell, command.target);
    const int reach = JumpReachCells(*token, true);
    if (distance <= 0 || distance > reach) {
      return CommandOutcome{.reject_reason = "прыжок только по прямой до " +
                                             std::to_string(reach * 5) +
                                             " футов"};
    }
    if (!IsJumpPathClear(state_.Map(), token->cell, command.target)) {
      return CommandOutcome{.reject_reason = "стену не перепрыгнуть"};
    }
    if (budgeted && distance > RemainingMovementCells(*token)) {
      return CommandOutcome{.reject_reason = "не хватает движения на прыжок"};
    }
    const Cell jump_from = token->cell;
    const std::optional<Event> jump_event = state_.ApplyCommand(command);
    if (!jump_event.has_value()) {
      return CommandOutcome{.reject_reason = "недопустимый прыжок"};
    }
    RecomputeFog();
    CommandOutcome jump_outcome;
    jump_outcome.accepted = true;
    jump_outcome.events.emplace_back(*jump_event);
    CollectOpportunities(command.id, jump_from, jump_outcome.events);
    if (budgeted) {
      const std::optional<Token> jumped =
          state_.SpendMovement(command.id, distance);
      if (jumped.has_value()) {
        jump_outcome.events.emplace_back(TokenUpdated{.token = *jumped});
      }
    }
    jump_outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = token->name + " прыгнул на " +
                                std::to_string(distance * 5) + " футов",
                        .timestamp = CurrentTimeSeconds()},
    });
    TryCurrent(command.id, actor, jump_outcome.events);
    TriggerHazards(command.id, kHazardEnter, actor, jump_outcome.events);
    if (token->kind != TokenKind::kPlayer && IsPartyVisible(token->cell)) {
      (void)JoinEncounterIfNeeded(command.id, jump_outcome.events);
    }
    return jump_outcome;
  }

  // Ползание не встаёт: каждый фут пути стоит вдвое. Обычный ход из
  // положения «сбит с ног» сначала платит половину скорости за вставание.
  const bool crawl = prone && command.crawl;
  std::optional<PathCost> path;
  if (player_rules) {
    path = PathCostCells(state_.Map(), token->cell, command.target, blockers,
                         MovementProfileFor(*token));
    if (!path.has_value()) {
      return CommandOutcome{.reject_reason = "нет пути к клетке"};
    }
  }
  const int path_cost = path.has_value() ? path->cost : 0;
  const int move_cost = crawl ? CrawlCostCells(path_cost) : path_cost;
  const int stand_cost =
      prone && !crawl && budgeted ? StandUpCostCells(*token) : 0;
  if (budgeted) {
    const int remaining = MovementBudgetCells(*token) - token->movement_used;
    if (stand_cost + move_cost > remaining) {
      const char* reason = "не хватает движения на ход";
      if (prone && !crawl) {
        reason = "не хватает движения, чтобы встать";
      } else if (crawl) {
        reason = "не хватает движения, чтобы проползти";
      }
      return CommandOutcome{.reject_reason = reason};
    }
  }

  const Cell move_from = token->cell;
  const std::optional<Event> event = state_.ApplyCommand(command);
  if (!event.has_value()) {
    return CommandOutcome{.reject_reason = "недопустимый ход"};
  }
  RecomputeFog();

  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(*event);
  CollectOpportunities(command.id, move_from, outcome.events);
  std::optional<Token> updated;
  if (prone && !crawl) {
    updated = state_.RemoveTokenCondition(command.id, std::string(kProne));
  }
  if (budgeted) {
    updated = state_.SpendMovement(command.id, move_cost + stand_cost);
  }
  if (updated.has_value()) {
    outcome.events.emplace_back(TokenUpdated{.token = std::move(*updated)});
  }
  // Течение срабатывает при входе (и в начале хода — отдельным вызовом).
  // После сдвига урон клетки берётся уже на новом месте.
  TryCurrent(command.id, actor, outcome.events);
  TriggerHazards(command.id, kHazardEnter, actor, outcome.events);
  // Скользкая клетка: при ходе больше половины скорости — спасбросок
  // Ловкости, провал сбивает с ног. В режиме характеристик это модификатор
  // Ловкости и мастерство, иначе прежний общий бонус листа.
  const Token* landed = FindToken(command.id);
  const CellProps& landing =
      state_.Map().PropsAt(landed == nullptr ? command.target : landed->cell);
  if ((landing.flags & kCellSlippery) != 0 && landing.slippery_dc > 0 &&
      !prone && move_cost > std::max(1, EffectiveSpeedCells(*token) / 2)) {
    std::uniform_int_distribution<int> d20(1, 20);
    const int roll =
        InspiredRoll(
            command.id, [&d20, this]() -> int { return d20(rng_); },
            &outcome.events) +
        SaveBonus(*token, Ability::kDexterity);
    const bool success = roll >= landing.slippery_dc;
    outcome.events.emplace_back(LogLineAdded{
        .line = LogLine{.author = AuthorName(actor),
                        .text = token->name + ": проверка Ловкости " +
                                std::to_string(roll) + " против " +
                                std::to_string(landing.slippery_dc) +
                                (success ? " — удержался" : " — сбит с ног"),
                        .timestamp = CurrentTimeSeconds()},
    });
    if (!success) {
      if (std::optional<Token> slipped = state_.AddTokenCondition(
              command.id, Condition(std::string(kProne)))) {
        outcome.events.emplace_back(TokenUpdated{.token = std::move(*slipped)});
      }
    }
  }
  // Подошедшего к столу монстра замечают: он вступает в идущий бой. Это
  // случай «приближение»; шум и решение DM идут через состав боя.
  if (token->kind != TokenKind::kPlayer && IsPartyVisible(token->cell)) {
    (void)JoinEncounterIfNeeded(command.id, outcome.events);
  }
  return outcome;
}

auto GameServer::TryCurrent(TokenId id, const std::string& actor,
                            std::vector<Event>& events) -> void {
  const Token* token = FindToken(id);
  if (token == nullptr) {
    return;
  }
  const CellProps& props = state_.Map().PropsAt(token->cell);
  if (props.current_dir == 0 || props.current_strength == 0) {
    return;
  }
  const std::string name = token->name;
  const int dc = CurrentDc(props.current_strength);
  std::uniform_int_distribution<int> d20(1, 20);
  const int roll =
      InspiredRoll(
          id, [&d20, this]() -> int { return d20(rng_); }, &events) +
      SaveBonus(*token, Ability::kStrength);
  if (roll >= dc) {
    return;
  }
  const Cell offset = CurrentDirectionOffset(props.current_dir);
  int shifted = 0;
  for (int step = 0; step < CurrentShiftCells(props.current_strength); ++step) {
    const Token* moving = FindToken(id);
    if (moving == nullptr) {
      break;
    }
    const Cell next{.x = moving->cell.x + offset.x,
                    .y = moving->cell.y + offset.y};
    if (!state_.Map().Contains(next) || state_.Map().IsBlocked(next)) {
      break;
    }
    bool occupied = false;
    for (const Token& other : state_.Tokens()) {
      if (other.id != id && other.cell == next) {
        occupied = true;
        break;
      }
    }
    if (occupied) {
      break;
    }
    const std::optional<Event> moved =
        state_.ApplyCommand(MoveToken{.id = id, .target = next});
    if (!moved.has_value()) {
      break;
    }
    events.emplace_back(*moved);
    ++shifted;
  }
  RecomputeFog();
  std::ostringstream text;
  text << name << ": проверка Силы против течения " << roll << " против " << dc
       << " — течение";
  if (shifted > 0) {
    text << " сдвинуло на " << shifted << " кл.";
  } else {
    text << " прижало к препятствию";
  }
  events.emplace_back(LogLineAdded{
      .line = LogLine{.author = AuthorName(actor),
                      .text = text.str(),
                      .timestamp = CurrentTimeSeconds()},
  });
  if (shifted > 0) {
    TriggerHazards(id, kHazardEnter, actor, events);
  }
}

}  // namespace dnd
