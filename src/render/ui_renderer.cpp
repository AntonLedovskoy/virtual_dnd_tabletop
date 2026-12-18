#include "render/ui_renderer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <ranges>
#include <span>
#include <string>
#include <system_error>

#include "app/strings.h"
#include "core/abilities.h"
#include "core/attack.h"
#include "core/conditions.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/skills.h"
#include "core/snapshot.h"
#include "core/spell.h"
#include "core/units.h"
#include "render/text_renderer.h"

namespace dnd {
namespace {

constexpr SDL_Color kPanelBackground{
    .r = 0x0c, .g = 0x0c, .b = 0x12, .a = 0xd0};
constexpr SDL_Color kModalBackground{
    .r = 0x0c, .g = 0x0c, .b = 0x12, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kPanelBorder{
    .r = 0x3a, .g = 0x3a, .b = 0x48, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kLogText{
    .r = 0xdc, .g = 0xdc, .b = 0xe4, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kAuthorText{
    .r = 0x9c, .g = 0xc8, .b = 0xff, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kInputText{
    .r = 0xff, .g = 0xff, .b = 0xff, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kHintText{
    .r = 0x80, .g = 0x80, .b = 0x90, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kErrorText{
    .r = 0xff, .g = 0x90, .b = 0x90, .a = SDL_ALPHA_OPAQUE};

constexpr int kPadding = 12;
constexpr std::size_t kVisibleSceneRows = 6;
constexpr int kLineSpacing = 4;
// Геометрия панелей общая для отрисовки и попадания мышью.
constexpr int kPanelPadding = 10;
constexpr int kInitiativePanelWidth = 230;
constexpr int kInitiativePanelTop = 12;
constexpr int kInitiativeMaxRows = 10;
constexpr int kPlayersPanelWidth = 220;
constexpr int kPlayersPanelX = 12;
constexpr int kPlayersMaxRows = 8;
constexpr float kScenesPanelWidth = 760.0F;
constexpr float kScenesPanelHeight = 420.0F;
constexpr float kCombatPanelWidth = 640.0F;
constexpr float kCombatPanelHeight = 460.0F;
constexpr std::size_t kVisibleCombatRows = 14;

auto SetDrawColor(SDL_Renderer* renderer, SDL_Color color) -> void {
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

auto ParticipantsInTurnOrder(const std::vector<Token>& tokens,
                             const Encounter& encounter)
    -> std::vector<const Token*> {
  // В панели только участники боя и в том порядке, в каком они ходят. Токен,
  // скрытый туманом игрока, в его срезе отсутствует — строку не рисуем.
  std::vector<const Token*> ordered;
  ordered.reserve(encounter.order.size());
  for (const TokenId id : encounter.order) {
    for (const Token& token : tokens) {
      if (token.id == id) {
        ordered.push_back(&token);
        break;
      }
    }
  }
  return ordered;
}

auto KindLabel(TokenKind kind) -> std::string_view {
  switch (kind) {
    case TokenKind::kPlayer:
      return strings::kPlayer;
    case TokenKind::kNpc:
      return strings::kNpc;
    case TokenKind::kMonster:
      return strings::kMonster;
  }
  return strings::kMonster;
}

auto FormatLogTime(std::uint32_t timestamp) -> std::string {
  if (timestamp == 0) {
    return {};
  }
  const auto time = static_cast<std::time_t>(timestamp);
  const std::tm* local = std::localtime(&time);
  if (local == nullptr) {
    return {};
  }
  std::array<char, 16> buffer{};
  if (std::strftime(buffer.data(), buffer.size(), "%H:%M:%S", local) == 0) {
    return {};
  }
  return buffer.data();
}

constexpr float kHistoryPadding = 24.0F;

// Раскладка модального журнала: панель ужимается под высоту окна, поэтому
// на маленьком логическом экране видно меньше строк, а подсказка не обрезана.
struct HistoryLayout {
  float width = 0.0F;
  float height = 0.0F;
  float line_height = 0.0F;
  float hint_height = 0.0F;
  int rows = 0;
};

auto BuildHistoryLayout(TextRenderer* text, int window_width, int window_height)
    -> HistoryLayout {
  constexpr int line_spacing = 3;
  constexpr float window_margin = 20.0F;
  const float line_height = text->LineHeight() + line_spacing;
  const float width =
      std::clamp(static_cast<float>(window_width) - 80.0F, 560.0F, 1100.0F);
  const float content_width = width - (2.0F * kHistoryPadding);
  // Подсказка измеряется: при узком окне она переносится на две строки, и
  // фиксированный запас в две строки её обрезал.
  const float hint_height =
      std::max(line_height,
               text->Measure(strings::kLogHistoryHint, content_width).height);
  const float fixed_height =
      (2.0F * kHistoryPadding) + (3.0F * line_height) + hint_height;
  const float available =
      std::max(fixed_height + line_height,
               static_cast<float>(window_height) - (2.0F * window_margin));
  const int rows = std::clamp(static_cast<int>((available - fixed_height) /
                                               std::max(1.0F, line_height)),
                              1, kLogHistoryVisibleRows);
  return HistoryLayout{
      .width = width,
      .height = fixed_height + (static_cast<float>(rows) * line_height),
      .line_height = line_height,
      .hint_height = hint_height,
      .rows = rows,
  };
}

// Вес предмета словом: 1 фунт, 2 фунта, 5 фунтов.
auto FormatPounds(int pounds) -> std::string {
  const int mod100 = pounds % 100;
  const int mod10 = pounds % 10;
  std::string_view unit = strings::kSheetPoundMany;
  if (mod100 < 11 || mod100 > 14) {
    if (mod10 == 1) {
      unit = strings::kSheetPoundOne;
    } else if (mod10 >= 2 && mod10 <= 4) {
      unit = strings::kSheetPoundFew;
    }
  }
  return std::to_string(pounds) + " " + std::string(unit);
}

// Урон активного оружия для листа и карточки: у безоружного удара в режиме
// характеристик к базовой единице прибавляется модификатор Силы, поэтому
// голая «1» вводила бы в заблуждение.
auto ActiveDamageText(const Token& token, const AttackProfile& weapon)
    -> std::string {
  if (token.attacks.empty()) {
    return std::string(strings::kSheetUnarmedDamage);
  }
  return weapon.damage;
}

}  // namespace

auto RenderSize(SDL_Renderer* renderer, int& width, int& height) -> bool {
  if (renderer == nullptr) {
    return false;
  }
  int logical_width = 0;
  int logical_height = 0;
  SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
  if (SDL_GetRenderLogicalPresentation(renderer, &logical_width,
                                       &logical_height, &mode) &&
      mode != SDL_LOGICAL_PRESENTATION_DISABLED && logical_width > 0 &&
      logical_height > 0) {
    width = logical_width;
    height = logical_height;
    return true;
  }
  return SDL_GetRenderOutputSize(renderer, &width, &height);
}

auto DrawLogPanel(SDL_Renderer* renderer, TextRenderer* text,
                  const std::vector<LogLine>& lines, bool typing,
                  const std::string& input, std::string_view hint, int scroll)
    -> float {
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0.0F;
  }
  if (window_width <= 0 || window_height <= 0) {
    return 0.0F;
  }

  const auto max_text_width =
      static_cast<float>(window_width - (2 * kPadding)) - 160.0F;
  const int line_height =
      text != nullptr ? static_cast<int>(text->LineHeight()) : 16;
  // При вводе на месте подсказки стоит строка чата: место под неё всё равно
  // нужно, поэтому по умолчанию считаем одну строку.
  int hint_line_count = 1;
  if (!typing && text != nullptr) {
    hint_line_count = 0;
    if (!hint.empty()) {
      const float hint_height = text->Measure(hint, max_text_width).height;
      const float row_height =
          std::max(1.0F, text->LineHeight() + kLineSpacing);
      hint_line_count =
          std::max(1, static_cast<int>(std::ceil(hint_height / row_height)));
    }
  }
  const int content_height = (kLogVisibleLines * (line_height + kLineSpacing)) +
                             (hint_line_count * (line_height + kLineSpacing));
  const int panel_height = content_height + (2 * kPadding);
  const auto panel_top = static_cast<float>(window_height - panel_height);

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = 0.0F,
      .y = panel_top,
      .w = static_cast<float>(window_width),
      .h = static_cast<float>(panel_height),
  };
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderLine(renderer, 0.0F, panel_top, static_cast<float>(window_width),
                 panel_top);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const int total = static_cast<int>(lines.size());
  const int max_scroll = std::max(0, total - kLogVisibleLines);
  const int offset = std::clamp(scroll, 0, max_scroll);
  const int first_line = std::max(0, total - kLogVisibleLines - offset);
  const int last_line = std::min(total, first_line + kLogVisibleLines);
  auto y = panel_top + static_cast<float>(kPadding);
  for (int i = first_line; i < last_line; ++i) {
    const LogLine& line = lines[static_cast<std::size_t>(i)];
    const auto left = static_cast<float>(kPadding);
    auto x = left;
    const std::string time = FormatLogTime(line.timestamp);
    if (!time.empty() && text != nullptr) {
      const std::string prefix = "[" + time + "] ";
      text->Draw(prefix, x, y, kHintText, max_text_width);
      x += text->Measure(prefix).width;
    }
    if (!line.author.empty() && text != nullptr) {
      const std::string author = line.author + ":";
      const float available = max_text_width - (x - left);
      if (available > 0.0F) {
        text->Draw(author, x, y, kAuthorText, available);
      }
      x += text->Measure(author + " ").width;
    }
    const float text_width = max_text_width - (x - left);
    if (text != nullptr && text_width > 0.0F) {
      text->Draw(line.text, x, y, kLogText, text_width);
    }
    y += static_cast<float>(line_height + kLineSpacing);
  }

  const float input_y =
      panel_top + static_cast<float>(kPadding) +
      static_cast<float>(kLogVisibleLines * (line_height + kLineSpacing));
  if (text != nullptr) {
    if (typing) {
      text->Draw("> " + input + "_", static_cast<float>(kPadding), input_y,
                 kInputText, max_text_width);
    } else if (offset > 0) {
      const std::string scrolled = std::string(strings::kLogScrolledPrefix) +
                                   std::to_string(offset) +
                                   std::string(strings::kLogScrolledSuffix);
      text->Draw(scrolled, static_cast<float>(kPadding), input_y, kHintText,
                 max_text_width);
    } else if (!hint.empty()) {
      text->DrawWrapped(hint, static_cast<float>(kPadding), input_y, kHintText,
                        max_text_width);
    }
  }
  return panel_top;
}

auto DrawLogHistoryPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<HistoryLine>& lines,
                         const std::vector<std::size_t>& matches,
                         std::string_view query, int scroll) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const HistoryLayout layout =
      BuildHistoryLayout(text, window_width, window_height);
  const float line_height = layout.line_height;
  const float width = layout.width;
  const float height = layout.height;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + kHistoryPadding;
  const float content_width = width - (2.0F * kHistoryPadding);
  auto cursor_y = y + kHistoryPadding;
  text->Draw(strings::kLogHistoryTitle, left, cursor_y, kInputText,
             content_width);
  cursor_y += line_height;
  text->Draw(std::string(strings::kLogHistorySearch) + std::string(query) + "_",
             left, cursor_y, kInputText, content_width);
  cursor_y += line_height;

  std::string count;
  if (lines.empty()) {
    count = std::string(strings::kLogHistoryEmpty);
  } else if (query.empty()) {
    count =
        std::string(strings::kLogHistoryCount) + std::to_string(lines.size());
  } else {
    count = std::string(strings::kLogHistoryFound) +
            std::to_string(matches.size()) +
            std::string(strings::kLogHistoryOf) + std::to_string(lines.size());
  }
  text->Draw(count, left, cursor_y, kHintText, content_width);
  cursor_y += line_height;

  const int total = static_cast<int>(matches.size());
  const int max_scroll = std::max(0, total - layout.rows);
  const int offset = std::clamp(scroll, 0, max_scroll);
  const int first = std::max(0, total - layout.rows - offset);
  const int last = std::min(total, first + layout.rows);
  for (int i = first; i < last; ++i) {
    const HistoryLine& line = lines[matches[static_cast<std::size_t>(i)]];
    if (line.header) {
      const std::string header =
          std::string(strings::kLogHistorySessionPrefix) + line.time +
          std::string(strings::kLogHistorySessionSuffix);
      text->Draw(header, left, cursor_y, kAuthorText, content_width);
    } else {
      auto row_x = left;
      if (!line.time.empty()) {
        const std::string stamp = "[" + line.time + "] ";
        text->Draw(stamp, left, cursor_y, kHintText, content_width);
        row_x += text->Measure(stamp).width;
      }
      if (!line.author.empty()) {
        const std::string author = line.author + ":";
        const float available = content_width - (row_x - left);
        if (available > 0.0F) {
          text->Draw(author, row_x, cursor_y, kAuthorText, available);
        }
        row_x += text->Measure(author + " ").width;
      }
      const float available = content_width - (row_x - left);
      if (available > 0.0F) {
        text->Draw(line.text, row_x, cursor_y, kLogText, available);
      }
    }
    cursor_y += line_height;
  }

  const float hint_y = y + height - kHistoryPadding - layout.hint_height;
  text->DrawWrapped(strings::kLogHistoryHint, left, hint_y, kHintText,
                    content_width);
}

auto LogHistoryVisibleRows(SDL_Renderer* renderer, TextRenderer* text) -> int {
  if (renderer == nullptr || text == nullptr) {
    return kLogHistoryVisibleRows;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height) || window_width <= 0 ||
      window_height <= 0) {
    return kLogHistoryVisibleRows;
  }
  return BuildHistoryLayout(text, window_width, window_height).rows;
}

auto DrawInitiativePanel(SDL_Renderer* renderer, TextRenderer* text,
                         const std::vector<Token>& tokens,
                         const Encounter& encounter) -> void {
  if (text == nullptr || tokens.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  if (window_width <= 0 || window_height <= 0) {
    return;
  }

  std::vector<const Token*> sorted = ParticipantsInTurnOrder(tokens, encounter);

  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kInitiativeMaxRows, static_cast<int>(sorted.size()));
  const int panel_height = ((rows + 1) * line_height) + (2 * kPanelPadding);
  const auto panel_x =
      static_cast<float>(window_width - kInitiativePanelWidth - 12);
  const auto panel_top = static_cast<float>(kInitiativePanelTop);
  const SDL_FRect panel{
      .x = panel_x,
      .y = panel_top,
      .w = static_cast<float>(kInitiativePanelWidth),
      .h = static_cast<float>(panel_height),
  };
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = panel_x + static_cast<float>(kPanelPadding);
  const auto max_text_width =
      static_cast<float>(kInitiativePanelWidth - (2 * kPanelPadding));
  auto y = panel_top + static_cast<float>(kPanelPadding);
  const std::string title = encounter.active
                                ? std::string(strings::kInitiative) + " — " +
                                      std::string(strings::kRound) + " " +
                                      std::to_string(encounter.round)
                                : std::string(strings::kInitiative);
  text->Draw(title, text_x, y, kAuthorText, max_text_width);
  y += static_cast<float>(line_height);

  for (int i = 0; i < rows; ++i) {
    const Token& token = *sorted[static_cast<std::size_t>(i)];
    const bool current = encounter.active &&
                         encounter.turn_index < encounter.order.size() &&
                         encounter.order[encounter.turn_index] == token.id;
    const std::string line = (current ? "> " : "  ") +
                             std::to_string(token.initiative) + "  " +
                             token.name + "  " + std::to_string(token.hp) +
                             "/" + std::to_string(token.max_hp);
    text->Draw(line, text_x, y, current ? kAuthorText : kLogText,
               max_text_width);
    y += static_cast<float>(line_height);
  }
}

auto DrawTokenPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token* token, const std::string& player_name,
                    bool is_client, bool can_claim, MovementInfo movement,
                    bool in_combat,
                    const std::vector<ActiveEffect>& active_effects) -> float {
  if (renderer == nullptr || text == nullptr || token == nullptr) {
    return 0.0F;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0.0F;
  }
  if (window_width <= 0 || window_height <= 0) {
    return 0.0F;
  }

  std::string owner = token->owner;
  if (owner.empty()) {
    owner = std::string(strings::kFree);
  } else if (SamePlayerName(owner, kDmOwner)) {
    owner = std::string(strings::kOwnerDmLabel);
  }
  const int level = LevelForXp(token->xp);
  std::vector<std::string> lines;
  lines.emplace_back(std::string(strings::kName) + ": " + token->name);
  lines.emplace_back(std::string(strings::kKind) + ": " +
                     std::string(KindLabel(token->kind)));
  lines.emplace_back(std::string(strings::kOwner) + ": " + owner);
  std::string hp_line = std::string(strings::kHp) + ": " +
                        std::to_string(token->hp) + "/" +
                        std::to_string(token->max_hp);
  if (token->temp_hp > 0) {
    hp_line += " (+" + std::to_string(token->temp_hp) + ")";
  }
  if (IsBloodied(*token)) {
    hp_line += "  " + std::string(strings::kStateBloodied);
  }
  hp_line += "   " + std::string(strings::kInitiativeShort) + " " +
             std::to_string(token->initiative) + "   " +
             std::string(strings::kLevelShort) + " " + std::to_string(level);
  lines.push_back(std::move(hp_line));
  if (token->kind == TokenKind::kPlayer) {
    std::string xp_line =
        std::string(strings::kXpShort) + ": " + std::to_string(token->xp) + "/";
    xp_line += level < kMaxLevel ? std::to_string(XpForLevel(level + 1))
                                 : std::string(strings::kXpMax);
    lines.push_back(std::move(xp_line));
    lines.emplace_back(
        std::string(strings::kHitDiceShort) + ": " +
        std::to_string(HitDiceAvailable(level, token->hit_dice_spent)) + "/" +
        std::to_string(HitDiceMaximum(level)));
  }
  // Скорость в карточке — действующая: доспех без нужной Силы, истощение и
  // обездвиживающие состояния уже учтены (те же числа, что в бюджете хода).
  lines.emplace_back(std::string(strings::kSheetAc) + ": " +
                     std::to_string(EffectiveArmorClass(*token)) + " (" +
                     std::string(ArmorClassSource(*token)) + ")");
  lines.emplace_back(std::string(strings::kSheetSpeed) + ": " +
                     FormatMeters(EffectiveSpeedCells(*token)));
  // Ячейки заклинаний (10.3): максимумы по уровню; пустая книга — «нет ячеек».
  const std::string slots =
      FormatSpellSlots(token->slots_max, token->slots_used);
  lines.emplace_back(
      std::string(strings::kSpellSlotsLabel) + ": " +
      (slots.empty() ? std::string(strings::kSpellSlotsEmpty) : slots));
  // Одна концентрация на заклинателя: имя эффекта в карточке.
  for (const ActiveEffect& effect : active_effects) {
    if (effect.caster == token->id && effect.concentration) {
      lines.emplace_back(std::string(strings::kConcentrationLabel) + ": " +
                         effect.name);
      break;
    }
  }
  if (movement == MovementInfo::kBudget) {
    // Запас с учётом истощения и обездвиживающих состояний.
    const int budget = EffectiveSpeedCells(*token) + token->movement_bonus;
    const int left = std::max(0, budget - token->movement_used);
    lines.emplace_back(
        std::string(strings::kMovementLeft) + ": " + FormatMeters(left) + " " +
        std::string(strings::kMovementOf) + " " + FormatMeters(budget));
  } else if (movement == MovementInfo::kFree) {
    lines.emplace_back(strings::kMovementFree);
  }
  if (in_combat) {
    const auto counter = [](bool used) -> std::string_view {
      return used ? strings::kCounterSpent : strings::kCounterAvailable;
    };
    lines.emplace_back(std::string(strings::kActionCounter) + ": " +
                       std::string(counter(token->action_used)) + "   " +
                       std::string(strings::kActionBonusShort) + ": " +
                       std::string(counter(token->bonus_action_used)));
    lines.emplace_back(std::string(strings::kActionReaction) + ": " +
                       std::string(counter(token->reaction_used)));
  }
  if (!token->conditions.empty()) {
    std::string condition_line = std::string(strings::kConditions) + ": ";
    for (std::size_t i = 0; i < token->conditions.size(); ++i) {
      if (i > 0) {
        condition_line += ", ";
      }
      condition_line += token->conditions[i].name;
      if (token->conditions[i].seconds > 0) {
        condition_line +=
            " (" + FormatConditionDuration(token->conditions[i].seconds) + ")";
      }
    }
    lines.push_back(std::move(condition_line));
  }
  // Снаряжение: активное оружие и груз. Пустой список атак — старый ручной
  // лист, тогда строка не нужна.
  if (const AttackProfile* weapon = ActiveAttackProfile(*token);
      weapon != nullptr) {
    // Безоружный удар — без костей: урон уходит на отдельную строку, иначе
    // «1 + мод Силы» не влезает в узкую карточку.
    const bool unarmed = token->attacks.empty();
    std::string weapon_line =
        std::string(strings::kSheetWeapons) + ": " + weapon->name;
    if (!unarmed) {
      weapon_line += " " + weapon->damage;
    }
    if (token->attacks.size() > 1) {
      weapon_line += " (" + std::to_string(token->attack_index + 1) + "/" +
                     std::to_string(token->attacks.size()) + ")";
    }
    lines.push_back(std::move(weapon_line));
    if (unarmed) {
      lines.push_back(std::string(strings::kSheetDamage) + ": " +
                      std::string(strings::kSheetUnarmedDamage));
    }
    if (token->ammo > 0) {
      // Боеприпасы отдельной строкой: в карточке ширина узкая и длинная
      // строка оружия обрезалась многоточием.
      lines.push_back(std::string(strings::kSheetAmmo) + ": " +
                      std::to_string(token->ammo));
    }
  }
  if (IsEncumbered(*token)) {
    lines.emplace_back(std::string(strings::kSheetEncumbered) + " " +
                       std::to_string(CarriedWeightPounds(*token)) + "/" +
                       std::to_string(CarryCapacityPounds(*token)) + " " +
                       std::string(strings::kSheetPounds));
  }
  // Метки состояний проверок: их видно до броска, который их снимает.
  std::string state_line;
  const auto add_state = [&state_line](std::string_view label) -> void {
    if (!state_line.empty()) {
      state_line += ", ";
    }
    state_line += label;
  };
  if (token->hidden) {
    add_state(strings::kStateHidden);
  }
  if (token->readied) {
    add_state(strings::kStateReadied);
  }
  if (token->helped) {
    add_state(strings::kStateHelped);
  }
  if (!state_line.empty()) {
    lines.push_back(std::move(state_line));
  }

  std::vector<std::string> hints;
  if (is_client && can_claim) {
    hints.emplace_back(strings::kClaimHint);
  }
  if (is_client && SamePlayerName(token->owner, player_name)) {
    hints.emplace_back(strings::kYourToken);
  }
  if (!is_client) {
    hints.emplace_back(strings::kDmSpawnHint);
    hints.emplace_back(strings::kDmCommandHint);
    hints.emplace_back(strings::kColorHint);
  }

  constexpr int panel_width = 300;
  constexpr int panel_padding = 10;
  constexpr auto hint_width =
      static_cast<float>(panel_width - (2 * panel_padding));
  const float text_line_height = std::max(1.0F, text->LineHeight());
  int hint_row_count = 0;
  for (const std::string& hint : hints) {
    const float hint_height = text->Measure(hint, hint_width).height;
    hint_row_count += std::max(
        1, static_cast<int>(std::ceil(hint_height / text_line_height)));
  }

  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const auto row_count = static_cast<int>(1 + lines.size() + hint_row_count);
  const int panel_height = (row_count * line_height) + (2 * panel_padding);

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = 12.0F,
      .y = 12.0F,
      .w = static_cast<float>(panel_width),
      .h = static_cast<float>(panel_height),
  };
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = 12.0F + static_cast<float>(panel_padding);
  const auto max_text_width =
      static_cast<float>(panel_width - (2 * panel_padding));
  auto y = 12.0F + static_cast<float>(panel_padding);
  text->Draw(std::string(strings::kToken), text_x, y, kAuthorText,
             max_text_width);
  y += static_cast<float>(line_height);
  for (const std::string& line : lines) {
    text->Draw(line, text_x, y, kLogText, max_text_width);
    y += static_cast<float>(line_height);
  }
  for (const std::string& hint : hints) {
    y = text->DrawWrapped(hint, text_x, y, kHintText, max_text_width) + 4.0F;
  }
  return panel.y + panel.h;
}

auto DrawPlayersPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const std::vector<std::string>& players, float panel_y)
    -> void {
  if (renderer == nullptr || text == nullptr || players.empty()) {
    return;
  }
  const auto panel_padding = static_cast<float>(kPanelPadding);
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kPlayersMaxRows, static_cast<int>(players.size()));
  const int panel_height = ((rows + 1) * line_height) + (2 * kPanelPadding);

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  const SDL_FRect panel{
      .x = static_cast<float>(kPlayersPanelX),
      .y = panel_y,
      .w = static_cast<float>(kPlayersPanelWidth),
      .h = static_cast<float>(panel_height),
  };
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto text_x = static_cast<float>(kPlayersPanelX) + panel_padding;
  const auto max_text_width =
      static_cast<float>(kPlayersPanelWidth - (2 * kPanelPadding));
  auto y = panel_y + panel_padding;
  text->Draw(std::string(strings::kPlayers), text_x, y, kAuthorText,
             max_text_width);
  y += static_cast<float>(line_height);
  for (int i = 0; i < rows; ++i) {
    text->Draw(players[static_cast<std::size_t>(i)], text_x, y, kLogText,
               max_text_width);
    y += static_cast<float>(line_height);
  }
}

