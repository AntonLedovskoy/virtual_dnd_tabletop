#pragma once

#include <cstddef>
#include <optional>

#include "core/sheet.h"

namespace dnd {

// Геометрия листа персонажа в координатах окна отрисовки: одна для
// DrawSheetPanel и для попадания мышью, чтобы рамка поля и клик не
// расходились. Числа берутся из одних констант, разметка не зависит от SDL.
inline constexpr float kSheetPanelWidth = 640.0F;
inline constexpr float kSheetPanelHeight = 640.0F;
// Сетка из трёх колонок шагом 44 при высоте поля 24: метка рисуется на
// 20 px выше рамки и укладывается в промежуток.
inline constexpr float kSheetRowStep = 44.0F;
inline constexpr float kSheetFieldHeight = 24.0F;
inline constexpr float kSheetColumnWidth = 174.0F;
inline constexpr float kSheetColumnStep = 193.0F;
// Сколько известных заклинаний видно в списке страницы «Заклинания».
inline constexpr std::size_t kSheetSpellListVisibleRows = 12;

// Прямоугольник в координатах окна отрисовки.
struct SheetRect {
  float x = 0.0F;
  float y = 0.0F;
  float w = 0.0F;
  float h = 0.0F;
};

// Панель листа: центр окна, левый край содержимого и его ширина.
struct SheetPanelLayout {
  float x = 0.0F;
  float y = 0.0F;
  float width = 0.0F;
  float height = 0.0F;
  float left = 0.0F;
  float content_width = 0.0F;
};

[[nodiscard]] auto ComputeSheetPanelLayout(float window_width,
                                           float window_height)
    -> SheetPanelLayout;

// Строка сетки (три колонки) и широкая строка (на всю ширину содержимого)
// от верха панели. Ими пользуются и поля, и свободные подписи страницы.
[[nodiscard]] auto SheetGridRow(const SheetPanelLayout& panel, int row)
    -> float;
[[nodiscard]] auto SheetWideRow(const SheetPanelLayout& panel, int row)
    -> float;
[[nodiscard]] auto SheetColumn(const SheetPanelLayout& panel, int column)
    -> float;

// Страница «Заклинания»: поле ячеек и поле ввода id под списком известных.
// Позиция списка зависит от высоты строки текста и числа заклинаний (не
// больше kSheetSpellListVisibleRows; пустой список занимает одну строку).
struct SheetSpellsLayout {
  SheetRect slots;
  SheetRect list;
};

[[nodiscard]] auto ComputeSheetSpellsLayout(const SheetPanelLayout& panel,
                                            float line_height,
                                            std::size_t known_spells)
    -> SheetSpellsLayout;

// Поле листа на странице page_field. nullopt — поля на этой странице нет
// или это страница снаряжения: там не поля, а строки каталога.
[[nodiscard]] auto SheetFieldRect(const SheetPanelLayout& panel,
                                  SheetField page_field, SheetField field,
                                  float line_height, std::size_t known_spells)
    -> std::optional<SheetRect>;

struct SheetFieldHit {
  SheetField field = SheetField::kAc;
  SheetRect rect{};
};

// Поле листа под точкой на текущей странице; nullopt — мимо полей (заголовок,
// пустое место панели или страница снаряжения).
[[nodiscard]] auto SheetFieldAt(float window_width, float window_height,
                                float line_height, SheetField page_field,
                                std::size_t known_spells, float px, float py)
    -> std::optional<SheetFieldHit>;

// Страница «Снаряжение»: две колонки списков каталога.
struct SheetEquipLayout {
  float lists_top = 0.0F;
  float rows_top = 0.0F;
  float left_x = 0.0F;
  float right_x = 0.0F;
  float list_width = 0.0F;
  float row_height = 0.0F;
  float list_height = 0.0F;
};

[[nodiscard]] auto ComputeSheetEquipLayout(const SheetPanelLayout& panel,
                                           float line_height)
    -> SheetEquipLayout;

struct SheetEquipHit {
  bool armor = false;
  std::size_t row = 0;
};

// Строка каталога под точкой: колонка (оружие/доспехи) и индекс в полном
// списке с учётом прокрутки окна. nullopt — мимо строк.
[[nodiscard]] auto SheetEquipRowAt(const SheetEquipLayout& layout,
                                   std::size_t weapon_count,
                                   std::size_t armor_count,
                                   std::size_t weapon_scroll,
                                   std::size_t armor_scroll, float px, float py)
    -> std::optional<SheetEquipHit>;

}  // namespace dnd
