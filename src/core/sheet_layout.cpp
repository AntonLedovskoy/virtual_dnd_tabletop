#include "core/sheet_layout.h"

#include <algorithm>
#include <array>

#include "core/equipment.h"

namespace dnd {
namespace {

constexpr float kSheetLeftPad = 40.0F;
// Запас под последней строкой содержимого: прокрутка не ставит её впритык к
// подсказке внизу панели.
constexpr float kSheetContentMargin = 12.0F;

auto Inside(const SheetRect& rect, float px, float py) -> bool {
  return px >= rect.x && px <= rect.x + rect.w && py >= rect.y &&
         py <= rect.y + rect.h;
}

auto GridRect(const SheetPanelLayout& panel, int row, int column) -> SheetRect {
  return SheetRect{
      .x = SheetColumn(panel, column),
      .y = SheetGridRow(panel, row),
      .w = kSheetColumnWidth,
      .h = kSheetFieldHeight,
  };
}

auto WideRect(const SheetPanelLayout& panel, int row) -> SheetRect {
  return SheetRect{
      .x = panel.left,
      .y = SheetWideRow(panel, row),
      .w = panel.content_width,
      .h = kSheetFieldHeight,
  };
}

}  // namespace

auto ComputeSheetPanelLayout(float window_width, float window_height,
                             float scroll) -> SheetPanelLayout {
  SheetPanelLayout panel;
  panel.width = kSheetPanelWidth;
  panel.height = kSheetPanelHeight;
  panel.x = (window_width - panel.width) / 2.0F;
  panel.y = (window_height - panel.height) / 2.0F;
  panel.left = panel.x + kSheetLeftPad;
  panel.content_width = panel.width - (2.0F * kSheetLeftPad);
  panel.scroll = std::max(0.0F, scroll);
  return panel;
}

auto SheetViewport(const SheetPanelLayout& panel) -> SheetRect {
  return SheetRect{
      .x = panel.x,
      .y = panel.y + kSheetViewportTop,
      .w = panel.width,
      .h = panel.height - kSheetViewportTop - kSheetFooterHeight,
  };
}

auto SheetGridRow(const SheetPanelLayout& panel, int row) -> float {
  return panel.y + kSheetGridTop - panel.scroll +
         (kSheetRowStep * static_cast<float>(row));
}

auto SheetWideRow(const SheetPanelLayout& panel, int row) -> float {
  return panel.y + kSheetWideTop - panel.scroll +
         (kSheetWideStep * static_cast<float>(row));
}

auto SheetColumn(const SheetPanelLayout& panel, int column) -> float {
  return panel.left + (kSheetColumnStep * static_cast<float>(column));
}

auto SheetContentBottom(SheetField page_field, float line_height,
                        std::size_t known_spells) -> float {
  const SheetPage page = SheetPageOf(page_field);
  if (page == SheetPage::kMain) {
    return kSheetWideTop + (5.0F * kSheetWideStep) + kSheetFieldHeight +
           kSheetContentMargin;
  }
  if (page == SheetPage::kAbilities) {
    // Под сеткой (строки 0..3) три строки производных значений в строке 4.
    const float info_top = kSheetGridTop + (4.0F * kSheetRowStep);
    return info_top + (3.0F * line_height) + 6.0F + kSheetContentMargin;
  }
  if (page == SheetPage::kSpells) {
    const SheetSpellsLayout spells =
        ComputeSheetSpellsLayout(SheetPanelLayout{}, line_height, known_spells);
    return spells.list.y + spells.list.h + kSheetContentMargin;
  }
  // Снаряжение: два списка каталога и под ними три строки свойств.
  const SheetEquipLayout equip =
      ComputeSheetEquipLayout(SheetPanelLayout{}, line_height);
  return equip.rows_top + equip.list_height + 8.0F +
         (3.0F * (line_height + 2.0F)) + kSheetContentMargin;
}

auto SheetMaxScroll(const SheetPanelLayout& panel, SheetField page_field,
                    float line_height, std::size_t known_spells) -> float {
  const float viewport_height =
      panel.height - kSheetViewportTop - kSheetFooterHeight;
  const float content_height =
      SheetContentBottom(page_field, line_height, known_spells) -
      kSheetViewportTop;
  return std::max(0.0F, content_height - viewport_height);
}

auto SheetScrollForField(const SheetPanelLayout& panel, SheetField page_field,
                         SheetField field, float line_height,
                         std::size_t known_spells) -> float {
  const std::optional<SheetRect> rect =
      SheetFieldRect(panel, page_field, field, line_height, known_spells);
  if (!rect.has_value()) {
    return panel.scroll;
  }
  const SheetRect viewport = SheetViewport(panel);
  const float label_top = rect->y - kSheetLabelOffset;
  float scroll = panel.scroll;
  if (label_top < viewport.y) {
    scroll -= viewport.y - label_top;
  } else if (rect->y + rect->h > viewport.y + viewport.h) {
    scroll += rect->y + rect->h - (viewport.y + viewport.h);
  }
  return std::clamp(
      scroll, 0.0F,
      SheetMaxScroll(panel, page_field, line_height, known_spells));
}

auto ComputeSheetSpellsLayout(const SheetPanelLayout& panel, float line_height,
                              std::size_t known_spells) -> SheetSpellsLayout {
  // Строка пути та же, что у отрисовки: поле ячеек от верха сетки, под ним
  // подсказка о формате, подпись списка и сами строки до поля id.
  float y = panel.y + kSheetGridTop - panel.scroll;
  SheetSpellsLayout out;
  out.slots = SheetRect{
      .x = panel.left,
      .y = y,
      .w = panel.content_width,
      .h = kSheetFieldHeight,
  };
  y += kSheetFieldHeight + kSheetRowStep;
  y += line_height + 10.0F;
  y += line_height + 4.0F;
  const std::size_t rows =
      known_spells == 0 ? 1
                        : std::min(known_spells, kSheetSpellListVisibleRows);
  y += static_cast<float>(rows) * (line_height + 2.0F);
  y += 6.0F;
  out.list = SheetRect{
      .x = panel.left,
      .y = y,
      .w = panel.content_width,
      .h = kSheetFieldHeight,
  };
  return out;
}

auto SheetFieldRect(const SheetPanelLayout& panel, SheetField page_field,
                    SheetField field, float line_height,
                    std::size_t known_spells) -> std::optional<SheetRect> {
  const SheetPage page = SheetPageOf(page_field);
  if (page == SheetPage::kEquipment) {
    return std::nullopt;
  }
  if (page == SheetPage::kMain) {
    switch (field) {
      case SheetField::kAc:
        return GridRect(panel, 0, 0);
      case SheetField::kSpeed:
        return GridRect(panel, 0, 1);
      case SheetField::kInitiative:
        return GridRect(panel, 0, 2);
      case SheetField::kSwim:
        return GridRect(panel, 1, 0);
      case SheetField::kClimb:
        return GridRect(panel, 1, 1);
      case SheetField::kAttack:
        return GridRect(panel, 1, 2);
      case SheetField::kSave:
        return GridRect(panel, 2, 0);
      case SheetField::kTempHp:
        return GridRect(panel, 2, 1);
      case SheetField::kHitDie:
        return GridRect(panel, 2, 2);
      case SheetField::kCon:
        return GridRect(panel, 3, 0);
      case SheetField::kRange:
        return GridRect(panel, 3, 1);
      case SheetField::kDarkvision:
        return GridRect(panel, 3, 2);
      case SheetField::kMaxHp:
        return GridRect(panel, 4, 0);
      case SheetField::kAutoHp:
        return GridRect(panel, 4, 1);
      case SheetField::kHitDiceCount:
        return GridRect(panel, 4, 2);
      case SheetField::kSkill:
        return GridRect(panel, 5, 0);
      case SheetField::kDamage:
        return WideRect(panel, 0);
      case SheetField::kResist:
        return WideRect(panel, 1);
      case SheetField::kVulnerable:
        return WideRect(panel, 2);
      case SheetField::kImmune:
        return WideRect(panel, 3);
      case SheetField::kNotes:
        return WideRect(panel, 4);
      case SheetField::kProficiencies:
        return WideRect(panel, 5);
      default:
        return std::nullopt;
    }
  }
  if (page == SheetPage::kAbilities) {
    switch (field) {
      case SheetField::kStrength:
        return GridRect(panel, 0, 0);
      case SheetField::kDexterity:
        return GridRect(panel, 0, 1);
      case SheetField::kConstitution:
        return GridRect(panel, 0, 2);
      case SheetField::kIntelligence:
        return GridRect(panel, 1, 0);
      case SheetField::kWisdom:
        return GridRect(panel, 1, 1);
      case SheetField::kCharisma:
        return GridRect(panel, 1, 2);
      case SheetField::kAbilityMode:
        return GridRect(panel, 2, 0);
      case SheetField::kSaveProficiencies:
        return SheetRect{
            .x = panel.left,
            .y = SheetGridRow(panel, 3),
            .w = panel.content_width,
            .h = kSheetFieldHeight,
        };
      default:
        return std::nullopt;
    }
  }
  const SheetSpellsLayout spells =
      ComputeSheetSpellsLayout(panel, line_height, known_spells);
  if (field == SheetField::kSpellSlots) {
    return spells.slots;
  }
  if (field == SheetField::kSpellList) {
    return spells.list;
  }
  return std::nullopt;
}

auto SheetFieldAt(float window_width, float window_height, float line_height,
                  SheetField page_field, std::size_t known_spells, float scroll,
                  float px, float py) -> std::optional<SheetFieldHit> {
  const SheetPanelLayout panel =
      ComputeSheetPanelLayout(window_width, window_height, scroll);
  const SheetRect viewport = SheetViewport(panel);
  if (px < panel.x || px > panel.x + panel.width || py < viewport.y ||
      py > viewport.y + viewport.h) {
    return std::nullopt;
  }
  const SheetPage page = SheetPageOf(page_field);
  const auto try_field = [&](SheetField field) -> std::optional<SheetFieldHit> {
    const std::optional<SheetRect> rect =
        SheetFieldRect(panel, page_field, field, line_height, known_spells);
    if (!rect.has_value() || !Inside(*rect, px, py)) {
      return std::nullopt;
    }
    return SheetFieldHit{.field = field, .rect = *rect};
  };
  switch (page) {
    case SheetPage::kMain: {
      constexpr std::array<SheetField, 22> fields = {
          SheetField::kAc,           SheetField::kSpeed,
          SheetField::kInitiative,   SheetField::kSwim,
          SheetField::kClimb,        SheetField::kAttack,
          SheetField::kSave,         SheetField::kTempHp,
          SheetField::kHitDie,       SheetField::kCon,
          SheetField::kRange,        SheetField::kDarkvision,
          SheetField::kMaxHp,        SheetField::kAutoHp,
          SheetField::kHitDiceCount, SheetField::kSkill,
          SheetField::kDamage,       SheetField::kResist,
          SheetField::kVulnerable,   SheetField::kImmune,
          SheetField::kNotes,        SheetField::kProficiencies,
      };
      for (const SheetField field : fields) {
        if (auto hit = try_field(field); hit.has_value()) {
          return hit;
        }
      }
      return std::nullopt;
    }
    case SheetPage::kAbilities: {
      constexpr std::array<SheetField, 8> fields = {
          SheetField::kStrength,     SheetField::kDexterity,
          SheetField::kConstitution, SheetField::kIntelligence,
          SheetField::kWisdom,       SheetField::kCharisma,
          SheetField::kAbilityMode,  SheetField::kSaveProficiencies,
      };
      for (const SheetField field : fields) {
        if (auto hit = try_field(field); hit.has_value()) {
          return hit;
        }
      }
      return std::nullopt;
    }
    case SheetPage::kSpells:
      if (auto hit = try_field(SheetField::kSpellSlots); hit.has_value()) {
        return hit;
      }
      return try_field(SheetField::kSpellList);
    case SheetPage::kEquipment:
      break;
  }
  return std::nullopt;
}

auto ComputeSheetEquipLayout(const SheetPanelLayout& panel, float line_height)
    -> SheetEquipLayout {
  SheetEquipLayout layout;
  // lists_top опирается на верх сетки старой плотной разметки: заголовок
  // колонок стоит чуть выше первой строки.
  layout.lists_top = SheetGridRow(panel, 0) - 18.0F;
  layout.rows_top = layout.lists_top + line_height + 4.0F;
  layout.left_x = panel.left;
  layout.list_width = (panel.width / 2.0F) - 50.0F;
  layout.right_x = panel.left + layout.list_width + 20.0F;
  layout.row_height = line_height + 2.0F;
  layout.list_height =
      static_cast<float>(kEquipmentVisibleRows) * layout.row_height - 2.0F;
  return layout;
}

auto SheetEquipRowAt(const SheetEquipLayout& layout, std::size_t weapon_count,
                     std::size_t armor_count, std::size_t weapon_scroll,
                     std::size_t armor_scroll, float px, float py)
    -> std::optional<SheetEquipHit> {
  if (layout.row_height <= 0.0F || py < layout.rows_top) {
    return std::nullopt;
  }
  const auto window_row =
      static_cast<std::size_t>((py - layout.rows_top) / layout.row_height);
  if (window_row >= kEquipmentVisibleRows) {
    return std::nullopt;
  }
  bool armor = false;
  if (px >= layout.left_x && px <= layout.left_x + layout.list_width) {
    armor = false;
  } else if (px >= layout.right_x && px <= layout.right_x + layout.list_width) {
    armor = true;
  } else {
    return std::nullopt;
  }
  const std::size_t count = armor ? armor_count : weapon_count;
  const std::size_t scroll = armor ? armor_scroll : weapon_scroll;
  const std::size_t max_first =
      count > kEquipmentVisibleRows ? count - kEquipmentVisibleRows : 0;
  const std::size_t first = std::min(scroll, max_first);
  const std::size_t index = first + window_row;
  if (index >= count) {
    return std::nullopt;
  }
  return SheetEquipHit{.armor = armor, .row = index};
}

}  // namespace dnd
