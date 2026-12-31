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
#include "core/sheet_layout.h"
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

namespace {
// Активное поле листа рисуется тем же виджетом, что поля меню и чата:
// рамка фокуса, каретка с миганием, выделение и прокрутка длинной строки.
// Подпись ставится как у DrawModalField, чтобы сетка листа не съехала.
auto DrawSheetField(SDL_Renderer* renderer, TextRenderer* text,
                    TextFieldCache& cache, double now, const SDL_FRect& rect,
                    const std::string& label, const std::string& value,
                    bool active, TextFieldState* edit) -> void {
  if (edit == nullptr || !active || !edit->focused) {
    DrawModalField(renderer, text, rect, label, value, active);
    return;
  }
  constexpr SDL_Color active_border{
      .r = 0x6c,
      .g = 0xa8,
      .b = 0xff,
      .a = SDL_ALPHA_OPAQUE,
  };
  text->Draw(label, rect.x, rect.y - 20.0F, active_border, rect.w);
  const SDL_FRect inner = TextFieldTextRect(rect);
  const TextFieldMetrics& metrics = cache.Get(*text, edit->edit.Text(), false);
  const std::size_t caret = BoundaryIndexOfByte(metrics, edit->edit.Caret());
  edit->scroll_x = ClampFieldScroll(edit->scroll_x, metrics.boundary_x[caret],
                                    metrics.boundary_x.back(), inner.w);
  const TextFieldView view{
      .text = edit->edit.Text(),
      .caret = edit->edit.Caret(),
      .anchor = edit->edit.Anchor(),
      .scroll_x = edit->scroll_x,
      .focused = edit->focused,
      .caret_visible = edit->blink.Visible(now),
      .password = false,
      .placeholder = {},
      .label = {},
      .composition = edit->composition,
  };
  DrawTextField(renderer, text, cache, rect, view, DefaultTextFieldStyle());
}
}  // namespace

auto DrawSheetPanel(SDL_Renderer* renderer, TextRenderer* text,
                    const Token& token, SheetField active,
                    const SheetText& fields, bool read_only,
                    TextFieldState* edit, TextFieldCache& cache, double now,
                    const SheetEquipView& equipment,
                    SheetEquipScrollbars* scrollbars) -> void {
  if (scrollbars != nullptr) {
    *scrollbars = SheetEquipScrollbars{};
  }
  if (renderer == nullptr || text == nullptr) {
    return;
  }
  int window_width = 0;
  int window_height = 0;
  if (!RenderSize(renderer, window_width, window_height)) {
    return;
  }
  const SheetPanelLayout panel_layout = ComputeSheetPanelLayout(
      static_cast<float>(window_width), static_cast<float>(window_height));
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
  const auto draw_field = [&](const SDL_FRect& rect, const std::string& label,
                              const std::string& value, bool hot) -> void {
    DrawSheetField(renderer, text, cache, now, rect, label, value, hot, edit);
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
               highlighted(field));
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
                   std::to_string(HitPointsPerLevel(
                       token.hit_die, EffectiveConModifier(token))),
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
    const SheetSpellsLayout spells_layout = ComputeSheetSpellsLayout(
        panel_layout, line_height, token.spells.size());
    const SDL_FRect slots_field{spells_layout.slots.x, spells_layout.slots.y,
                                spells_layout.slots.w, spells_layout.slots.h};
    draw_field(slots_field, std::string(strings::kSpellSlotsLabel),
               fields.spell_slots_raw, highlighted(SheetField::kSpellSlots));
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
    const SDL_FRect list_field{spells_layout.list.x, spells_layout.list.y,
                               spells_layout.list.w, spells_layout.list.h};
    draw_field(list_field, std::string(strings::kSpellListLabel) + " id",
               fields.spell_list_raw, highlighted(SheetField::kSpellList));
    cursor_y += kSheetFieldHeight + 10.0F;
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
    draw_field(SDL_FRect{column(col), grid_row(row), kSheetColumnWidth,
                         kSheetFieldHeight},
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
  draw_named(SheetField::kAbilityMode, std::string(strings::kSheetAbilityMode),
             fields.ability_mode);
  draw_named(SheetField::kSaveProficiencies,
             std::string(strings::kSheetSaveProficiencies),
             fields.save_proficiencies);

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

}  // namespace dnd
