#include "core/game_server.h"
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
#include "core/levels.h"
#include "core/movement.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_light.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

#include "core/server_text.h"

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

auto GameServer::HandleReveal(const RevealArea& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "области открывает только DM"};
  }
  if (command.radius <= 0 || command.radius > kMaxRevealRadiusCells) {
    return CommandOutcome{.reject_reason = "некорректный радиус открытия"};
  }
  if (!state_.Map().Contains(command.cell)) {
    return CommandOutcome{.reject_reason = "клетка за пределами карты"};
  }
  if (!state_.RevealArea(command.cell, command.radius)) {
    return CommandOutcome{.accepted = true};
  }
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(RevealedUpdated{.cells = state_.Revealed()});
  return outcome;
}


auto GameServer::HandleHide(const HideArea& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "области закрывает только DM"};
  }
  if (command.radius <= 0 || command.radius > kMaxRevealRadiusCells) {
    return CommandOutcome{.reject_reason = "некорректный радиус закрытия"};
  }
  if (!state_.Map().Contains(command.cell)) {
    return CommandOutcome{.reject_reason = "клетка за пределами карты"};
  }
  if (!state_.HideArea(command.cell, command.radius)) {
    return CommandOutcome{.accepted = true};
  }
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(RevealedUpdated{.cells = state_.Revealed()});
  return outcome;
}


auto GameServer::HandleClearRevealed(bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "области открывает только DM"};
  }
  if (!state_.ClearRevealed()) {
    return CommandOutcome{.accepted = true};
  }
  RecomputeFog();
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(RevealedUpdated{});
  return outcome;
}


auto GameServer::IsVisibleTo(std::string_view actor, Cell cell) const -> bool {
  if (const FogOfWar* fog = PlayerFog(actor); fog != nullptr) {
    if (fog->IsVisible(cell)) {
      return true;
    }
  } else if (party_fog_.IsVisible(cell)) {
    // Игрок ещё не выбрал персонажа: ему показывают общий вид партии.
    return true;
  }
  return state_.IsRevealed(cell);
}


auto GameServer::IsExploredTo(std::string_view actor, Cell cell) const -> bool {
  const FogOfWar* own = PlayerFog(actor);
  const FogOfWar& fog = own != nullptr ? *own : party_fog_;
  return fog.IsExplored(cell) || state_.IsRevealed(cell);
}


auto GameServer::ClientSnapshot(std::string_view actor) const -> GameSnapshot {
  GameSnapshot snapshot = state_.Snapshot();
  std::erase_if(snapshot.tokens, [this, actor](const Token& token) -> bool {
    return !IsTokenVisibleTo(actor, token);
  });
  // Открытые DM-ом клетки клиенту не нужны: их видимость уже в тумане, а
  // список может быть длинным и повторялся бы в каждом обновлении вида.
  snapshot.revealed.clear();
  // Туман других игроков по сети не ходит: клиент получает только свой.
  snapshot.fog.clear();
  return snapshot;
}


auto GameServer::FogState(std::string_view actor) const -> FogSnapshot {
  if (const FogOfWar* fog = PlayerFog(actor); fog != nullptr) {
    return fog->Snapshot();
  }
  // До выбора персонажа игрок видит общий обзор партии; после — только свой.
  return party_fog_.Snapshot();
}


auto GameServer::FullFogState() const -> FogSnapshot {
  const int width = state_.Map().Width();
  const int height = state_.Map().Height();
  const auto cells =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  return FogSnapshot{
      .width = width,
      .height = height,
      .visible = std::vector<std::uint8_t>(cells, 1),
      .explored = std::vector<std::uint8_t>(cells, 1),
      .light = std::vector<std::uint8_t>(
          cells, static_cast<std::uint8_t>(LightLevel::kBright)),
  };
}


auto GameServer::IsTokenVisibleTo(std::string_view actor,
                                  const Token& token) const -> bool {
  // Сильное затемнение (тьма, дым) прячет существо, даже если клетку видно:
  // позиция неизвестна, пока оно само не выдаст себя.
  if (IsVisibleTo(actor, token.cell) &&
      state_.Map().ObscurementAt(token.cell) != Obscurement::kHeavy) {
    // Скрытного замечает пассивное Восприятие персонажей игрока.
    return !token.hidden || NoticesHidden(actor, token);
  }
  return false;
}