auto InitiativeTokenAt(SDL_Renderer* renderer, TextRenderer* text,
                       const std::vector<Token>& tokens,
                       const Encounter& encounter, float px, float py)
    -> TokenId {
  if (renderer == nullptr || text == nullptr || tokens.empty()) {
    return 0;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return 0;
  }
  const auto panel_x =
      static_cast<float>(window_width - kInitiativePanelWidth - 12);
  if (px < panel_x || px > panel_x + kInitiativePanelWidth) {
    return 0;
  }
  std::vector<const Token*> sorted = ParticipantsInTurnOrder(tokens, encounter);
  if (sorted.empty()) {
    return 0;
  }
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows =
      std::min<int>(kInitiativeMaxRows, static_cast<int>(sorted.size()));
  const auto first_row_y =
      static_cast<float>(kInitiativePanelTop + kPanelPadding + line_height);
  if (py < first_row_y) {
    return 0;
  }
  const auto row =
      static_cast<int>((py - first_row_y) / static_cast<float>(line_height));
  if (row < 0 || row >= rows) {
    return 0;
  }
  return sorted[static_cast<std::size_t>(row)]->id;
}

auto PlayerRowAt(SDL_Renderer* renderer, TextRenderer* text,
                 std::size_t players, float panel_y, float px, float py)
    -> int {
  if (renderer == nullptr || text == nullptr || players == 0) {
    return -1;
  }
  if (px < kPlayersPanelX || px > kPlayersPanelX + kPlayersPanelWidth) {
    return -1;
  }
  const int line_height = static_cast<int>(text->LineHeight()) + 4;
  const int rows = std::min<int>(kPlayersMaxRows, static_cast<int>(players));
  const auto first_row_y =
      panel_y + static_cast<float>(kPanelPadding + line_height);
  if (py < first_row_y) {
    return -1;
  }
  const auto row =
      static_cast<int>((py - first_row_y) / static_cast<float>(line_height));
  if (row < 0 || row >= rows) {
    return -1;
  }
  return row;
}

