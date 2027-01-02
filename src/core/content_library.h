#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/bestiary.h"
#include "core/class_catalog.h"
#include "core/equipment.h"
#include "core/spell_catalog.h"

namespace dnd {

// Контент — ассет рядом с .exe: его читают и хост, и клиент, и редактор.
inline constexpr std::string_view kShippedMonsterContent =
    "assets/content/monsters.dndcontent";
inline constexpr std::string_view kLocalMonsterContent =
    "assets/content/local/monsters.dndcontent";
inline constexpr std::string_view kShippedEquipmentContent =
    "assets/content/equipment.dndcontent";
inline constexpr std::string_view kLocalEquipmentContent =
    "assets/content/local/equipment.dndcontent";
inline constexpr std::string_view kShippedSpellContent =
    "assets/content/spells.dndcontent";
inline constexpr std::string_view kLocalSpellContent =
    "assets/content/local/spells.dndcontent";

inline constexpr std::string_view kShippedClassContent =
    "assets/content/classes.dndcontent";
inline constexpr std::string_view kLocalClassContent =
    "assets/content/local/classes.dndcontent";

struct ContentLibrary {
  OriginCatalog origins;
  std::vector<ClassTemplate> classes;
  // Встроенный набор, перекрытый записями файлов по `id`.
  std::vector<MonsterTemplate> monsters;
  std::vector<WeaponTemplate> weapons;
  std::vector<ArmorTemplate> armors;
  std::vector<SpellTemplate> spells;
  // Пусто — всё прочитано. Иначе предупреждение для шапки панели `B` и
  // технического журнала: стол работает на встроенном наборе.
  std::string warning;
};

// Фиксированный список файлов, а не обход каталога: лишний или
// переименованный файл не читается, поэтому старый ассет после обновления
// ничего не ломает. Порядок слияния: встроенное → поставка → local.
[[nodiscard]] auto LoadContentLibrary(const std::filesystem::path& base)
    -> ContentLibrary;

}  // namespace dnd