auto GameServer::NoticesHidden(std::string_view actor, const Token& token) const
    -> bool {
  // Свой токен игрок видит всегда, а DM — весь стол.
  if (SamePlayerName(actor, token.owner)) {
    return true;
  }
  int best = 0;
  bool has_character = false;
  // Сначала персонажи самого игрока; без них он смотрит общим обзором партии,
  // поэтому скрытного замечает любой персонаж партии.
  for (const Token& observer : state_.Tokens()) {
    if (observer.kind != TokenKind::kPlayer ||
        !SamePlayerName(observer.owner, actor)) {
      continue;
    }
    has_character = true;
    best = std::max(best, PassivePerception(observer));
  }
  if (!has_character) {
    for (const Token& observer : state_.Tokens()) {
      if (observer.kind == TokenKind::kPlayer) {
        best = std::max(best, PassivePerception(observer));
      }
    }
  }
  return best >= token.stealth_total;
}


auto GameServer::PassivePerception(const Token& observer) const -> int {
  // Тусклый свет даёт помеху на зрительное Восприятие: пассивное значение −5.
  const bool dim = light_.At(observer.cell) == LightLevel::kDim;
  return PassiveSkillScore(observer, Skill::kPerception, dim);
}


auto GameServer::EventVisibleTo(const Event& event,
                                std::string_view actor) const -> bool {
  return std::visit(
      [this, actor](const auto& ev) -> bool {
        using T = std::decay_t<decltype(ev)>;
        if constexpr (std::is_same_v<T, TokenMoved>) {
          return IsVisibleTo(actor, ev.to) &&
                 state_.Map().ObscurementAt(ev.to) != Obscurement::kHeavy;
        } else if constexpr (std::is_same_v<T, TokenAdded> ||
                             std::is_same_v<T, TokenUpdated>) {
          return IsTokenVisibleTo(actor, ev.token);
        }
        return true;
      },
      event);
}


auto GameServer::TakeViewDelta(std::string_view actor) -> std::vector<Event> {
  std::vector<Event> events;

  std::vector<TokenId> visible;
  visible.reserve(state_.Tokens().size());
  for (const Token& token : state_.Tokens()) {
    if (IsTokenVisibleTo(actor, token)) {
      visible.push_back(token.id);
    }
  }
  std::ranges::sort(visible);

  // Слепка может не быть (пир только подключился и ещё не получал полный
  // вид): тогда дельта — это весь видимый мир, а не потеря токенов.
  SentView& sent = sent_views_[PlayerNameKey(actor)];
  std::vector<TokenId> appeared;
  std::ranges::set_difference(visible, sent.tokens,
                              std::back_inserter(appeared));
  for (const TokenId id : appeared) {
    if (const Token* token = FindToken(id); token != nullptr) {
      events.emplace_back(TokenAdded{.token = *token});
    }
  }
  std::vector<TokenId> vanished;
  std::ranges::set_difference(sent.tokens, visible,
                              std::back_inserter(vanished));
  for (const TokenId id : vanished) {
    events.emplace_back(TokenRemoved{.id = id});
  }
  sent.tokens = std::move(visible);

  FogSnapshot fog = FogState(actor);
  const std::size_t cells = fog.visible.size();
  const bool same_map =
      sent.fog.width == fog.width && sent.fog.height == fog.height &&
      sent.fog.visible.size() == cells && sent.fog.explored.size() == cells &&
      sent.fog.light.size() == cells && fog.explored.size() == cells &&
      fog.light.size() == cells;
  const int width = std::max(fog.width, 1);
  const auto fog_cell = [&fog, width](std::size_t index) -> FogCell {
    return FogCell{
        .cell =
            Cell{
                .x = static_cast<int>(index % static_cast<std::size_t>(width)),
                .y = static_cast<int>(index / static_cast<std::size_t>(width))},
        .visible = fog.visible[index] != 0,
        .explored = fog.explored[index] != 0,
        .light = fog.light[index],
    };
  };
  FogChanged changed;
  for (std::size_t i = 0; i < cells; ++i) {
    // Другая карта: точечная правка невозможна, отдаём туман целиком.
    if (same_map && sent.fog.visible[i] == fog.visible[i] &&
        sent.fog.explored[i] == fog.explored[i] &&
        sent.fog.light[i] == fog.light[i]) {
      continue;
    }
    changed.cells.push_back(fog_cell(i));
  }
  if (!changed.cells.empty()) {
    events.emplace_back(std::move(changed));
  }
  sent.fog = std::move(fog);
  return events;
}


auto GameServer::MarkViewSent(std::string_view actor) -> void {
  SentView view;
  view.fog = FogState(actor);
  view.tokens.reserve(state_.Tokens().size());
  for (const Token& token : state_.Tokens()) {
    if (IsTokenVisibleTo(actor, token)) {
      view.tokens.push_back(token.id);
    }
  }
  std::ranges::sort(view.tokens);
  sent_views_.insert_or_assign(PlayerNameKey(actor), std::move(view));
}

}  // namespace dnd