auto SceneRowAt(SDL_Renderer* renderer, TextRenderer* text,
                const std::vector<Scene>& scenes, std::size_t selected,
                float px, float py) -> std::size_t {
  if (renderer == nullptr || text == nullptr || scenes.empty()) {
    return kNoScene;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return kNoScene;
  }
  const float x = (static_cast<float>(window_width) - kScenesPanelWidth) / 2.0F;
  const float y =
      (static_cast<float>(window_height) - kScenesPanelHeight) / 2.0F;
  if (px < x || px > x + kScenesPanelWidth || py < y ||
      py > y + kScenesPanelHeight) {
    return kNoScene;
  }
  std::size_t first = 0;
  if (scenes.size() > kVisibleSceneRows) {
    first = selected > kVisibleSceneRows / 2
                ? selected - (kVisibleSceneRows / 2)
                : 0;
    first = std::min(first, scenes.size() - kVisibleSceneRows);
  }
  const float rows_top = y + 18.0F + text->LineHeight() + 10.0F;
  const float row_height =
      (text->LineHeight() + 2.0F) + (text->LineHeight() + 6.0F);
  const float rows_bottom = y + kScenesPanelHeight - 56.0F;
  if (py < rows_top || py >= rows_bottom) {
    return kNoScene;
  }
  const auto row = static_cast<std::size_t>((py - rows_top) / row_height);
  if (row >= kVisibleSceneRows) {
    return kNoScene;
  }
  const std::size_t index = first + row;
  return index < scenes.size() ? index : kNoScene;
}

