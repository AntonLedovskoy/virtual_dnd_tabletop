#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ability.h"
#include "core/spell.h"
#include "core/token.h"

namespace dnd {

// Поля листа персонажа. Порядок задаёт обход клавишами: страница «Основное»
// (0..21) и страница «Характеристики» (22..29). Новые поля добавляются в
// конец страницы, чтобы номера старых не сдвигались.
enum class SheetField : std::uint8_t {
  kAc = 0,
  kSpeed = 1,
  kSwim = 2,
  kClimb = 3,
  kInitiative = 4,
  kAttack = 5,
  kSave = 6,
  kTempHp = 7,
  kHitDie = 8,
  kCon = 9,
  kRange = 10,
  kDarkvision = 11,
  kMaxHp = 12,
  kAutoHp = 13,
  kHitDiceCount = 14,
  kDamage = 15,
  kResist = 16,
  kVulnerable = 17,
  kImmune = 18,
  kNotes = 19,
  kSkill = 20,
  kProficiencies = 21,
  kStrength = 22,
  kDexterity = 23,
  kConstitution = 24,
  kIntelligence = 25,
  kWisdom = 26,
  kCharisma = 27,
  kAbilityMode = 28,
  kSaveProficiencies = 29,
  // Страница «Снаряжение»: списки каталога, выбор строки — стрелками.
  kEquipWeapon = 30,
  kEquipArmor = 31,
  // Страница «Заклинания» (10.3): текст ячеек и список известных (выбор из
  // библиотеки — панель Z и /cast; лист не ищет в каталоге — упрощение).
  kSpellSlots = 32,
  kSpellList = 33,
};
inline constexpr int kSheetFieldCount = 34;

enum class SheetPage : std::uint8_t {
  kMain = 0,
  kAbilities = 1,
  kEquipment = 2,
  kSpells = 3,
};
inline constexpr int kSheetPageCount = 4;

// Текстовые поля листа в том виде, как они введены в панели. Разбор не знает
// про SDL, поэтому лист тестируется без окна.
struct SheetText {
  std::string ac;
  std::string speed;
  std::string swim;
  std::string climb;
  std::string initiative;
  std::string attack;
  std::string save;
  std::string temp_hp;
  std::string hit_die;
  std::string con;
  std::string range;
  std::string darkvision;
  std::string max_hp;
  std::string auto_hp;
  std::string hit_dice_count;
  std::string damage;
  std::string resist;
  std::string vulnerable;
  std::string immune;
  std::string notes;
  std::string skill;
  std::string proficiencies;
  std::string strength;
  std::string dexterity;
  std::string constitution;
  std::string intelligence;
  std::string wisdom;
  std::string charisma;
  std::string ability_mode;
  std::string save_proficiencies;
  // Текст поля «Ячейки» листа: «1:4 2:3» — максимум и расход на уровень.
  std::string spell_slots_raw;
  // Текст поля «Заклинания» листа: id заклинания для добавления в книгу по
  // Enter (список известных показывает панель U; лист — только ввод id).
  std::string spell_list_raw;
};

// Разобранные и проверенные поля: одна проверка для стола и редактора.
struct SheetValues {
  int ac = 0;
  int speed = 0;
  int swim = 0;
  int climb = 0;
  int attack = 0;
  int save = 0;
  int initiative = 0;
  int temp_hp = 0;
  int hit_die = 0;
  int con = 0;
  int attack_range = 0;
  // Максимум HP, режим «по костям» и число костей монстра.
  int max_hp = 0;
  bool auto_hp = false;
  int hit_dice_count = 0;
  // Тёмное зрение в метрах: в токене оно хранится в клетках.
  int darkvision = 0;
  // Общий модификатор проверок и маска владений навыками.
  int skill = 0;
  std::uint32_t proficiencies = 0;
  std::string damage;
  std::string notes;
  std::uint32_t resist = 0;
  std::uint32_t vulnerable = 0;
  std::uint32_t immune = 0;
  // Характеристики, режим расчёта по ним и маска владений спасбросками.
  AbilityScores abilities{};
  bool ability_mode = false;
  std::uint32_t save_proficiencies = 0;
  // Ячейки заклинаний (10.3): текст «1:4 2:3» из поля листа; разбор опционален
  // (пустое поле — нули, валидация used <= max в ParseSheetValues).
  std::array<int, kMaxSpellSlots> slot_max{};
  std::array<int, kMaxSpellSlots> slot_used{};
  bool slots_parsed = false;
};

// Разбор текста ячеек «1:4 2:3»: пусто — нули; уровень 1..9, used <= max.
// Возвращает nullopt при некорректной паре (отрицательные, used > max).
[[nodiscard]] auto ParseSpellSlots(std::string_view text,
                                   std::array<int, kMaxSpellSlots>& slots_max,
                                   std::array<int, kMaxSpellSlots>& slots_used)
    -> bool;
// Текст для карточки токена и панели Z: «1:4 2:3» для уровней с max > 0,
// иначе «нет ячеек».
[[nodiscard]] auto FormatSpellSlots(const std::array<int, kMaxSpellSlots>& max,
                                    const std::array<int, kMaxSpellSlots>& used)
    -> std::string;

// Причина отказа разбора: текст показывает слой интерфейса.
enum class SheetError : std::uint8_t {
  kNone = 0,
  kNumber,
  kHitDie,
  kCon,
  kRange,
  kDarkvision,
  kMaxHp,
  kAutoHp,
  kHitDiceCount,
  kDamage,
  kDamageType,
  kSkill,
  kProficiency,
  kAbilityScore,
  kAbilityMode,
  kSaveProficiency,
  kSpellSlots,
};

// Заполняет текстовые поля из токена: лист открывается с текущими числами.
// В режиме характеристик модификатор Телосложения показывается выведенным из
// значения характеристики, чтобы выключение режима оставило верное число.
[[nodiscard]] auto FormatSheetText(const Token& token) -> SheetText;

// Разбор и проверка всех полей. kNone — успех, иначе какое поле неверно.
[[nodiscard]] auto ParseSheetValues(const SheetText& text, SheetValues& values)
    -> SheetError;

// Применяет проверенные значения к токену (редактор). Максимум HP в авто-
// режиме пересчитывается по костям; временные HP не складываются.
auto ApplySheetValues(Token& token, const SheetValues& values) -> void;

// Указатель на строку поля для посимвольного ввода; nullptr — поле не
// текстовое (переключатель).
[[nodiscard]] auto SheetFieldText(SheetText& text, SheetField field)
    -> std::string*;

// Предел длины текстового поля в байтах UTF-8; 0 — поле не текстовое.
[[nodiscard]] auto SheetFieldTextLimit(SheetField field) -> std::size_t;

struct SheetNumberBounds {
  int minimum = 0;
  int maximum = 0;
  bool allow_negative = false;
};

// Границы числового поля для посимвольного ввода; nullopt — поле не число
// (кость хитов набирается отдельно, у неё свой разбор).
[[nodiscard]] auto SheetFieldBounds(SheetField field)
    -> std::optional<SheetNumberBounds>;

// В режиме характеристик «Телосложение» и «Проверки» выводятся из значений
// и не правятся вручную: поле только для чтения.
[[nodiscard]] auto SheetFieldLocked(const SheetText& text, SheetField field)
    -> bool;

[[nodiscard]] auto SheetPageOf(SheetField field) -> SheetPage;
[[nodiscard]] auto FirstSheetField(SheetPage page) -> SheetField;
// Соседнее поле по общему порядку страниц; delta — шаг вперёд или назад.
// Страница выводится из самого поля, поэтому Tab перелистывает её сам.
[[nodiscard]] auto StepSheetField(SheetField field, int delta) -> SheetField;
[[nodiscard]] auto NextSheetPage(SheetPage page, int delta) -> SheetPage;

}  // namespace dnd
