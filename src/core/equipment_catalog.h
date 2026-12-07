#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/content_parser.h"
#include "core/equipment.h"

namespace dnd {

// Схемы файла снаряжения: `[weapon id]` и `[armor id]`.
[[nodiscard]] auto EquipmentContentSchemas() -> std::span<const ContentSchema>;

struct EquipmentCatalog {
  std::vector<WeaponTemplate> weapons;
  std::vector<ArmorTemplate> armors;
};

// Проверяет записи файла: обязательные поля, кости, тип урона, диапазоны,
// ограничение Ловкости, требование Силы и уникальность id.
[[nodiscard]] auto ParseEquipmentCatalog(const ContentFile& file,
                                         std::string& error)
    -> std::optional<EquipmentCatalog>;

// Один шаг для библиотеки: текст файла → проверенные записи.
[[nodiscard]] auto ParseEquipmentContent(std::string_view text,
                                         std::string& error)
    -> std::optional<EquipmentCatalog>;

}  // namespace dnd
