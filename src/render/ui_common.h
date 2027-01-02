#pragma once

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

inline constexpr SDL_Color kPanelBackground{
    .r = 0x0c,
    .g = 0x0c,
    .b = 0x12,
    .a = 0xd0,
};

inline constexpr SDL_Color kModalBackground{
    .r = 0x0c,
    .g = 0x0c,
    .b = 0x12,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kPanelBorder{
    .r = 0x3a,
    .g = 0x3a,
    .b = 0x48,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kLogText{
    .r = 0xdc,
    .g = 0xdc,
    .b = 0xe4,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kAuthorText{
    .r = 0x9c,
    .g = 0xc8,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kInputText{
    .r = 0xff,
    .g = 0xff,
    .b = 0xff,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kHintText{
    .r = 0x80,
    .g = 0x80,
    .b = 0x90,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr SDL_Color kErrorText{
    .r = 0xff,
    .g = 0x90,
    .b = 0x90,
    .a = SDL_ALPHA_OPAQUE,
};

inline constexpr int kPadding = 12;

inline constexpr int kLineSpacing = 4;
// Геометрия панелей общая для отрисовки и попадания мышью.

inline constexpr int kInitiativePanelWidth = 230;

inline constexpr int kInitiativePanelTop = 12;

inline constexpr int kInitiativeMaxRows = 10;

inline constexpr float kScenesPanelWidth = 760.0F;

inline constexpr float kScenesPanelHeight = 420.0F;

inline constexpr float kCombatPanelWidth = 640.0F;

inline constexpr float kCombatPanelHeight = 460.0F;

inline constexpr float kHistoryPadding = 24.0F;

// Раскладка модального журнала: панель ужимается под высоту окна, поэтому
// на маленьком логическом экране видно меньше строк, а подсказка не обрезана.

inline auto ParticipantsInTurnOrder(const std::vector<Token>& tokens,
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

inline auto KindLabel(TokenKind kind) -> std::string_view {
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

inline auto FormatLogTime(std::uint32_t timestamp) -> std::string {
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

struct HistoryLayout {
  float width = 0.0F;
  float height = 0.0F;
  float line_height = 0.0F;
  float hint_height = 0.0F;
  int rows = 0;
};

inline auto BuildHistoryLayout(TextRenderer* text, int window_width,
                               int window_height) -> HistoryLayout {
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

inline auto FormatPounds(int pounds) -> std::string {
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

inline auto ActiveDamageText(const Token& token, const AttackProfile& weapon)
    -> std::string {
  if (token.attacks.empty()) {
    return std::string(strings::kSheetUnarmedDamage);
  }
  return weapon.damage;
}

inline auto DrawEquipList(SDL_Renderer* renderer, TextRenderer* text, float x,
                          float start_y, float width, std::string_view title,
                          const std::vector<std::string>& rows,
                          const std::vector<bool>& equipped, std::size_t scroll,
                          std::size_t selected, bool active,
                          ScrollbarMetrics* scrollbar = nullptr) -> float {
  if (scrollbar != nullptr) {
    *scrollbar = ScrollbarMetrics{};
  }
  auto cursor_y = start_y;
  text->Draw(title, x, cursor_y, active ? kAuthorText : kHintText, width);
  cursor_y += text->LineHeight() + 4.0F;
  const std::size_t max_first = rows.size() > kEquipmentVisibleRows
                                    ? rows.size() - kEquipmentVisibleRows
                                    : 0;
  const std::size_t first = std::min(scroll, max_first);
  const std::size_t last = std::min(first + kEquipmentVisibleRows, rows.size());
  const float line = text->LineHeight() + 2.0F;
  const ScrollbarMetrics bar =
      ComputeScrollbar(rows.size(), kEquipmentVisibleRows, first,
                       x + width - kScrollbarWidth, cursor_y, kScrollbarWidth,
                       static_cast<float>(kEquipmentVisibleRows) * line - 2.0F);
  // Полоса стоит справа внутри колонки: строки не залезают на неё.
  const float row_width =
      width - (bar.visible ? (kScrollbarWidth + 4.0F) : 0.0F);
  for (std::size_t i = first; i < last; ++i) {
    const bool is_selected = active && i == selected;
    if (is_selected) {
      // Подсветка строки под курсором: полупрозрачная плашка на всю ширину.
      constexpr SDL_Color selected_row{
          .r = 0x2a,
          .g = 0x36,
          .b = 0x4c,
          .a = 0xc0,
      };
      const SDL_FRect bar_rect{
          x - 4.0F,
          cursor_y - 1.0F,
          row_width + 8.0F,
          text->LineHeight() + 2.0F,
      };
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      FillRoundedRect(renderer, bar_rect, kChipRadius, selected_row);
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    }
    std::string label = i < equipped.size() && equipped[i]
                            ? std::string(strings::kSheetEquipped) + " "
                            : "  ";
    label += rows[i];
    text->Draw(label, x, cursor_y, is_selected ? kInputText : kLogText,
               row_width);
    cursor_y += line;
  }
  DrawScrollbar(renderer, bar);
  if (scrollbar != nullptr) {
    *scrollbar = bar;
  }
  return cursor_y;
}
