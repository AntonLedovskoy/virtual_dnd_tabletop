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
#include "render/shape_renderer.h"
#include "render/text_field.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

auto DrawConditionsPanel(SDL_Renderer* renderer, TextRenderer* text,
                         const Token& token, const std::vector<Token>& tokens,
                         const std::vector<Condition>& conditions,
                         bool read_only, std::size_t selected,
                         std::size_t first_row, bool edit_dc,
                         TextFieldState* dc_field, bool edit_custom,
                         TextFieldState* custom_field, TextFieldCache& cache,
                         double now, ScrollbarMetrics* scrollbar) -> void {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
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
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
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
  // Окно списка: восемь строк; начало окна двигает полоса прокрутки, а выбор
  // приложение держит внутри окна.
  constexpr std::size_t visible_rows = kConditionsVisibleRows;
  std::size_t first = 0;
  if (standard.size() > visible_rows) {
    first = std::min(first_row, standard.size() - visible_rows);
  }
  const float list_top = y + 70.0F;
  // Левая колонка держит строку целиком: «> 11. [x] сбит с ног (до снятия,
  // КС 13 Тел)» — самое длинное состояние с КС.
  const float left_width = 300.0F;
  // Полоса стоит вплотную к левой колонке: она листает палитру состояний, а
  // не список «сейчас на токене» справа.
  const ScrollbarMetrics bar = ComputeScrollbar(
      standard.size(), visible_rows, first, left + left_width + 6.0F, list_top,
      kScrollbarWidth,
      static_cast<float>(visible_rows) * (text->LineHeight() + 2.0F) - 2.0F);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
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
  // Поля КС и своего состояния — общий виджет поля ввода: подпись сверху,
  // рамка фокуса, каретка, выделение, прокрутка и IME.
  const SDL_FRect field_rect{left, y + height - 100.0F, 280.0F, 24.0F};
  if (edit_dc) {
    DrawFieldWidget(renderer, text, cache, field_rect, dc_field, {}, now,
                    TextFieldWidgetOptions{.label = strings::kConditionDcPrompt,
                                           .label_offset = 20.0F});
  } else if (edit_custom) {
    DrawFieldWidget(
        renderer, text, cache, field_rect, custom_field, {}, now,
        TextFieldWidgetOptions{.label = strings::kConditionCustomPrompt,
                               .label_offset = 20.0F});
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
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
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

}  // namespace dnd