namespace {

auto DrawEquipList(SDL_Renderer* renderer, TextRenderer* text, float x,
                   float start_y, float width, std::string_view title,
                   const std::vector<std::string>& rows,
                   const std::vector<bool>& equipped, std::size_t scroll,
                   std::size_t selected, bool active) -> float {
  auto cursor_y = start_y;
  text->Draw(std::string(title), x, cursor_y, active ? kAuthorText : kHintText,
             width);
  cursor_y += text->LineHeight() + 4.0F;
  const std::size_t first = std::min(scroll, rows.size());
  const std::size_t last = std::min(first + kEquipmentVisibleRows, rows.size());
  const float line = text->LineHeight() + 2.0F;
  for (std::size_t i = first; i < last; ++i) {
    const bool is_selected = active && i == selected;
    if (is_selected) {
      // Подсветка строки под курсором: полупрозрачная плашка на всю ширину.
      constexpr SDL_Color selected_row{
          .r = 0x2a, .g = 0x36, .b = 0x4c, .a = 0xc0};
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SetDrawColor(renderer, selected_row);
      const SDL_FRect bar{x - 4.0F, cursor_y - 1.0F, width + 8.0F,
                          text->LineHeight() + 2.0F};
      SDL_RenderFillRect(renderer, &bar);
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
    std::string label = i < equipped.size() && equipped[i]
                            ? std::string(strings::kSheetEquipped) + " "
                            : "  ";
    label += rows[i];
    text->Draw(label, x, cursor_y, is_selected ? kInputText : kLogText, width);
    cursor_y += line;
  }
  return cursor_y;
}

auto DrawModalField(SDL_Renderer* renderer, TextRenderer* text,
                    const SDL_FRect& rect, const std::string& label,
                    const std::string& value, bool active) -> void {
  const SDL_Color border =
      active ? SDL_Color{.r = 0x6c, .g = 0xa8, .b = 0xff, .a = SDL_ALPHA_OPAQUE}
             : kPanelBorder;
  text->Draw(label, rect.x, rect.y - 20.0F, active ? border : kHintText,
             rect.w);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &rect);
  SetDrawColor(renderer, border);
  SDL_RenderRect(renderer, &rect);
  const float text_y = rect.y + ((rect.h - text->LineHeight()) / 2.0F);
  text->Draw(value, rect.x + 10.0F, text_y, kLogText, rect.w - 20.0F);
}

}  // namespace

