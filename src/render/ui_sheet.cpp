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
#include "core/class_rules.h"
#include "core/conditions.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/player_name.h"
#include "core/sheet_layout.h"
#include "core/skills.h"
#include "core/snapshot.h"
#include "core/spell.h"
#include "core/units.h"
#include "render/button.h"
#include "render/shape_renderer.h"
#include "render/text_field.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {

#include "render/ui_common.h"

namespace {
constexpr float kAsiPanelHeight = 444.0F;
constexpr float kAsiRowStep = 44.0F;
constexpr float kAsiRowHeight = 38.0F;
constexpr float kAsiStepButtonWidth = 40.0F;

struct CharacterListLayout {
  float top;
  float bottom;
  float step;
  std::size_t first;
  std::size_t capacity;
};

auto ComputeCharacterList(const SheetPanelLayout& panel, float line_height,
                          std::size_t selected) -> CharacterListLayout {
  const float step = line_height + 6.0F;
  const float top = panel.y + 24.0F + (5.0F * step);
  const float bottom = panel.y + panel.height - step - 10.0F;
  const auto capacity = static_cast<std::size_t>(
      std::max(1.0F, std::floor((bottom - top) / step)));
  const auto first = selected >= capacity ? selected - capacity + 1 : 0;
  return {top, bottom, step, first, capacity};
}
}  // namespace

auto CharacterOptionAt(int width, int height, float line_height,
                       std::size_t selected, std::size_t count,
                       SDL_FPoint point) -> std::optional<std::size_t> {
  const auto panel = ComputeSheetPanelLayout(static_cast<float>(width),
                                             static_cast<float>(height), 0.0F);
  const auto list = ComputeCharacterList(panel, line_height, selected);
  for (auto i = list.first; i < count && i < list.first + list.capacity; ++i) {
    const SDL_FRect row{
        panel.left - 6.0F,
        list.top + (static_cast<float>(i - list.first) * list.step) - 2.0F,
        panel.content_width + 12.0F,
        list.step - 1.0F,
    };
    if (SDL_PointInRectFloat(&point, &row)) {
      return i;
    }
  }
  return std::nullopt;
}

auto DrawCharacterPanel(SDL_Renderer* renderer, TextRenderer* text,
                        const Token& token, const std::string& title,
                        const std::vector<std::string>& labels, std::size_t row)
    -> void {
  int w = 0;
  int h = 0;
  if (text == nullptr || !RenderSize(renderer, w, h)) {
    return;
  }
  const auto layout = ComputeSheetPanelLayout(static_cast<float>(w),
                                              static_cast<float>(h), 0.0F);
  const float x = layout.left;
  const float width = layout.content_width;
  const auto list = ComputeCharacterList(layout, text->LineHeight(), row);
  const float step = list.step;
  float y = layout.y + 16.0F;
  DrawPanelBox(renderer, {layout.x, layout.y, layout.width, layout.height},
               kModalBackground, kPanelBorder);
  const auto line = [&](const std::string& value, SDL_Color color) -> void {
    text->Draw(value, x, y, color, width);
    y += step;
  };
  line(std::string(strings::kChoiceClass) + "   /   " + token.name + "     " +
           std::string(strings::kSheetLevel) + " " +
           std::to_string(LevelForXp(token.xp)) + "     HP " +
           std::to_string(token.hp) + "/" + std::to_string(token.max_hp),
       kAuthorText);
  line(token.class_name + "    " + token.subclass_name + "    " +
           token.species.name + "    " + token.background_name,
       kLogText);
  std::string feats;
  for (const auto& feat : token.feats) {
    feats += (feats.empty() ? "" : ", ") + feat.name;
  }
  line(
      std::string(strings::kChoiceFeat) + "   " + (feats.empty() ? "—" : feats),
      kHintText);
  line(std::string(strings::kChoiceAsi) + "   " +
           std::to_string(AsiPending(token)) + "      " +
           FormatSkillMask(token.skill_proficiency),
       kHintText);
  y += 8.0F;
  line(title, kAuthorText);
  y = list.top;
  if (labels.empty()) {
    line(std::string(strings::kChoiceNone), kHintText);
  }
  for (auto i = list.first; i < labels.size() && i < list.first + list.capacity;
       ++i) {
    if (i == row) {
      DrawPanelBox(renderer, {x - 6.0F, y - 2.0F, width + 12.0F, step - 1.0F},
                   SDL_Color{47, 66, 85, 255}, kPanelBorder);
    }
    line((i == row ? ">   " : "     ") + labels[i],
         i == row ? kAuthorText : kLogText);
  }
  text->Draw(std::string(strings::kChoiceHint) + "    " +
                 std::to_string(labels.empty() ? 0 : row + 1) + "/" +
                 std::to_string(labels.size()),
             x, list.bottom, kHintText, width);
}

