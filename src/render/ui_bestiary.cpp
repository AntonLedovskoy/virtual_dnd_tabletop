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
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

auto DrawBestiaryPanel(SDL_Renderer* renderer, TextRenderer* text,
                       const std::vector<MonsterTemplate>& bestiary,
                       const std::string& warning, std::size_t first_row,
                       ScrollbarMetrics* scrollbar) -> void {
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
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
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
  const float rows_top = cursor_y;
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
  const ScrollbarMetrics bar = ComputeScrollbar(
      total, kBestiaryVisibleRows, first, x + width - kScrollbarWidth - 12.0F,
      rows_top, kScrollbarWidth,
      static_cast<float>(kBestiaryVisibleRows) * (text->LineHeight() + 2.0F) -
          2.0F);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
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
                        std::size_t selected, std::size_t first_row,
                        ScrollbarMetrics* scrollbar) -> void {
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
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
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
  const float rows_top = cursor_y;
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
  const ScrollbarMetrics bar = ComputeScrollbar(
      total, kSpellbookVisibleRows, first, x + width - kScrollbarWidth - 12.0F,
      rows_top, kScrollbarWidth,
      static_cast<float>(kSpellbookVisibleRows) * (text->LineHeight() + 2.0F) -
          2.0F);
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
  const float hint_y = y + height - 30.0F;
  if (scrollable) {
    text->Draw(std::string(strings::kBestiaryScrollHint), left,
               hint_y - hint_step, kHintText, content_width);
  }
  text->Draw(std::string(strings::kSpellCastHint), left, hint_y, kHintText,
             content_width);
}

}  // namespace dnd