auto DrawSheetPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token& token, SheetField active,
                    const SheetText& fields, bool read_only,
                    const SheetEquipView& equipment) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 640.0F;
  constexpr float height = 640.0F;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 40.0F;
  const auto content_width = width - 80.0F;
  auto cursor_y = y + 18.0F;
  const SheetPage page = SheetPageOf(active);
  const bool ability_page = page == SheetPage::kAbilities;
  const bool equipment_page = page == SheetPage::kEquipment;
  std::string_view page_title = strings::kSheetMainTitle;
  if (ability_page) {
    page_title = strings::kSheetAbilityTitle;
  } else if (equipment_page) {
    page_title = strings::kSheetEquipmentTitle;
  }
  text->Draw(std::string(strings::kSheetTitle) + ": " + token.name + " — " +
                 std::string(page_title),
             left, cursor_y, kAuthorText, content_width);
  cursor_y += text->LineHeight() + 6.0F;
  text->Draw(std::string(KindLabel(token.kind)) + "  HP " +
                 std::to_string(token.hp) + "/" + std::to_string(token.max_hp) +
                 "  Иниц. " + std::to_string(token.initiative) + "  " +
                 std::string(strings::kSheetLevel) + " " +
                 std::to_string(LevelForXp(token.xp)) + "  " +
                 std::string(strings::kSheetXp) + " " +
                 std::to_string(token.xp),
             left, cursor_y, kHintText, content_width);

  // Сетка из трёх колонок шагом 44 при высоте поля 24: метка поля рисуется
  // на 20 px выше рамки и как раз укладывается в промежуток.
  constexpr float row_step = 44.0F;
  constexpr float field_height = 24.0F;
  constexpr float column_width = 174.0F;
  constexpr float column_step = 193.0F;
  const auto grid_row = [&](int row) -> float {
    return y + 96.0F + row_step * static_cast<float>(row);
  };
  const auto wide_row = [&](int row) -> float {
    return y + 364.0F + 40.0F * static_cast<float>(row);
  };
  const auto column = [&](int index) -> float {
    return left + column_step * static_cast<float>(index);
  };

  const bool editing = !read_only;
  // Поле горит только если его действительно можно править: в режиме
  // характеристик «Телосложение» и «Проверки» выводятся из значений.
  const auto highlighted = [&](SheetField field) -> bool {
    return editing && active == field && !SheetFieldLocked(fields, field);
  };

  // Справка «мастерство / HP за уровень»: отдельная строка заголовка
  // перекрывала бы метки полей, поэтому она живёт в свободных ячейках
  // пятой строки сетки. Монстры опыт не получают, им блок не нужен, а на
  // странице снаряжения эти ячейки занимает строка КД и веса.
  if (page == SheetPage::kMain && token.kind == TokenKind::kPlayer) {
    text->Draw(std::string(strings::kSheetProficiency) + " +" +
                   std::to_string(ProficiencyBonus(LevelForXp(token.xp))),
               column(1), grid_row(5) + 2.0F, kHintText, column_width);
    text->Draw(std::string(strings::kSheetPerLevel) + " +" +
                   std::to_string(HitPointsPerLevel(
                       token.hit_die, EffectiveConModifier(token))),
               column(2), grid_row(5) + 2.0F, kHintText, column_width);
  }

  // Основная страница: сетка полей. Страницы характеристик и снаряжения
  // рисуют свой блок и завершают функцию, поэтому проверка точная.
  if (page == SheetPage::kMain) {
    const SDL_FRect ac_field{left, grid_row(0), column_width, field_height};
    const SDL_FRect speed_field{left + column_step, grid_row(0), column_width,
                                field_height};
    const SDL_FRect initiative_field{left + 2.0F * column_step, grid_row(0),
                                     column_width, field_height};
    const SDL_FRect swim_field{left, grid_row(1), column_width, field_height};
    const SDL_FRect climb_field{left + column_step, grid_row(1), column_width,
                                field_height};
    const SDL_FRect attack_field{left + 2.0F * column_step, grid_row(1),
                                 column_width, field_height};
    const SDL_FRect save_field{left, grid_row(2), column_width, field_height};
    const SDL_FRect temp_hp_field{left + column_step, grid_row(2), column_width,
                                  field_height};
    const SDL_FRect hit_die_field{left + 2.0F * column_step, grid_row(2),
                                  column_width, field_height};
    const SDL_FRect con_field{left, grid_row(3), column_width, field_height};
    const SDL_FRect range_field{left + column_step, grid_row(3), column_width,
                                field_height};
    const SDL_FRect darkvision_field{left + 2.0F * column_step, grid_row(3),
                                     column_width, field_height};
    const SDL_FRect max_hp_field{left, grid_row(4), column_width, field_height};
    const SDL_FRect auto_hp_field{left + column_step, grid_row(4), column_width,
                                  field_height};
    const SDL_FRect hit_dice_count_field{left + 2.0F * column_step, grid_row(4),
                                         column_width, field_height};
    const SDL_FRect skill_field{left, grid_row(5), column_width, field_height};
    // Широкие строки идут шагом 40 и заканчиваются выше подсказок.
    const SDL_FRect damage_field{left, wide_row(0), content_width,
                                 field_height};
    const SDL_FRect resist_field{left, wide_row(1), content_width,
                                 field_height};
    const SDL_FRect vulnerable_field{left, wide_row(2), content_width,
                                     field_height};
    const SDL_FRect immune_field{left, wide_row(3), content_width,
                                 field_height};
    const SDL_FRect notes_field{left, wide_row(4), content_width, field_height};
    const SDL_FRect proficiencies_field{left, wide_row(5), content_width,
                                        field_height};

    DrawModalField(renderer, text, ac_field, std::string(strings::kSheetAc),
                   fields.ac, highlighted(SheetField::kAc));
    DrawModalField(renderer, text, speed_field,
                   std::string(strings::kSheetSpeed), fields.speed,
                   highlighted(SheetField::kSpeed));
    DrawModalField(renderer, text, initiative_field,
                   std::string(strings::kSheetInitiative), fields.initiative,
                   highlighted(SheetField::kInitiative));
    DrawModalField(renderer, text, swim_field, std::string(strings::kSheetSwim),
                   fields.swim, highlighted(SheetField::kSwim));
    DrawModalField(renderer, text, climb_field,
                   std::string(strings::kSheetClimb), fields.climb,
                   highlighted(SheetField::kClimb));
    DrawModalField(renderer, text, attack_field,
                   std::string(strings::kSheetAttack), fields.attack,
                   highlighted(SheetField::kAttack));
    DrawModalField(renderer, text, save_field, std::string(strings::kSheetSave),
                   fields.save, highlighted(SheetField::kSave));
    DrawModalField(renderer, text, temp_hp_field,
                   std::string(strings::kSheetTempHp), fields.temp_hp,
                   highlighted(SheetField::kTempHp));
    DrawModalField(renderer, text, hit_die_field,
                   std::string(strings::kSheetHitDie), fields.hit_die,
                   highlighted(SheetField::kHitDie));
    DrawModalField(renderer, text, con_field,
                   std::string(SheetFieldLocked(fields, SheetField::kCon)
                                   ? strings::kSheetConDerived
                                   : strings::kSheetCon),
                   fields.con, highlighted(SheetField::kCon));
    DrawModalField(renderer, text, range_field,
                   std::string(strings::kSheetRange), fields.range,
                   highlighted(SheetField::kRange));
    DrawModalField(renderer, text, darkvision_field,
                   std::string(strings::kSheetDarkvision), fields.darkvision,
                   highlighted(SheetField::kDarkvision));
    DrawModalField(renderer, text, max_hp_field,
                   std::string(strings::kSheetMaxHp), fields.max_hp,
                   highlighted(SheetField::kMaxHp));
    DrawModalField(renderer, text, auto_hp_field,
                   std::string(strings::kSheetAutoHp), fields.auto_hp,
                   highlighted(SheetField::kAutoHp));
    DrawModalField(renderer, text, hit_dice_count_field,
                   std::string(strings::kSheetHitDiceCount),
                   fields.hit_dice_count,
                   highlighted(SheetField::kHitDiceCount));
    DrawModalField(renderer, text, damage_field,
                   std::string(strings::kSheetDamage), fields.damage,
                   highlighted(SheetField::kDamage));
    DrawModalField(renderer, text, resist_field,
                   std::string(strings::kSheetResist), fields.resist,
                   highlighted(SheetField::kResist));
    DrawModalField(renderer, text, vulnerable_field,
                   std::string(strings::kSheetVulnerable), fields.vulnerable,
                   highlighted(SheetField::kVulnerable));
    DrawModalField(renderer, text, immune_field,
                   std::string(strings::kSheetImmune), fields.immune,
                   highlighted(SheetField::kImmune));
    DrawModalField(renderer, text, notes_field,
                   std::string(strings::kSheetNotes), fields.notes,
                   highlighted(SheetField::kNotes));
    DrawModalField(renderer, text, skill_field,
                   std::string(SheetFieldLocked(fields, SheetField::kSkill)
                                   ? strings::kSheetSkillDerived
                                   : strings::kSheetSkill),
                   fields.skill, highlighted(SheetField::kSkill));
    DrawModalField(renderer, text, proficiencies_field,
                   std::string(strings::kSheetProficiencies),
                   fields.proficiencies,
                   highlighted(SheetField::kProficiencies));

    if (read_only) {
      text->Draw(std::string(strings::kSheetViewHint), left, y + height - 30.0F,
                 kHintText, content_width);
    } else {
      // Отдельная строка: 0 в «Дальности» — ближний бой на 1 клетку.
      text->Draw(std::string(strings::kSheetRangeHint), left,
                 y + height - 48.0F, kHintText, content_width);
      text->Draw(std::string(strings::kSheetHint), left, y + height - 28.0F,
                 kHintText, content_width);
    }
    return;
  }

  // Страница «Заклинания» (10.3): текст ячеек, список известных и ввод id для
  // добавления в книгу. Сотворение и уровень ячейки — панель Z и /cast.
  if (page == SheetPage::kSpells) {
    text->Draw(std::string(strings::kSpellbookTitle) + " — " + token.name, left,
               cursor_y, kAuthorText, content_width);
    cursor_y += text->LineHeight() + 10.0F;
    const SDL_FRect slots_field{left, cursor_y, content_width, field_height};
    DrawModalField(
        renderer, text, slots_field, std::string(strings::kSpellSlotsLabel),
        fields.spell_slots_raw, highlighted(SheetField::kSpellSlots));
    cursor_y += field_height + row_step;
    text->Draw("1:4 2:3 — максимумы ячеек по уровню", left, cursor_y, kHintText,
               content_width);
    cursor_y += text->LineHeight() + 10.0F;
    text->Draw(std::string(strings::kSpellListLabel) + ":", left, cursor_y,
               kHintText, content_width);
    cursor_y += text->LineHeight() + 4.0F;
    int shown = 0;
    for (const SpellProfile& known : token.spells) {
      if (shown >= 12) {
        break;
      }
      const std::string line =
          std::to_string(shown + 1) + ". " + known.name +
          (known.cantrip
               ? " (заговор)"
               : " (ячейка " + std::to_string(static_cast<int>(known.level)) +
                     ")");
      text->Draw(line, left, cursor_y, kLogText, content_width);
      cursor_y += text->LineHeight() + 2.0F;
      ++shown;
    }
    if (token.spells.empty()) {
      text->Draw("Известных заклинаний нет — добавьте по id ниже или /cast",
                 left, cursor_y, kHintText, content_width);
      cursor_y += text->LineHeight() + 2.0F;
    }
    cursor_y += 6.0F;
    const SDL_FRect list_field{left, cursor_y, content_width, field_height};
    DrawModalField(renderer, text, list_field,
                   std::string(strings::kSpellListLabel) + " id",
                   fields.spell_list_raw, highlighted(SheetField::kSpellList));
    cursor_y += field_height + 10.0F;
    if (read_only) {
      text->Draw(std::string(strings::kSheetViewHint), left, y + height - 30.0F,
                 kHintText, content_width);
    } else {
      text->Draw("Enter — добавить заклинание по id в книгу токена", left,
                 y + height - 48.0F, kHintText, content_width);
      text->Draw(std::string(strings::kSheetHint), left, y + height - 28.0F,
                 kHintText, content_width);
    }
    return;
  }

  // Страница «Снаряжение»: каталог оружия слева, доспехи и щит справа, ниже —
  // текущий КД с источником и груз. Строки выбираются стрелками.
  if (equipment_page) {
    static const std::vector<WeaponTemplate> no_weapons;
    static const std::vector<ArmorTemplate> no_armors;
    const std::vector<WeaponTemplate>& weapons =
        equipment.weapons != nullptr ? *equipment.weapons : no_weapons;
    const std::vector<ArmorTemplate>& armors =
        equipment.armors != nullptr ? *equipment.armors : no_armors;
    std::vector<std::string> weapon_rows;
    std::vector<bool> weapon_equipped;
    weapon_rows.reserve(weapons.size());
    weapon_equipped.reserve(weapons.size());
    for (const WeaponTemplate& weapon : weapons) {
      // В строке только имя и кости: свойства длиннее колонки, их показывает
      // строка выбранного предмета под списками.
      std::string row = weapon.profile.name + " " + weapon.profile.damage;
      weapon_rows.push_back(std::move(row));
      weapon_equipped.push_back(HasWeaponEquipped(token, weapon));
    }
    std::vector<std::string> armor_rows;
    std::vector<bool> armor_equipped;
    armor_rows.reserve(armors.size());
    armor_equipped.reserve(armors.size());
    for (const ArmorTemplate& armor : armors) {
      std::string row = armor.profile.name;
      if (armor.profile.shield) {
        row += " +2 " + std::string(strings::kSheetAc);
      } else {
        row += " " + std::string(strings::kSheetAc) + " " +
               std::to_string(armor.profile.ac_base);
      }
      armor_rows.push_back(std::move(row));
      armor_equipped.push_back(HasArmorEquipped(token, armor));
    }

    const float lists_top = grid_row(0) - 18.0F;
    const float list_width = width / 2.0F - 50.0F;
    const float left_end = DrawEquipList(
        renderer, text, left, lists_top, list_width, strings::kSheetWeapons,
        weapon_rows, weapon_equipped, equipment.weapon_scroll,
        equipment.weapon_row, active == SheetField::kEquipWeapon);
    const float right_end =
        DrawEquipList(renderer, text, left + list_width + 20.0F, lists_top,
                      list_width, strings::kSheetArmors, armor_rows,
                      armor_equipped, equipment.armor_scroll,
                      equipment.armor_row, active == SheetField::kEquipArmor);
    auto info_y = std::max(left_end, right_end) + 8.0F;
    const auto format_modifier = [](int value) -> std::string {
      return value > 0 ? "+" + std::to_string(value) : std::to_string(value);
    };
    std::string armor_line = std::string(strings::kSheetAc) + " " +
                             std::to_string(EffectiveArmorClass(token)) + " (" +
                             std::string(ArmorClassSource(token)) + ")   " +
                             std::string(strings::kSheetWeight) + " " +
                             std::to_string(CarriedWeightPounds(token)) + "/" +
                             std::to_string(CarryCapacityPounds(token)) + " " +
                             std::string(strings::kSheetPounds);
    if (IsEncumbered(token)) {
      armor_line += "   " + std::string(strings::kSheetEncumbered);
    }
    text->Draw(armor_line, left, info_y, kHintText, content_width);
    info_y += text->LineHeight() + 2.0F;
    std::string attack_line;
    if (const AttackProfile* weapon = ActiveAttackProfile(token);
        weapon != nullptr) {
      attack_line = std::string(strings::kSheetWeapons) + ": " + weapon->name +
                    " " + ActiveDamageText(token, *weapon);
      if (weapon->ability == WeaponAbility::kFinesse) {
        attack_line += " (Сила/Ловкость)";
      }
      attack_line += "   атака " + format_modifier(AttackBonusFor(token));
      if (token.attacks.size() > 1) {
        attack_line += "   " + std::to_string(token.attack_index + 1) + "/" +
                       std::to_string(token.attacks.size());
      }
    } else {
      attack_line = std::string(strings::kSheetWeapons) + ": нет";
    }
    if (token.ammo > 0) {
      attack_line += "   " + std::string(strings::kSheetAmmoShort) + " " +
                     std::to_string(token.ammo);
    }
    text->Draw(attack_line, left, info_y, kHintText, content_width);
    info_y += text->LineHeight() + 2.0F;
    // Свойства выбранного предмета: в колонку списка они не помещаются.
    std::string detail;
    if (active == SheetField::kEquipWeapon &&
        equipment.weapon_row < weapons.size()) {
      const AttackProfile& weapon = weapons[equipment.weapon_row].profile;
      detail = weapon.name + ": " + weapon.damage + " " +
               std::string(DamageTypeName(weapon.damage_type));
      const std::string properties = FormatWeaponProperties(weapon.properties);
      if (!properties.empty()) {
        detail += ", " + properties;
      }
      if (weapon.normal_range_cells > 0) {
        detail += ", " + std::to_string(weapon.normal_range_cells * 5) + "/" +
                  std::to_string(weapon.long_range_cells * 5) + " " +
                  std::string(strings::kSheetFeet);
      }
      detail += ", " + FormatPounds(weapon.weight_lb);
    } else if (active == SheetField::kEquipArmor &&
               equipment.armor_row < armors.size()) {
      const ArmorProfile& armor = armors[equipment.armor_row].profile;
      detail = armor.name + ": ";
      if (armor.shield) {
        detail += "+2 " + std::string(strings::kSheetAc);
      } else {
        detail += std::string(strings::kSheetAc) + " " +
                  std::to_string(armor.ac_base);
        if (armor.dex_cap == 0) {
          detail += ", " + std::string(strings::kSheetNoDex);
        } else if (armor.dex_cap > 0) {
          detail += ", " + std::string(strings::kSheetDexCap) + " " +
                    std::to_string(armor.dex_cap);
        }
      }
      if (armor.strength_req > 0) {
        detail += ", " + std::string(strings::kSheetStrengthShort) + " " +
                  std::to_string(armor.strength_req);
      }
      if (armor.stealth_disadvantage) {
        detail += ", " + std::string(strings::kSheetStealthShort);
      }
      detail += ", " + FormatPounds(armor.weight_lb);
    }
    if (!detail.empty()) {
      text->Draw(detail, left, info_y, kHintText, content_width);
    }
    text->Draw(std::string(read_only ? strings::kSheetEquipViewHint
                                     : strings::kSheetEquipHint),
               left, y + height - 28.0F, kHintText, content_width);
    return;
  }
  // спасбросками. Под ними — производные значения по текущим полям, чтобы
  // DM видел результат ещё до сохранения.
  Token preview = token;
  const auto score_or = [](const std::string& value, int fallback) -> int {
    int parsed = 0;
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
        !IsValidAbilityScore(parsed)) {
      return fallback;
    }
    return parsed;
  };
  preview.abilities = AbilityScores{
      .strength = score_or(fields.strength, token.abilities.strength),
      .dexterity = score_or(fields.dexterity, token.abilities.dexterity),
      .constitution =
          score_or(fields.constitution, token.abilities.constitution),
      .intelligence =
          score_or(fields.intelligence, token.abilities.intelligence),
      .wisdom = score_or(fields.wisdom, token.abilities.wisdom),
      .charisma = score_or(fields.charisma, token.abilities.charisma),
  };
  preview.ability_mode =
      fields.ability_mode == "да" || fields.ability_mode == "1";

  const auto format_modifier = [](int value) -> std::string {
    return value > 0 ? "+" + std::to_string(value) : std::to_string(value);
  };
  // Первая тройка — верхняя строка, вторая — нижняя.
  const auto draw_ability_at = [&](SheetField field, Ability ability,
                                   const std::string& value, int col,
                                   int row) -> void {
    const int modifier =
        AbilityModifier(AbilityScore(preview.abilities, ability));
    DrawModalField(
        renderer, text,
        SDL_FRect{column(col), grid_row(row), column_width, field_height},
        std::string(AbilityName(ability)) + " (мод " +
            format_modifier(modifier) + ")",
        value, highlighted(field));
  };
  draw_ability_at(SheetField::kStrength, Ability::kStrength, fields.strength, 0,
                  0);
  draw_ability_at(SheetField::kDexterity, Ability::kDexterity, fields.dexterity,
                  1, 0);
  draw_ability_at(SheetField::kConstitution, Ability::kConstitution,
                  fields.constitution, 2, 0);
  draw_ability_at(SheetField::kIntelligence, Ability::kIntelligence,
                  fields.intelligence, 0, 1);
  draw_ability_at(SheetField::kWisdom, Ability::kWisdom, fields.wisdom, 1, 1);
  draw_ability_at(SheetField::kCharisma, Ability::kCharisma, fields.charisma, 2,
                  1);
  DrawModalField(renderer, text,
                 SDL_FRect{left, grid_row(2), column_width, field_height},
                 std::string(strings::kSheetAbilityMode), fields.ability_mode,
                 highlighted(SheetField::kAbilityMode));
  DrawModalField(
      renderer, text, SDL_FRect{left, grid_row(3), content_width, field_height},
      std::string(strings::kSheetSaveProficiencies), fields.save_proficiencies,
      highlighted(SheetField::kSaveProficiencies));

  auto info_y = y + 356.0F;
  std::string modifiers = std::string(strings::kSheetModifiers) + ":";
  for (const Ability ability :
       {Ability::kStrength, Ability::kDexterity, Ability::kConstitution,
        Ability::kIntelligence, Ability::kWisdom, Ability::kCharisma}) {
    modifiers += " " + std::string(AbilityShortName(ability)) + " " +
                 format_modifier(
                     AbilityModifier(AbilityScore(preview.abilities, ability)));
  }
  text->Draw(modifiers, left, info_y, kLogText, content_width);
  info_y += text->LineHeight() + 4.0F;
  text->Draw(std::string(strings::kSheetSpellDc) + " " +
                 std::to_string(SpellSaveDc(preview)) + "   " +
                 std::string(strings::kSheetPassive) + " " +
                 std::to_string(PassiveSkillScore(preview, Skill::kPerception)),
             left, info_y, kHintText, content_width);
  info_y += text->LineHeight() + 2.0F;
  text->Draw(std::string(strings::kSheetCarry) + " " +
                 std::to_string(CarryCapacityPounds(preview)) + " " +
                 std::string(strings::kSheetPounds) + "   " +
                 std::string(strings::kSheetJump) + " " +
                 std::to_string(JumpDistanceFeet(preview, true)) + " " +
                 std::string(strings::kSheetFeet),
             left, info_y, kHintText, content_width);

  if (read_only) {
    text->Draw(std::string(strings::kSheetViewHint), left, y + height - 30.0F,
               kHintText, content_width);
  } else {
    text->Draw(std::string(strings::kSheetHint), left, y + height - 28.0F,
               kHintText, content_width);
  }
}