auto ComputeAsiPanelLayout(int width, int height) -> AsiPanelLayout {
  const auto sheet = ComputeSheetPanelLayout(static_cast<float>(width),
                                             static_cast<float>(height), 0.0F);
  const float y = (static_cast<float>(height) - kAsiPanelHeight) / 2.0F;
  const float right = sheet.left + sheet.content_width;
  AsiPanelLayout layout{
      .bounds = {sheet.x, y, sheet.width, kAsiPanelHeight},
      .rows = {},
      .cancel = {sheet.left, y + 355.0F, 112.0F, kAsiRowHeight},
      .apply = {right - 144.0F, y + 355.0F, 144.0F, kAsiRowHeight},
  };
  for (std::size_t i = 0; i < layout.rows.size(); ++i) {
    const float top = y + 80.0F + (static_cast<float>(i) * kAsiRowStep);
    layout.rows[i] = {
        .bounds = {sheet.left, top, sheet.content_width, kAsiRowHeight},
        .minus = {right - 96.0F, top, kAsiStepButtonWidth, kAsiRowHeight},
        .plus =
            {
                right - kAsiStepButtonWidth,
                top,
                kAsiStepButtonWidth,
                kAsiRowHeight,
            },
    };
  }
  return layout;
}

auto DrawAsiPanel(SDL_Renderer* renderer, TextRenderer* text,
                  const Token& token, const AsiDraft& draft, int selected)
    -> void {
  int width = 0;
  int height = 0;
  if (text == nullptr || !RenderSize(renderer, width, height)) {
    return;
  }
  const auto layout = ComputeAsiPanelLayout(width, height);
  const float x = layout.rows.front().bounds.x;
  const float content_width = layout.rows.front().bounds.w;
  const float y = layout.bounds.y;
  DrawPanelBox(renderer, layout.bounds, kModalBackground, kPanelBorder);
  text->Draw(strings::kAsiTitle, x, y + 16.0F, kAuthorText, content_width);
  text->Draw(std::string(strings::kAsiRemaining) + "  " +
                 std::to_string(draft.Remaining()) + " / " +
                 std::to_string(kAsiPoints),
             x, y + 45.0F, kHintText, content_width);
  for (int i = 0; i < kAbilityCount; ++i) {
    const auto ability = static_cast<Ability>(i);
    const auto& row = layout.rows.at(static_cast<std::size_t>(i));
    const int score = AbilityScore(token.abilities, ability);
    const int bonus = draft.Bonus(ability);
    if (i == selected) {
      DrawPanelBox(renderer, row.bounds, SDL_Color{47, 66, 85, 255},
                   kPanelBorder);
    }
    const float top = row.bounds.y + ((row.bounds.h - text->LineHeight()) / 2);
    text->Draw(AbilityName(ability), x + 10.0F, top, kLogText, 230.0F);
    std::string value = std::to_string(score);
    if (bonus > 0) {
      value += " → " + std::to_string(score + bonus);
    }
    text->Draw(value, row.minus.x - 100.0F, top,
               bonus > 0 ? kAuthorText : kLogText, 94.0F);
    DrawButton(renderer, text, row.minus, strings::kAsiMinus,
               bonus > 0 ? ButtonVisual::kIdle : ButtonVisual::kDisabled);
    DrawButton(renderer, text, row.plus, strings::kAsiPlus,
               draft.CanIncrease(token.abilities, ability)
                   ? ButtonVisual::kIdle
                   : ButtonVisual::kDisabled);
  }
  DrawButton(renderer, text, layout.cancel, strings::kAsiCancel,
             ButtonVisual::kIdle);
  DrawButton(
      renderer, text, layout.apply, strings::kAsiApply,
      draft.Remaining() == 0 ? ButtonVisual::kIdle : ButtonVisual::kDisabled);
  text->Draw(strings::kAsiHint, x, y + 410.0F, kHintText, content_width);
}

namespace {
// Поле листа рисуется общим виджетом поля ввода: активное — с кареткой,
// выделением и прокруткой, неактивное — только показом значения; под курсором
// рамка и подпись светлее. Подпись стоит на kSheetLabelOffset выше рамки,
// как требует сетка листа.
auto DrawSheetField(SDL_Renderer* renderer, TextRenderer* text,
                    TextFieldCache& cache, double now, const SDL_FRect& rect,
                    const std::string& label, const std::string& value,
                    bool active, bool hovered, TextFieldState* edit) -> void {
  TextFieldState* field =
      (edit != nullptr && active && edit->focused) ? edit : nullptr;
  DrawFieldWidget(renderer, text, cache, rect, field, value, now,
                  TextFieldWidgetOptions{
                      .hovered = hovered,
                      .label = label,
                      .label_offset = kSheetLabelOffset,
                  });
}
}  // namespace

