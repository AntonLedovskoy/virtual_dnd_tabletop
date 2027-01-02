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
#include "core/class_rules.h"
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

constexpr std::size_t kMaxDamageExpression = 64;

constexpr std::size_t kMaxRollLabel = 64;
}  // namespace

auto GameServer::HandleSay(const Say& command, const std::string& actor,
                           bool can_control_all) -> CommandOutcome {
  if (command.text.empty() || command.text.size() > kMaxChatLength) {
    return CommandOutcome{.reject_reason = "некорректное сообщение"};
  }
  if (command.text.starts_with("/create ") ||
      command.text.starts_with("/choose ")) {
    std::istringstream input(command.text);
    CharacterChoice choice;
    std::string extra;
    input >> choice.action;
    CommandOutcome invalid{
        .reject_reason =
            "выбор недоступен: проверьте класс, уровень, владения и бюджет",
    };
    if (choice.action == "/create") {
      Cell cell;
      Token draft;
      draft.kind = TokenKind::kPlayer;
      if (!can_control_all ||
          !(input >> cell.x >> cell.y >> choice.id >> choice.skills >>
            choice.species >> choice.background) ||
          (input >> extra) || !ApplyChoice(draft, choice, classes_, origins_)) {
        return invalid;
      }
      return HandleAddToken(
          AddToken{
              .name = "Персонаж",
              .cell = cell,
              .kind = TokenKind::kPlayer,
              .auto_hp = true,
          },
          can_control_all, &choice);
    }
    TokenId id = 0;
    if (!(input >> id >> choice.action >> choice.id) ||
        choice.action == "/create" ||
        (choice.action == "/class" && !(input >> choice.skills)) ||
        (input >> extra)) {
      return invalid;
    }
    const auto* token = FindToken(id);
    if (token == nullptr || !CanControl(*token, actor, can_control_all) ||
        !state_.ChooseCharacter(id, choice, classes_, origins_)) {
      return invalid;
    }
    RecomputeFog();
    const auto& updated = *token;
    CommandOutcome result;
    result.accepted = true;
    result.events.emplace_back(TokenUpdated{.token = updated});
    std::string label = updated.class_name;
    if (choice.action == "/subclass") {
      label = updated.subclass_name;
    }
    if (choice.action == "/species") {
      label = updated.species.name;
    }
    if (choice.action == "/feat") {
      label = updated.feats.back().name;
    }
    if (choice.action == "/background") {
      label = updated.background_name;
    }
    if (choice.action == "/asi") {
      label = "повышение характеристик";
    }
    result.events.emplace_back(LogLineAdded{
        .line =
            LogLine{
                .author = AuthorName(actor),
                .text = updated.name + " — " + label,
                .timestamp = CurrentTimeSeconds(),
            },
    });
    return result;
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = AuthorName(actor),
              .text = command.text,
              .timestamp = CurrentTimeSeconds(),
          },
  });
  return outcome;
}

auto GameServer::HandleRoll(const RollDice& command, const std::string& actor)
    -> CommandOutcome {
  if (command.count < 1 || command.count > kMaxDiceCount ||
      command.sides < kMinDiceSides || command.sides > kMaxDiceSides) {
    return CommandOutcome{.reject_reason = "некорректные кубы"};
  }

  std::uniform_int_distribution<int> distribution(1, command.sides);
  std::ostringstream text;
  text << "rolls " << command.count << "d" << command.sides << ": ";
  int total = 0;
  for (int i = 0; i < command.count; ++i) {
    const int roll = distribution(rng_);
    total += roll;
    if (i > 0) {
      text << " + ";
    }
    text << roll;
  }
  text << " = " << total;

  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = AuthorName(actor),
              .text = text.str(),
              .timestamp = CurrentTimeSeconds(),
          },
  });
  return outcome;
}