auto DrawBestiaryPanel(SDL_Renderer* renderer, TextRenderer* text,
                       const std::vector<MonsterTemplate>& bestiary,
                       const std::string& warning, std::size_t first_row)
    -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 560.0F;
  constexpr float content_padding = 30.0F;
  constexpr float base_height = 300.0F;
  const float content_width = width - 2.0F * content_padding;
  const std::size_t total = bestiary.size();
  const bool scrollable = total > kBestiaryVisibleRows;
  // Окно прижимается к концу списка, даже если first_row пришёл из прошлого
  // списка подлиннее: панель никогда не показывает пустоту.
  const std::size_t visible = scrollable ? kBestiaryVisibleRows : total;
  const std::size_t first =
      scrollable ? std::min(first_row, total - kBestiaryVisibleRows) : 0;
  const std::string warning_line =
      warning.empty() ? std::string{}
                      : std::string(strings::kBestiaryContentPrefix) + warning;
  const float warning_height =
      warning_line.empty()
          ? 0.0F
          : text->Measure(warning_line, content_width).height + 8.0F;
  const float hint_step = text->LineHeight() + 2.0F;
  const float height =
      base_height + warning_height + (scrollable ? hint_step : 0.0F);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  std::string title(strings::kBestiaryTitle);
  if (scrollable) {
    title += " (" + std::to_string(first + 1) + "–" +
             std::to_string(first + visible) + " из " + std::to_string(total) +
             ")";
  }
  const auto left = x + content_padding;
  auto cursor_y = y + 18.0F;
  text->Draw(title, left, cursor_y, kAuthorText, content_width);
  cursor_y += text->LineHeight() + 10.0F;
  if (!warning_line.empty()) {
    cursor_y = text->DrawWrapped(warning_line, left, cursor_y, kErrorText,
                                 content_width) +
               8.0F;
  }
  for (std::size_t i = first; i < first + visible; ++i) {
    const MonsterTemplate& monster = bestiary[i];
    const std::string line =
        std::to_string(i - first + 1) + ". " + monster.name + "   КД " +
        std::to_string(monster.ac) + "   HP " +
        std::to_string(MonsterMaxHp(monster.hit_dice_count, monster.hit_die,
                                    monster.con_modifier));
    text->Draw(line, left, cursor_y, kLogText, content_width);
    cursor_y += text->LineHeight() + 2.0F;
  }
  const float hint_y = y + height - 30.0F;
  if (scrollable) {
    text->Draw(std::string(strings::kBestiaryScrollHint), left,
               hint_y - hint_step, kHintText, content_width);
  }
  text->Draw(std::string(strings::kBestiaryHint), left, hint_y, kHintText,
             content_width);
}