auto DrawSheetPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token& token, SheetField active,
                    const SheetText& fields, bool read_only,
                    TextFieldState* edit, TextFieldCache& cache, double now,
                    std::optional<SheetField> hovered,
                    const SheetEquipView& equipment,
                    SheetEquipScrollbars* scrollbars, float scroll,
                    ScrollbarMetrics* page_scrollbar) -> void {
  if (scrollbars != nullptr) {
    *scrollbars = SheetEquipScrollbars{};
  }
  if (page_scrollbar != nullptr) {
    *page_scrollbar = ScrollbarMetrics{};
  }
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const SheetPanelLayout panel_layout =
      ComputeSheetPanelLayout(static_cast<float>(window_width),
                              static_cast<float>(window_height), scroll);
  const float x = panel_layout.x;
  const float y = panel_layout.y;
  const float width = panel_layout.width;
  const float height = panel_layout.height;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

  const auto left = panel_layout.left;
  const auto content_width = panel_layout.content_width;
  const float line_height = text->LineHeight();
  auto cursor_y = panel_layout.y + 18.0F;
  const SheetPage page = SheetPageOf(active);
  const bool ability_page = page == SheetPage::kAbilities;
  const bool equipment_page = page == SheetPage::kEquipment;
  std::string_view page_title = strings::kSheetMainTitle;
  if (page == SheetPage::kSpells) {
    page_title = strings::kSpellsTitle;
  } else if (ability_page) {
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

  // Шапка и подсказка внизу панели стоят на месте, содержимое страницы
  // листается между ними: поля и строки рисуются под общим клипом области
  // прокрутки, чтобы верх и низ не вылезали на шапку и подсказку.
  const SheetRect viewport = SheetViewport(panel_layout);
  const SDL_Rect clip{
      .x = static_cast<int>(std::floor(viewport.x)),
      .y = static_cast<int>(std::floor(viewport.y)),
      .w = static_cast<int>(std::ceil(viewport.w)),
      .h = static_cast<int>(std::ceil(viewport.h)),
  };
  SDL_SetRenderClipRect(renderer, &clip);
  // Общий хвост страницы: снять клип, подсказки внизу и полоса прокрутки
  // содержимого (нужна, только когда строки не умещаются в окно).
  const auto finish_page = [&]() -> void {
    SDL_SetRenderClipRect(renderer, nullptr);
    if (read_only) {
      text->Draw(equipment_page ? strings::kSheetEquipViewHint
                                : strings::kSheetViewHint,
                 left, y + height - 30.0F, kHintText, content_width);
    } else if (equipment_page) {
      text->Draw(strings::kSheetEquipHint, left, y + height - 28.0F, kHintText,
                 content_width);
    } else {
      if (page == SheetPage::kMain) {
        // Отдельная строка: 0 в «Дальности» — ближний бой на 1 клетку.
        text->Draw(strings::kSheetRangeHint, left, y + height - 48.0F,
                   kHintText, content_width);
      } else if (page == SheetPage::kSpells) {
        text->Draw("Enter — добавить заклинание по id в книгу токена", left,
                   y + height - 48.0F, kHintText, content_width);
      }
      text->Draw(strings::kSheetHint, left, y + height - 28.0F, kHintText,
                 content_width);
    }
    const float content_height =
        SheetContentBottom(active, line_height, token.spells.size()) -
        kSheetViewportTop;
    const ScrollbarMetrics bar = ComputeScrollbar(
        static_cast<std::size_t>(std::ceil(content_height)),
        static_cast<std::size_t>(std::ceil(viewport.h)),
        static_cast<std::size_t>(std::lround(panel_layout.scroll)),
        x + width - kScrollbarWidth - 12.0F, viewport.y, kScrollbarWidth,
        viewport.h);
    DrawScrollbar(renderer, bar);
    if (page_scrollbar != nullptr) {
      *page_scrollbar = bar;
    }
  };

  // Сетка и широкие строки: границы полей знает core/sheet_layout, чтобы
  // клик мышью попадал в ту же рамку, что и отрисовка.
  const auto grid_row = [&](int row) -> float {
    return SheetGridRow(panel_layout, row);
  };
  const auto column = [&](int index) -> float {
    return SheetColumn(panel_layout, index);
  };

  const bool editing = !read_only;
  // Поле горит только если его действительно можно править: в режиме
  // характеристик «Телосложение» и «Проверки» выводятся из значений.
  const auto highlighted = [&](SheetField field) -> bool {
    return editing && active == field && !SheetFieldLocked(fields, field);
  };
  // Hover: поле под курсором, если его можно править (выведенные и
  // заблокированные поля не светятся).
  const auto hovered_field = [&](SheetField field) -> bool {
    return editing && hovered.has_value() && *hovered == field &&
           !SheetFieldLocked(fields, field);
  };
  const auto draw_field = [&](const SDL_FRect& rect, const std::string& label,
                              const std::string& value, bool hot,
                              bool over) -> void {
    DrawSheetField(renderer, text, cache, now, rect, label, value, hot, over,
                   edit);
  };
  // Рисует поле по его прямоугольнику из общей раскладки страницы.
  const auto draw_named = [&](SheetField field, const std::string& label,
                              const std::string& value) -> void {
    const std::optional<SheetRect> rect = SheetFieldRect(
        panel_layout, active, field, line_height, token.spells.size());
    if (!rect.has_value()) {
      return;
    }
    draw_field(SDL_FRect{rect->x, rect->y, rect->w, rect->h}, label, value,
               highlighted(field), hovered_field(field));
  };

  // Справка «мастерство / HP за уровень»: отдельная строка заголовка
  // перекрывала бы метки полей, поэтому она живёт в свободных ячейках
  // пятой строки сетки. Монстры опыт не получают, им блок не нужен, а на
  // странице снаряжения эти ячейки занимает строка КД и веса.
  if (page == SheetPage::kMain && token.kind == TokenKind::kPlayer) {
    text->Draw(std::string(strings::kSheetProficiency) + " +" +
                   std::to_string(ProficiencyBonus(LevelForXp(token.xp))),
               column(1), grid_row(5) + 2.0F, kHintText, kSheetColumnWidth);
    text->Draw(std::string(strings::kSheetPerLevel) + " +" +
                   std::to_string(CharacterHpPerLevel(token)),
               column(2), grid_row(5) + 2.0F, kHintText, kSheetColumnWidth);
  }

  // Основная страница: сетка полей. Страницы характеристик и снаряжения
  // рисуют свой блок и завершают функцию, поэтому проверка точная.
  if (page == SheetPage::kMain) {
    draw_named(SheetField::kAc, std::string(strings::kSheetAc), fields.ac);
    draw_named(SheetField::kSpeed, std::string(strings::kSheetSpeed),
               fields.speed);
    draw_named(SheetField::kInitiative, std::string(strings::kSheetInitiative),
               fields.initiative);
    draw_named(SheetField::kSwim, std::string(strings::kSheetSwim),
               fields.swim);
    draw_named(SheetField::kClimb, std::string(strings::kSheetClimb),
               fields.climb);
    draw_named(SheetField::kAttack, std::string(strings::kSheetAttack),
               fields.attack);
    draw_named(SheetField::kSave, std::string(strings::kSheetSave),
               fields.save);
    draw_named(SheetField::kTempHp, std::string(strings::kSheetTempHp),
               fields.temp_hp);
    draw_named(SheetField::kHitDie, std::string(strings::kSheetHitDie),
               fields.hit_die);
    draw_named(SheetField::kCon,
               std::string(SheetFieldLocked(fields, SheetField::kCon)
                               ? strings::kSheetConDerived
                               : strings::kSheetCon),
               fields.con);
    draw_named(SheetField::kRange, std::string(strings::kSheetRange),
               fields.range);
    draw_named(SheetField::kDarkvision, std::string(strings::kSheetDarkvision),
               fields.darkvision);
    draw_named(SheetField::kMaxHp, std::string(strings::kSheetMaxHp),
               fields.max_hp);
    draw_named(SheetField::kAutoHp, std::string(strings::kSheetAutoHp),
               fields.auto_hp);
    draw_named(SheetField::kHitDiceCount,
               std::string(strings::kSheetHitDiceCount), fields.hit_dice_count);
    draw_named(SheetField::kDamage, std::string(strings::kSheetDamage),
               fields.damage);
    draw_named(SheetField::kResist, std::string(strings::kSheetResist),
               fields.resist);
    draw_named(SheetField::kVulnerable, std::string(strings::kSheetVulnerable),
               fields.vulnerable);
    draw_named(SheetField::kImmune, std::string(strings::kSheetImmune),
               fields.immune);
    draw_named(SheetField::kNotes, std::string(strings::kSheetNotes),
               fields.notes);
    draw_named(SheetField::kSkill,
               std::string(SheetFieldLocked(fields, SheetField::kSkill)
                               ? strings::kSheetSkillDerived
                               : strings::kSheetSkill),
               fields.skill);
    draw_named(SheetField::kProficiencies,
               std::string(strings::kSheetProficiencies), fields.proficiencies);
    finish_page();
    return;
  }

  // Страница «Заклинания» (10.3): текст ячеек, список известных и ввод id для
  // добавления в книгу. Сотворение и уровень ячейки — панель Z и /cast.
  if (page == SheetPage::kSpells) {
    const SheetSpellsLayout spells_layout = ComputeSheetSpellsLayout(
        panel_layout, line_height, token.spells.size());
    const SDL_FRect slots_field{
        spells_layout.slots.x,
        spells_layout.slots.y,
        spells_layout.slots.w,
        spells_layout.slots.h,
    };
    draw_field(slots_field, std::string(strings::kSpellSlotsLabel),
               fields.spell_slots_raw, highlighted(SheetField::kSpellSlots),
               hovered_field(SheetField::kSpellSlots));
    cursor_y = spells_layout.slots.y + kSheetFieldHeight + kSheetRowStep;
    text->Draw("1:4 2:3 — максимумы ячеек по уровню", left, cursor_y, kHintText,
               content_width);
    cursor_y += line_height + 10.0F;
    text->Draw(std::string(strings::kSpellListLabel) + ":", left, cursor_y,
               kHintText, content_width);
    cursor_y += line_height + 4.0F;
    std::size_t shown = 0;
    for (const SpellProfile& known : token.spells) {
      if (shown >= kSheetSpellListVisibleRows) {
        break;
      }
      const std::string line =
          std::to_string(shown + 1) + ". " + known.name +
          (known.cantrip
               ? " (заговор)"
               : " (ячейка " + std::to_string(static_cast<int>(known.level)) +
                     ")");
      text->Draw(line, left, cursor_y, kLogText, content_width);
      cursor_y += line_height + 2.0F;
      ++shown;
    }
    if (token.spells.empty()) {
      text->Draw("Известных заклинаний нет — добавьте по id ниже или /cast",
                 left, cursor_y, kHintText, content_width);
      cursor_y += line_height + 2.0F;
    }
    cursor_y += 6.0F;
    const SDL_FRect list_field{
        spells_layout.list.x,
        spells_layout.list.y,
        spells_layout.list.w,
        spells_layout.list.h,
    };
    draw_field(list_field, std::string(strings::kSpellListLabel) + " id",
               fields.spell_list_raw, highlighted(SheetField::kSpellList),
               hovered_field(SheetField::kSpellList));
    finish_page();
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

    const SheetEquipLayout equip_layout =
        ComputeSheetEquipLayout(panel_layout, line_height);
    const float left_end = DrawEquipList(
        renderer, text, equip_layout.left_x, equip_layout.lists_top,
        equip_layout.list_width, strings::kSheetWeapons, weapon_rows,
        weapon_equipped, equipment.weapon_scroll, equipment.weapon_row,
        active == SheetField::kEquipWeapon,
        scrollbars != nullptr ? &scrollbars->weapons : nullptr);
    const float right_end = DrawEquipList(
        renderer, text, equip_layout.right_x, equip_layout.lists_top,
        equip_layout.list_width, strings::kSheetArmors, armor_rows,
        armor_equipped, equipment.armor_scroll, equipment.armor_row,
        active == SheetField::kEquipArmor,
        scrollbars != nullptr ? &scrollbars->armors : nullptr);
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
    finish_page();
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
    draw_field(
        SDL_FRect{
            column(col),
            grid_row(row),
            kSheetColumnWidth,
            kSheetFieldHeight,
        },
        std::string(AbilityName(ability)) + " (мод " +
            format_modifier(modifier) + ")",
        value, highlighted(field), hovered_field(field));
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
  draw_named(SheetField::kAbilityMode, std::string(strings::kSheetAbilityMode),
             fields.ability_mode);
  draw_named(SheetField::kSaveProficiencies,
             std::string(strings::kSheetSaveProficiencies),
             fields.save_proficiencies);

  // Производные значения идут четвёртой строкой сетки, под полями.
  auto info_y = grid_row(4);
  std::string modifiers = std::string(strings::kSheetModifiers) + ":";
  for (const Ability ability : {
           Ability::kStrength,
           Ability::kDexterity,
           Ability::kConstitution,
           Ability::kIntelligence,
           Ability::kWisdom,
           Ability::kCharisma,
       }) {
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

  finish_page();
}

}  // namespace dnd
