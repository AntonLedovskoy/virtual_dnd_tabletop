#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/content_parser.h"
#include "core/spell.h"

namespace dnd {

// Запись библиотеки: стабильный `id` живёт только здесь, в снимок и протокол
// попадает копия SpellProfile (как оружие и доспех в этапе 10.2).
struct SpellTemplate {
  std::string id;
  SpellProfile profile;
  std::string notes;
};

// Схемы файла контента: секция `[spell id]` перечисляет все ключи, поэтому
// незнакомый ключ — ошибка парсера (как у монстров и снаряжения).
[[nodiscard]] auto SpellContentSchemas() -> std::span<const ContentSchema>;

struct SpellCatalog {
  std::vector<SpellTemplate> spells;
};

// Проверяет записи файла: обязательные поля, уровни, кости, типы урона,
// дистанции, площадь, усиление ячейкой и уникальность id.
[[nodiscard]] auto ParseSpellCatalog(const ContentFile& file,
                                     std::string& error)
    -> std::optional<SpellCatalog>;

// Один шаг для библиотеки: текст файла → проверенные записи.
[[nodiscard]] auto ParseSpellContent(std::string_view text, std::string& error)
    -> std::optional<SpellCatalog>;

// Встроенный набор — по одному заклинанию на каждое свойство (заговор, атака,
// спасбросок, лечение, состояние, концентрация, область, усиление, заговор
// света для тумана). SRD-таблицы придут отдельным файлом с атрибуцией.
[[nodiscard]] auto DefaultSpells() -> const std::vector<SpellTemplate>&;

}  // namespace dnd