// Модальная книга заклинаний выбранного токена (10.3). Показывает известные
// заклинания по строкам, уровень ячейки для сотворения и подсказку клавиш.
auto DrawSpellbookPanel(SDL_Renderer* renderer, TextRenderer* text,
                        const std::vector<SpellProfile>& spells, int slot_level,
                        std::size_t selected, std::size_t first_row) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 560.0F;
  constexpr float content_padding = 30.0F;
  constexpr float base_height = 320.0F;
  const float content_width = width - 2.0F * content_padding;
  const std::size_t total = spells.size();
  const bool scrollable = total > kSpellbookVisibleRows;
  const std::size_t visible = scrollable ? kSpellbookVisibleRows : total;
  const std::size_t first =
      scrollable ? std::min(first_row, total - kSpellbookVisibleRows) : 0;
  const float hint_step = text->LineHeight() + 2.0F;
  const float height = base_height + (scrollable ? hint_step : 0.0F);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  std::string title(strings::kSpellbookTitle);
  if (scrollable) {
    title += " (" + std::to_string(first + 1) + "–" +
             std::to_string(first + visible) + " из " + std::to_string(total) +
             ")";
  }
  const auto left = x + content_padding;
  auto cursor_y = y + 18.0F;
  text->Draw(title, left, cursor_y, kAuthorText, content_width);
  cursor_y += text->LineHeight() + 6.0F;
  const std::string slot_line =
      std::string(strings::kSpellSlotsLabel) + ": " +
      (slot_level == 0 ? "заговор" : "ячейка " + std::to_string(slot_level));
  text->Draw(slot_line, left, cursor_y, kLogText, content_width);
  cursor_y += text->LineHeight() + 8.0F;
  if (total == 0) {
    text->Draw(std::string(strings::kSpellNotFound), left, cursor_y, kLogText,
               content_width);
    cursor_y += text->LineHeight() + 4.0F;
  }
  for (std::size_t i = first; i < first + visible; ++i) {
    const SpellProfile& spell = spells[i];
    const std::string mark = i == selected ? "» " : "  ";
    const std::string level =
        spell.cantrip
            ? "заговор"
            : "ячейка " + std::to_string(static_cast<int>(spell.level));
    std::string line = mark + std::to_string(i - first + 1) + ". " + spell.name;
    line += " (";
    line += level;
    line += ")";
    text->Draw(line, left, cursor_y, kLogText, content_width);
    cursor_y += text->LineHeight() + 2.0F;
  }
  const float hint_y = y + height - 30.0F;
  if (scrollable) {
    text->Draw(std::string(strings::kBestiaryScrollHint), left,
               hint_y - hint_step, kHintText, content_width);
  }
  text->Draw(std::string(strings::kSpellCastHint), left, hint_y, kHintText,
             content_width);
}

auto DrawConditionsPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const Token& token, const std::vector<Token>& tokens,
                         const std::vector<Condition>& conditions,
                         bool read_only, std::size_t selected, bool edit_dc,
                         const std::string& dc_buffer, bool edit_custom,
                         const std::string& custom_buffer) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  // Ширина считается по правой колонке: строка вида
  // «• испуган — 1 минута, источник: Гоблин» должна влезать целиком.
  constexpr float width = 720.0F;
  constexpr float height = 480.0F;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 26.0F;
  const auto content_width = width - 52.0F;
  auto cursor_y = y + 16.0F;
  text->Draw(std::string(strings::kConditions) + ": " + token.name, left,
             cursor_y, kAuthorText, content_width);
  cursor_y += text->LineHeight() + 4.0F;
  const int exhaustion = ExhaustionLevel(token);
  std::string summary = "Истощение: " + std::to_string(exhaustion) + "/" +
                        std::to_string(kMaxExhaustionLevel);
  if (exhaustion > 0) {
    summary += " (−" + std::to_string(ExhaustionPenalty(token)) + " к d20, −" +
               std::to_string(ExhaustionSpeedPenaltyCells(token)) +
               " кл. скорости)";
  }
  if (IsSpeedZeroed(token)) {
    summary += "  Скорость 0";
  }
  text->Draw(summary, left, cursor_y, kHintText, content_width);

  const auto& standard = DefaultConditions();
  // Окно списка: восемь строк вокруг выбранной.
  constexpr std::size_t visible_rows = 8;
  std::size_t first = 0;
  if (selected >= visible_rows) {
    first = selected - visible_rows + 1;
  }
  if (standard.size() > visible_rows &&
      first + visible_rows > standard.size()) {
    first = standard.size() - visible_rows;
  }
  const float list_top = y + 70.0F;
  // Левая колонка держит строку целиком: «> 11. [x] сбит с ног (до снятия,
  // КС 13 Тел)» — самое длинное состояние с КС.
  const float left_width = 300.0F;
  auto row_y = list_top;
  for (std::size_t i = first; i < standard.size() && i < first + visible_rows;
       ++i) {
    const auto found = std::ranges::find_if(
        conditions, [&standard, i](const Condition& item) -> bool {
          return item.name == standard[i];
        });
    const bool active = found != conditions.end();
    std::string line;
    if (!read_only) {
      line = (i == selected ? "> " : "  ") + std::to_string(i + 1) + ". ";
    }
    line += (active ? "[x] " : "[ ] ") + standard[i];
    if (standard[i] == kExhaustion) {
      line += " (" + std::to_string(exhaustion) + "/" +
              std::to_string(kMaxExhaustionLevel) + ")";
    } else if (active) {
      line += " (" + FormatConditionDuration(found->seconds);
      if (found->save_dc > 0) {
        line += ", КС " + std::to_string(found->save_dc) + " " +
                std::string(AbilityShortName(found->save_ability));
      }
      line += ")";
    }
    text->Draw(line, left, row_y, active ? kAuthorText : kLogText, left_width);
    row_y += text->LineHeight() + 2.0F;
  }
  // Правая колонка: всё, что сейчас на токене, включая свои состояния.
  const float right_x = left + left_width + 16.0F;
  const float right_width = width - (right_x - x) - 20.0F;
  text->Draw("Сейчас на токене:", right_x, list_top, kHintText, right_width);
  auto active_y = list_top + text->LineHeight() + 2.0F;
  std::size_t shown = 0;
  bool exhaustion_shown = false;
  for (const Condition& condition : conditions) {
    if (condition.name == kExhaustion) {
      if (exhaustion_shown) {
        continue;
      }
      exhaustion_shown = true;
    }
    if (shown >= visible_rows) {
      text->Draw("…", right_x, active_y, kHintText, right_width);
      break;
    }
    std::string line = "• " + condition.name;
    if (condition.name != kExhaustion) {
      line += " — " + FormatConditionDuration(condition.seconds);
      if (condition.save_dc > 0) {
        line += ", КС " + std::to_string(condition.save_dc) + " " +
                std::string(AbilityShortName(condition.save_ability));
      }
      if (condition.source_id != 0) {
        const auto source = std::ranges::find_if(
            tokens, [&condition](const Token& other) -> bool {
              return other.id == condition.source_id;
            });
        if (source != tokens.end()) {
          line += ", источник: " + source->name;
        }
      }
    } else {
      line += " — уровень " + std::to_string(ExhaustionLevel(token));
    }
    text->Draw(line, right_x, active_y, kLogText, right_width);
    active_y += text->LineHeight() + 2.0F;
    ++shown;
  }
  if (conditions.empty()) {
    text->Draw("нет состояний", right_x, active_y, kHintText, right_width);
  }

  if (read_only) {
    text->Draw(std::string(strings::kConditionsViewHint), left,
               y + height - 30.0F, kHintText, content_width);
    return;
  }
  if (edit_dc) {
    text->Draw(std::string(strings::kConditionDcPrompt) + dc_buffer + "_", left,
               y + height - 98.0F, kAuthorText, content_width);
  } else if (edit_custom) {
    text->Draw(
        std::string(strings::kConditionCustomPrompt) + custom_buffer + "_",
        left, y + height - 98.0F, kAuthorText, content_width);
  }
  text->Draw(std::string(strings::kConditionsPanelHint), left,
             y + height - 70.0F, kHintText, content_width);
  text->Draw(std::string(strings::kConditionsPanelHint2), left,
             y + height - 46.0F, kHintText, content_width);
  text->Draw(std::string(strings::kConditionsPanelHint3), left,
             y + height - 22.0F, kHintText, content_width);
}

auto DrawActionsPanel(SDL_Renderer* renderer, TextRenderer* text,
                      const Token& token, bool own_turn) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 560.0F;
  constexpr float height = 390.0F;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 30.0F;
  const auto content_width = width - 60.0F;
  auto cursor_y = y + 18.0F;
  text->Draw(std::string(strings::kActionsTitle) + ": " + token.name, left,
             cursor_y, kAuthorText, content_width);
  cursor_y += text->LineHeight() + 8.0F;

  std::string_view status = strings::kActionAvailable;
  if (token.action_used) {
    status = strings::kActionSpent;
  } else if (!own_turn) {
    status = strings::kActionNotTurn;
  }
  text->Draw(std::string(status), left, cursor_y,
             token.action_used || !own_turn ? kHintText : kLogText,
             content_width);
  cursor_y += text->LineHeight() + 4.0F;

  const auto counter = [](bool used) -> std::string_view {
    return used ? strings::kCounterSpent : strings::kCounterAvailable;
  };
  const std::string counters = std::string(strings::kActionBonus) + ": " +
                               std::string(counter(token.bonus_action_used)) +
                               "   " + std::string(strings::kActionReaction) +
                               ": " + std::string(counter(token.reaction_used));
  text->Draw(counters, left, cursor_y, kLogText, content_width);
  cursor_y += text->LineHeight() + 4.0F;

  if (token.movement_bonus > 0) {
    text->Draw(std::string(strings::kActionDashBonus) +
                   FormatMeters(token.movement_bonus),
               left, cursor_y, kLogText, content_width);
    cursor_y += text->LineHeight() + 4.0F;
  }
  cursor_y += 4.0F;

  for (std::size_t i = 0; i < strings::kActionNames.size(); ++i) {
    const std::string line = std::to_string(i + 1) + ". " +
                             std::string(strings::kActionNames[i]) + " — " +
                             std::string(strings::kActionNotes[i]);
    text->Draw(line, left, cursor_y, kLogText, content_width);
    cursor_y += text->LineHeight() + 2.0F;
  }
  text->Draw(std::string(strings::kActionsHint), left, y + height - 30.0F,
             kHintText, content_width);
}