auto GameServer::HandleRollExpression(const RollExpression& command,
                                      const std::string& actor)
    -> CommandOutcome {
  DiceExpression expression;
  if (command.expression.empty() ||
      command.expression.size() > kMaxDamageExpression ||
      !ParseDiceExpression(command.expression, expression)) {
    return CommandOutcome{.reject_reason = "некорректное выражение кубов"};
  }
  if (command.label.size() > kMaxRollLabel) {
    return CommandOutcome{.reject_reason = "слишком длинная подпись броска"};
  }

  const DiceRollResult result = RollDiceExpression(expression, rng_);
  std::ostringstream text;
  if (!command.label.empty()) {
    text << command.label << ": ";
  }
  text << command.expression << " = " << result.breakdown;
  if (result.breakdown != std::to_string(result.total)) {
    text << " = " << result.total;
  }

  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = AuthorName(actor),
              .text = text.str(),
              .timestamp = CurrentTimeSeconds(),
          },
  });
  return outcome;
}

auto GameServer::HandleSkillCheck(const SkillCheck& command,
                                  bool can_control_all) -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "проверки бросает только DM"};
  }
  const Token* token = FindToken(command.id);
  if (token == nullptr) {
    return CommandOutcome{.reject_reason = "токен не найден"};
  }
  if (!IsValidSkill(command.skill)) {
    return CommandOutcome{.reject_reason = "неизвестный навык"};
  }
  if (command.dc <= 0 || command.dc > kMaxSaveDc) {
    return CommandOutcome{.reject_reason = "некорректная КС проверки"};
  }
  const bool helped = token->helped;
  const int bonus = SkillCheckBonus(*token, command.skill);
  const DiceExpression expression{
      .count = 1,
      .sides = 20,
      .modifier = bonus,
      .advantage = helped,
      .disadvantage = SkillCheckDisadvantage(*token, command.skill),
  };
  CommandOutcome outcome;
  outcome.accepted = true;
  const DiceRollResult roll =
      InspiredRollDice(command.id, expression, &outcome.events);
  if (helped) {
    if (const std::optional<Token> cleared =
            state_.ClearTokenHelped(command.id);
        cleared.has_value()) {
      outcome.events.emplace_back(TokenUpdated{.token = *cleared});
    }
  }
  std::ostringstream text;
  text << "Проверка (" << SkillName(command.skill) << "): " << token->name;
  if (helped) {
    text << " с преимуществом";
  }
  text << ", " << FormatD20Roll(bonus, roll) << " против КС " << command.dc
       << " — " << CheckOutcomeWord(roll.total, command.dc);
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = "DM",
              .text = text.str(),
              .timestamp = CurrentTimeSeconds(),
          },
  });
  return outcome;
}

