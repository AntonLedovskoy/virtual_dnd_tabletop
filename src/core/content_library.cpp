#include "core/content_library.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <utility>

#include "core/equipment_catalog.h"
#include "core/monster_catalog.h"
#include "core/spell_catalog.h"
#include "default_classes.h"

namespace dnd {
namespace {

struct ContentFileSpec {
  std::string_view path;
  bool required;
};

auto ReadFile(const std::filesystem::path& path, std::string& text) -> bool {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return false;
  }
  text.assign(std::istreambuf_iterator<char>(file),
              std::istreambuf_iterator<char>());
  return !file.bad();
}

template <typename T>
auto MergeById(std::vector<T>& target, std::vector<T> source) -> void {
  for (T& entry : source) {
    const auto existing = std::find_if(
        target.begin(), target.end(),
        [&entry](const T& other) -> bool { return other.id == entry.id; });
    if (existing != target.end()) {
      *existing = std::move(entry);
    } else {
      target.push_back(std::move(entry));
    }
  }
}

auto AppendMergeError(ContentLibrary& library, const ContentFileSpec& spec,
                      const std::string& error) -> void {
  if (library.warning.empty()) {
    library.warning = std::string(spec.path) + ": " + error;
  }
}

auto LoadMonsters(ContentLibrary& library, const std::filesystem::path& base,
                  const ContentFileSpec& spec) -> void {
  const std::filesystem::path path = base / std::string(spec.path);
  std::string text;
  if (!ReadFile(path, text)) {
    if (spec.required && library.warning.empty()) {
      library.warning =
          std::string(spec.path) + " не найден — встроенный бестиарий";
    }
    return;
  }
  std::string error;
  auto monsters = ParseMonsterContent(text, error);
  if (!monsters.has_value()) {
    AppendMergeError(library, spec, error);
    return;
  }
  MergeById(library.monsters, std::move(*monsters));
}

auto LoadEquipment(ContentLibrary& library, const std::filesystem::path& base,
                   const ContentFileSpec& spec) -> void {
  const std::filesystem::path path = base / std::string(spec.path);
  std::string text;
  if (!ReadFile(path, text)) {
    if (spec.required && library.warning.empty()) {
      library.warning =
          std::string(spec.path) + " не найден — встроенное снаряжение";
    }
    return;
  }
  std::string error;
  auto catalog = ParseEquipmentContent(text, error);
  if (!catalog.has_value()) {
    AppendMergeError(library, spec, error);
    return;
  }
  MergeById(library.weapons, std::move(catalog->weapons));
  MergeById(library.armors, std::move(catalog->armors));
}

auto LoadSpells(ContentLibrary& library, const std::filesystem::path& base,
                const ContentFileSpec& spec) -> void {
  const std::filesystem::path path = base / std::string(spec.path);
  std::string text;
  if (!ReadFile(path, text)) {
    if (spec.required && library.warning.empty()) {
      library.warning =
          std::string(spec.path) + " не найден — встроенные заклинания";
    }
    return;
  }
  std::string error;
  auto catalog = ParseSpellContent(text, error);
  if (!catalog.has_value()) {
    AppendMergeError(library, spec, error);
    return;
  }
  MergeById(library.spells, std::move(catalog->spells));
}

auto LoadClasses(ContentLibrary& library, const std::filesystem::path& base,
                 const ContentFileSpec& spec) -> void {
  std::string error;
  std::string text;
  if (!ReadFile(base / spec.path, text)) {
    if (spec.required) {
      AppendMergeError(library, spec, "файл не найден — встроенные классы");
    }
  } else if (auto classes = ParseClassContent(text, error, library.classes,
                                              &library.origins)) {
    library.classes = std::move(*classes);
  } else {
    AppendMergeError(library, spec, error);
  }
}

// Тип файла контента определяется по имени спецификации: монстры, снаряжение
// и заклинания лежат в отдельных файлах с одним ключом секции — незнакомый
// тип секции внутри файла отсекает парсер по его схеме.
auto ContentKind(std::string_view path) -> std::string_view {
  if (path == kShippedClassContent || path == kLocalClassContent) {
    return "class";
  }
  if (path == kShippedSpellContent || path == kLocalSpellContent) {
    return "spell";
  }
  if (path == kShippedEquipmentContent || path == kLocalEquipmentContent) {
    return "equipment";
  }
  return "monster";
}

}  // namespace

auto LoadContentLibrary(const std::filesystem::path& base) -> ContentLibrary {
  ContentLibrary library;
  library.monsters = DefaultBestiary();
  library.weapons = DefaultWeapons();
  library.armors = DefaultArmors();
  library.spells = DefaultSpells();
  std::string error;
  if (auto defaults =
          ParseClassContent(kDefaultClassText, error, {}, &library.origins)) {
    library.classes = std::move(*defaults);
  } else {
    AppendMergeError(library, {kShippedClassContent, true}, error);
  }
  constexpr std::array<ContentFileSpec, 8> files{
      {
          ContentFileSpec{.path = kShippedMonsterContent, .required = true},
          ContentFileSpec{.path = kLocalMonsterContent, .required = false},
          ContentFileSpec{.path = kShippedEquipmentContent, .required = true},
          ContentFileSpec{.path = kLocalEquipmentContent, .required = false},
          ContentFileSpec{.path = kShippedSpellContent, .required = true},
          ContentFileSpec{.path = kLocalSpellContent, .required = false},
          ContentFileSpec{.path = kShippedClassContent, .required = true},
          ContentFileSpec{.path = kLocalClassContent, .required = false},
      },
  };
  for (const ContentFileSpec& spec : files) {
    const std::string_view kind = ContentKind(spec.path);
    if (kind == "equipment") {
      LoadEquipment(library, base, spec);
    } else if (kind == "spell") {
      LoadSpells(library, base, spec);
    } else if (kind == "class") {
      LoadClasses(library, base, spec);
    } else {
      LoadMonsters(library, base, spec);
    }
  }
  return library;
}

}  // namespace dnd