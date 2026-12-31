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
  constexpr float width = 640.0F;
  constexpr float height = 640.0F;
  const float x = (static_cast<float>(window_width) - width) / 2.0F;
  const float y = (static_cast<float>(window_height) - height) / 2.0F;
  const SDL_FRect panel{x, y, width, height};
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  DrawPanelBox(renderer, panel, kModalBackground, kPanelBorder);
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
  const auto draw_field = [&](const SDL_FRect& rect, const std::string& label,
                              const std::string& value, bool hot) -> void {
    DrawSheetField(renderer, text, cache, now, rect, label, value, hot, edit);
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

    draw_field(ac_field, std::string(strings::kSheetAc), fields.ac,
               highlighted(SheetField::kAc));
    draw_field(speed_field, std::string(strings::kSheetSpeed), fields.speed,
               highlighted(SheetField::kSpeed));
    draw_field(initiative_field, std::string(strings::kSheetInitiative),
               fields.initiative, highlighted(SheetField::kInitiative));
    draw_field(swim_field, std::string(strings::kSheetSwim), fields.swim,
               highlighted(SheetField::kSwim));
    draw_field(climb_field, std::string(strings::kSheetClimb), fields.climb,
               highlighted(SheetField::kClimb));
    draw_field(attack_field, std::string(strings::kSheetAttack), fields.attack,
               highlighted(SheetField::kAttack));
    draw_field(save_field, std::string(strings::kSheetSave), fields.save,
               highlighted(SheetField::kSave));
    draw_field(temp_hp_field, std::string(strings::kSheetTempHp),
               fields.temp_hp, highlighted(SheetField::kTempHp));
    draw_field(hit_die_field, std::string(strings::kSheetHitDie),
               fields.hit_die, highlighted(SheetField::kHitDie));
    draw_field(con_field,
               std::string(SheetFieldLocked(fields, SheetField::kCon)
                               ? strings::kSheetConDerived
                               : strings::kSheetCon),
               fields.con, highlighted(SheetField::kCon));
    draw_field(range_field, std::string(strings::kSheetRange), fields.range,
               highlighted(SheetField::kRange));
    draw_field(darkvision_field, std::string(strings::kSheetDarkvision),
               fields.darkvision, highlighted(SheetField::kDarkvision));
    draw_field(max_hp_field, std::string(strings::kSheetMaxHp), fields.max_hp,
               highlighted(SheetField::kMaxHp));
    draw_field(auto_hp_field, std::string(strings::kSheetAutoHp),
               fields.auto_hp, highlighted(SheetField::kAutoHp));
    draw_field(hit_dice_count_field, std::string(strings::kSheetHitDiceCount),
               fields.hit_dice_count, highlighted(SheetField::kHitDiceCount));
    draw_field(damage_field, std::string(strings::kSheetDamage), fields.damage,
               highlighted(SheetField::kDamage));
    draw_field(resist_field, std::string(strings::kSheetResist), fields.resist,
               highlighted(SheetField::kResist));
    draw_field(vulnerable_field, std::string(strings::kSheetVulnerable),
               fields.vulnerable, highlighted(SheetField::kVulnerable));
    draw_field(immune_field, std::string(strings::kSheetImmune), fields.immune,
               highlighted(SheetField::kImmune));
    draw_field(notes_field, std::string(strings::kSheetNotes), fields.notes,
               highlighted(SheetField::kNotes));
    draw_field(skill_field,
               std::string(SheetFieldLocked(fields, SheetField::kSkill)
                               ? strings::kSheetSkillDerived
                               : strings::kSheetSkill),
               fields.skill, highlighted(SheetField::kSkill));
    draw_field(proficiencies_field, std::string(strings::kSheetProficiencies),
               fields.proficiencies, highlighted(SheetField::kProficiencies));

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
    draw_field(slots_field, std::string(strings::kSpellSlotsLabel),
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
    draw_field(list_field, std::string(strings::kSpellListLabel) + " id",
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
        equipment.weapon_row, active == SheetField::kEquipWeapon,
        scrollbars != nullptr ? &scrollbars->weapons : nullptr);
    const float right_end =
        DrawEquipList(renderer, text, left + list_width + 20.0F, lists_top,
                      list_width, strings::kSheetArmors, armor_rows,
                      armor_equipped, equipment.armor_scroll,
                      equipment.armor_row, active == SheetField::kEquipArmor,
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
    draw_field(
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
  draw_field(SDL_FRect{left, grid_row(2), column_width, field_height},
             std::string(strings::kSheetAbilityMode), fields.ability_mode,
             highlighted(SheetField::kAbilityMode));
  draw_field(SDL_FRect{left, grid_row(3), content_width, field_height},
             std::string(strings::kSheetSaveProficiencies),
             fields.save_proficiencies,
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

}  // namespace dnd