auto GameServer::HandleSetAoe(const SetAoe& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "шаблон области ставит только DM"};
  }
  if (!state_.SetAoe(command.aoe)) {
    return CommandOutcome{.reject_reason = "некорректный шаблон области"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(AoeUpdated{.aoe = state_.Aoe()});
  return outcome;
}

auto GameServer::HandlePing(const PingAt& command, const std::string& actor)
    -> CommandOutcome {
  if (!state_.Map().Contains(command.cell)) {
    return CommandOutcome{.reject_reason = "Метка за пределами карты"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(
      PingMarker{.cell = command.cell, .author = AuthorName(actor)});
  return outcome;
}

auto GameServer::HandleSetMapBackground(const SetMapBackground& command,
                                        bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "подложку карты меняет только DM"};
  }
  if (!state_.SetBackground(command.background)) {
    return CommandOutcome{.reject_reason = "некорректная подложка карты"};
  }
  CommandOutcome outcome;
  outcome.accepted = true;
  outcome.events.emplace_back(
      MapBackgroundUpdated{.background = state_.Background()});
  return outcome;
}

namespace {
auto LogFeatures(std::ostringstream& line, const ClassProgression& profile,
                 int level) -> void {
  for (const auto& feature : profile.features) {
    if (feature.level != level) {
      continue;
    }
    switch (feature.effect) {
      case ClassEffect::kAsi:
        line << ", повышение характеристик (требуется выбор)";
        break;
      case ClassEffect::kEpicBoon:
        line << ", эпический дар (требуется выбор)";
        break;
      case ClassEffect::kExtraAttack:
        line << ", атак за действие: " << feature.attacks;
        break;
      case ClassEffect::kUnarmoredAc:
        line << ", защита без доспехов";
        break;
      case ClassEffect::kSpellSlots:
        line << ", ячейки заклинаний";
        break;
    }
  }
}
}  // namespace

auto GameServer::HandleAwardXp(const AwardXp& command, bool can_control_all)
    -> CommandOutcome {
  if (!can_control_all) {
    return CommandOutcome{.reject_reason = "опыт начисляет только DM"};
  }
  if (command.amount <= 0 || command.amount > kMaxXpAward) {
    return CommandOutcome{.reject_reason = "некорректное количество опыта"};
  }

  std::vector<TokenId> targets;
  if (command.party) {
    for (const Token& token : state_.Tokens()) {
      if (token.kind == TokenKind::kPlayer) {
        targets.push_back(token.id);
      }
    }
    if (targets.empty()) {
      return CommandOutcome{.reject_reason = "в партии нет персонажей"};
    }
  } else {
    const Token* token = FindToken(command.id);
    if (token == nullptr) {
      return CommandOutcome{.reject_reason = "токен не найден"};
    }
    if (token->kind != TokenKind::kPlayer) {
      return CommandOutcome{.reject_reason = "опыт получают только персонажи"};
    }
    targets.push_back(command.id);
  }

  CommandOutcome outcome;
  outcome.accepted = true;
  std::ostringstream summary;
  if (command.party) {
    summary << "Партия получает " << command.amount << " опыта";
  } else {
    summary << FindToken(targets.front())->name << " получает "
            << command.amount << " опыта";
  }
  outcome.events.emplace_back(LogLineAdded{
      .line =
          LogLine{
              .author = "DM",
              .text = summary.str(),
              .timestamp = CurrentTimeSeconds(),
          },
  });

  for (const TokenId id : targets) {
    const Token* token = FindToken(id);
    const std::string name = token->name;
    const int before = LevelForXp(token->xp);
    const int hp_per_level =
        HitPointsPerLevel(token->hit_die, EffectiveConModifier(*token));
    const auto* entry = FindClass(*token, classes_);
    const std::optional<Token> updated =
        state_.AddXp(id, command.amount, entry);
    if (!updated.has_value()) {
      continue;
    }
    outcome.events.emplace_back(TokenUpdated{.token = *updated});
    const int after = LevelForXp(updated->xp);
    for (int level = before + 1; level <= after; ++level) {
      std::ostringstream line;
      line << name << " получает " << level << " уровень: +" << hp_per_level
           << " к максимуму HP";
      if (ProficiencyBonus(level) > ProficiencyBonus(level - 1)) {
        line << ", бонус мастерства +" << ProficiencyBonus(level);
      }
      if (entry != nullptr) {
        const auto* child = FindSubclass(*updated, *entry);
        if (level == entry->subclass_level && child == nullptr) {
          line << ", подкласс (требуется выбор)";
        }
        LogFeatures(line, *entry, level);
        if (child != nullptr) {
          LogFeatures(line, *child, level);
        }
      } else if (IsAbilityScoreLevel(level)) {
        line << ", повышение характеристик";
      } else if (level == kEpicBoonLevel) {
        line << ", эпический дар";
      }
      outcome.events.emplace_back(LogLineAdded{
          .line =
              LogLine{
                  .author = "DM",
                  .text = line.str(),
                  .timestamp = CurrentTimeSeconds(),
              },
      });
    }
  }
  return outcome;
}

}  // namespace dnd
