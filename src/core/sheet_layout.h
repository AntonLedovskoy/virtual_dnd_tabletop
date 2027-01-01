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
// Сетка из трёх колонок шагом 56 при высоте поля 24: метка рисуется на
// 20 px выше рамки, между рамкой строки и меткой следующей строки остаётся
// свободный промежуток, и строки не наезжают друг на друга.
inline constexpr float kSheetRowStep = 56.0F;
inline constexpr float kSheetFieldHeight = 24.0F;
inline constexpr float kSheetLabelOffset = 20.0F;
inline constexpr float kSheetColumnWidth = 174.0F;
inline constexpr float kSheetColumnStep = 193.0F;
// Верх сетки и широких строк от верха панели: шесть строк сетки (поля 0..5),
// под ними шесть широких строк на всю ширину содержимого.
inline constexpr float kSheetGridTop = 96.0F;
inline constexpr float kSheetWideTop = kSheetGridTop + (6.0F * kSheetRowStep);
inline constexpr float kSheetWideStep = 56.0F;
// Шапка панели (заголовок и строка сводки) и подсказка внизу не листаются:
// содержимое страницы прокручивается между ними.
inline constexpr float kSheetViewportTop = 72.0F;
inline constexpr float kSheetFooterHeight = 56.0F;
// Сколько известных заклинаний видно в списке страницы «Заклинания».
inline constexpr std::size_t kSheetSpellListVisibleRows = 12;

// Прямоугольник в координатах окна отрисовки.
struct SheetRect {
  float x = 0.0F;
  float y = 0.0F;
  float w = 0.0F;
  float h = 0.0F;
};

// Панель листа: центр окна, левый край содержимого, его ширина и прокрутка
// содержимого страницы в пикселях (0 — страница показана с начала).
struct SheetPanelLayout {
  float x = 0.0F;
  float y = 0.0F;
  float width = 0.0F;
  float height = 0.0F;
  float left = 0.0F;
  float content_width = 0.0F;
  float scroll = 0.0F;
};

[[nodiscard]] auto ComputeSheetPanelLayout(float window_width,
                                           float window_height,
                                           float scroll = 0.0F)
    -> SheetPanelLayout;

// Видимая область содержимого: между шапкой и подсказкой внизу панели.
// Полосы прокрутки и клип полей опираются на неё.
[[nodiscard]] auto SheetViewport(const SheetPanelLayout& panel) -> SheetRect;

// Строка сетки (три колонки) и широкая строка (на всю ширину содержимого)
// от верха панели. Ими пользуются и поля, и свободные подписи страницы.
[[nodiscard]] auto SheetGridRow(const SheetPanelLayout& panel, int row)
    -> float;
[[nodiscard]] auto SheetWideRow(const SheetPanelLayout& panel, int row)
    -> float;
[[nodiscard]] auto SheetColumn(const SheetPanelLayout& panel, int column)
    -> float;

// Нижняя граница содержимого страницы при scroll = 0, от верха панели:
// по ней считается прокрутка («добавить скролбар по необходимости»).
[[nodiscard]] auto SheetContentBottom(SheetField page_field, float line_height,
                                      std::size_t known_spells) -> float;

// Наибольшая прокрутка страницы в пикселях: 0 — содержимое влезает целиком.
[[nodiscard]] auto SheetMaxScroll(const SheetPanelLayout& panel,
                                  SheetField page_field, float line_height,
                                  std::size_t known_spells) -> float;

// Прокрутка, при которой поле вместе с подписью над ним видно целиком:
// выбор клавишами приводит страницу к активному полю.
[[nodiscard]] auto SheetScrollForField(const SheetPanelLayout& panel,
                                       SheetField page_field, SheetField field,
                                       float line_height,
                                       std::size_t known_spells) -> float;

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

// Поле листа под точкой на текущей странице; nullopt — мимо полей (шапка,
// подсказка, пустое место панели или страница снаряжения). scroll — та же
// прокрутка, что и у отрисовки.
[[nodiscard]] auto SheetFieldAt(float window_width, float window_height,
                                float line_height, SheetField page_field,
                                std::size_t known_spells, float scroll,
                                float px, float py)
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