auto DrawCombatPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Token>& tokens,
                     const Encounter& encounter, std::size_t selected) -> void {
  if (renderer == nullptr || text == nullptr || tokens.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = kCombatPanelWidth;
  constexpr float height = kCombatPanelHeight;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 30.0F;
  const auto content_width = width - 60.0F;
  auto cursor_y = y + 18.0F;
  text->Draw(std::string(strings::kCombatTitle), left, cursor_y, kAuthorText,
             content_width);
  cursor_y += text->LineHeight() + 6.0F;
  const std::string count = std::string(strings::kCombatRoundPrefix) +
                            std::to_string(encounter.round) +
                            std::string(strings::kCombatJoined) +
                            std::to_string(encounter.order.size()) + "/" +
                            std::to_string(tokens.size());
  text->Draw(count, left, cursor_y, kHintText, content_width);
  cursor_y += text->LineHeight() + 10.0F;

  // Окно прокрутки держит выбранный токен в середине списка.
  std::size_t first = 0;
  if (tokens.size() > kVisibleCombatRows) {
    first = selected > kVisibleCombatRows / 2
                ? selected - (kVisibleCombatRows / 2)
                : 0;
    first = std::min(first, tokens.size() - kVisibleCombatRows);
  }
  const float line_step = text->LineHeight() + 4.0F;
  for (std::size_t row = 0; row < kVisibleCombatRows; ++row) {
    const std::size_t index = first + row;
    if (index >= tokens.size()) {
      break;
    }
    const Token& token = tokens[index];
    const bool joined =
        std::ranges::find(encounter.order, token.id) != encounter.order.end();
    const bool is_selected = index == selected;
    const std::string line =
        (joined ? "[+] " : "[ ] ") + token.name + "   " +
        std::string(strings::kInitiativeShort) + " " +
        (joined ? std::to_string(token.initiative) : std::string("—")) + "   " +
        std::string(strings::kHp) + " " + std::to_string(token.hp) + "/" +
        std::to_string(token.max_hp);
    text->Draw(line, left, cursor_y, is_selected ? kAuthorText : kLogText,
               content_width);
    cursor_y += line_step;
  }
  text->DrawWrapped(std::string(strings::kCombatHint), left, y + height - 34.0F,
                    kHintText, content_width);
}

auto DrawScenesPanel(SDL_Renderer* renderer, TextRenderer* text,
                     const std::vector<Scene>& scenes, std::size_t active,
                     std::size_t selected, const std::string& edit_label,
                     const std::string& edit_text, const std::string& status,
                     std::string_view hint) -> void {
  if (renderer == nullptr || text == nullptr || scenes.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = kScenesPanelWidth;
  constexpr float height = kScenesPanelHeight;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = x + 30.0F;
  const auto content_width = width - 60.0F;
  auto cursor_y = y + 18.0F;
  text->Draw(std::string(strings::kScenesTitle), left, cursor_y, kAuthorText,
             content_width);
  cursor_y += text->LineHeight() + 10.0F;

  // Окно прокрутки держит выбранную сцену в середине списка.
  std::size_t first = 0;
  if (scenes.size() > kVisibleSceneRows) {
    first = selected > kVisibleSceneRows / 2
                ? selected - (kVisibleSceneRows / 2)
                : 0;
    first = std::min(first, scenes.size() - kVisibleSceneRows);
  }
  const float name_step = text->LineHeight() + 2.0F;
  const float note_step = text->LineHeight() + 6.0F;
  for (std::size_t row = 0; row < kVisibleSceneRows; ++row) {
    const std::size_t index = first + row;
    if (index >= scenes.size()) {
      break;
    }
    const Scene& scene = scenes[index];
    const bool is_active = index == active;
    const bool is_selected = index == selected;
    const std::string line = std::to_string(index + 1) +
                             (is_active ? ". * " : ".   ") +
                             (is_selected ? "> " : "  ") + scene.name;
    text->Draw(line, left, cursor_y, is_selected ? kAuthorText : kLogText,
               content_width);
    cursor_y += name_step;
    if (!scene.note.empty()) {
      text->Draw("    " + scene.note, left, cursor_y, kHintText, content_width);
    }
    cursor_y += note_step;
  }
  const float bottom_y = y + height - 56.0F;
  if (!edit_label.empty()) {
    text->Draw(edit_label + edit_text + "_", left, bottom_y, kInputText,
               content_width);
    if (!status.empty()) {
      text->Draw(status, left, bottom_y + text->LineHeight() + 2.0F, kErrorText,
                 content_width);
    }
  } else if (!status.empty()) {
    text->Draw(status, left, bottom_y, kErrorText, content_width);
  } else {
    text->DrawWrapped(hint, left, bottom_y, kHintText, content_width);
  }
}

auto DrawConnectionBanner(SDL_Renderer* renderer, TextRenderer* text,
                          std::string_view message) -> void {
  if (renderer == nullptr || text == nullptr || message.empty()) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float width = 520.0F;
  constexpr float padding = 12.0F;
  const float height = text->LineHeight() + (2.0F * padding);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = 72.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kPanelBackground);
  SDL_RenderFillRect(renderer, &panel);
  // Красная рамка: это не подсказка, а предупреждение о потере связи.
  SetDrawColor(
      renderer,
      SDL_Color{.r = 0xd0, .g = 0x50, .b = 0x50, .a = SDL_ALPHA_OPAQUE});
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
  text->DrawCentered(
      message, panel,
      SDL_Color{.r = 0xff, .g = 0xd0, .b = 0xd0, .a = SDL_ALPHA_OPAQUE});
}

auto DrawHelpPanel(SDL_Renderer* renderer, TextRenderer* text, bool is_dm)
    -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const std::span<const std::string_view> role_lines =
      is_dm ? std::span<const std::string_view>(strings::kHelpDm)
            : std::span<const std::string_view>(strings::kHelpPlayer);
  const std::size_t rows =
      std::max(strings::kHelpCommon.size(), role_lines.size());

  constexpr float padding = 24.0F;
  constexpr float column_gap = 28.0F;
  const float line_height = text->LineHeight() + 6.0F;
  const float width =
      std::clamp(static_cast<float>(window_width) - 40.0F, 520.0F, 980.0F);
  const float height =
      (2.0F * padding) + (line_height * static_cast<float>(rows + 3));
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + padding;
  const float column_width = (width - (2.0F * padding) - column_gap) / 2.0F;
  const float right = left + column_width + column_gap;
  float top = y + padding;
  text->Draw(strings::kHelpTitle, left, top, kInputText,
             width - (2.0F * padding));
  top += line_height;
  text->Draw(strings::kHelpCommonTitle, left, top, kAuthorText, column_width);
  text->Draw(is_dm ? strings::kHelpDmTitle : strings::kHelpPlayerTitle, right,
             top, kAuthorText, column_width);
  top += line_height;
  for (std::size_t i = 0; i < rows; ++i) {
    const float row_y = top + (static_cast<float>(i) * line_height);
    if (i < strings::kHelpCommon.size()) {
      text->Draw(std::string("• ") + std::string(strings::kHelpCommon[i]), left,
                 row_y, kLogText, column_width);
    }
    if (i < role_lines.size()) {
      text->Draw(std::string("• ") + std::string(role_lines[i]), right, row_y,
                 kLogText, column_width);
    }
  }
  const float hint_y = y + height - padding - line_height;
  text->Draw(strings::kHelpClose, left, hint_y, kHintText,
             width - (2.0F * padding));
}

auto DrawExitToMenuPanel(SDL_Renderer* renderer, TextRenderer* text,
                         bool is_host) -> void {
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  constexpr float padding = 24.0F;
  constexpr float gap = 10.0F;
  const float width =
      std::min(560.0F, static_cast<float>(window_width) - 40.0F);
  const float content_width = width - (2.0F * padding);
  const std::string_view message =
      is_host ? strings::kExitMenuHost : strings::kExitMenuClient;
  const float line_height = text->LineHeight();
  const float message_height = text->Measure(message, content_width).height;
  const float height =
      (2.0F * padding) + (2.0F * line_height) + message_height + (2.0F * gap);
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SetDrawColor(renderer, kModalBackground);
  SDL_RenderFillRect(renderer, &panel);
  SetDrawColor(renderer, kPanelBorder);
  SDL_RenderRect(renderer, &panel);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const float left = x + padding;
  float top = y + padding;
  text->Draw(strings::kExitMenuTitle, left, top, kInputText, content_width);
  top += line_height + gap;
  top = text->DrawWrapped(message, left, top, kLogText, content_width);
  top += gap;
  text->Draw(strings::kExitMenuHint, left, top, kHintText, content_width);
}

}  // namespace dnd
