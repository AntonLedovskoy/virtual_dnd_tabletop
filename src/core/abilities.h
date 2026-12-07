#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/ability.h"
#include "core/token.h"

namespace dnd {

// Одна клетка — 5 футов (1,5 м), поэтому прыжок и груз считаются в футах и
// фунтах, а сетка округляет их до клеток.
inline constexpr int kFeetPerCell = 5;
// Перенос: 15 × Сила фунтов; толкание и подъём — вдвое больше (2024).
inline constexpr int kCarryPoundsPerStrength = 15;

// Модификатор характеристики: (значение − 10) / 2 с округлением вниз.
[[nodiscard]] auto AbilityModifier(int score) -> int;

// Полное имя для листа: Сила, Ловкость, …; короткое — для строк лога:
// СИЛ, ЛОВ, ТЕЛ, ИНТ, МДР, ХАР.
[[nodiscard]] auto AbilityName(Ability ability) -> std::string_view;
[[nodiscard]] auto AbilityShortName(Ability ability) -> std::string_view;

// Разбор характеристики по-русски или по-английски, полным именем или
// трёхбуквенным сокращением («СИЛ», «str»), без учёта регистра.
[[nodiscard]] auto ParseAbility(std::string_view text)
    -> std::optional<Ability>;

[[nodiscard]] auto IsSaveProficient(const Token& token, Ability ability)
    -> bool;

// Основа проверки характеристики: модификатор характеристики в режиме
// характеристик, иначе общий бонус проверок листа (`skill_bonus`).
[[nodiscard]] auto AbilityCheckBase(const Token& token, Ability ability) -> int;

// Итоговый бонус спасброска: модификатор и мастерство за владение в режиме
// характеристик, иначе ручной `save_bonus`; истощение вычитается в обоих.
[[nodiscard]] auto SaveBonus(const Token& token, Ability ability) -> int;

// Модификатор Телосложения для HP и лечения: из характеристики в режиме
// характеристик, иначе ручное поле листа.
[[nodiscard]] auto EffectiveConModifier(const Token& token) -> int;

// Бонус инициативы: модификатор Ловкости плюс поправка листа (в режиме
// характеристик), вне режима — только поправка листа; истощение вычитается.
[[nodiscard]] auto InitiativeBonus(const Token& token) -> int;

// КС заклинаний: 8 + мастерство + модификатор характеристики колдовства.
// До 10.3 характеристика одна на все заклинания — Интеллект.
[[nodiscard]] auto SpellSaveDc(const Token& token) -> int;

// Грузоподъёмность в фунтах: 15 × Сила (без характеристик — 10).
[[nodiscard]] auto CarryCapacityPounds(const Token& token) -> int;

// Длина прыжка в футах: с разбега — значение Силы, без разбега — половина
// (2024). Без режима характеристик остаются прежние 10 футов.
[[nodiscard]] auto JumpDistanceFeet(const Token& token, bool run_up) -> int;

// Список владений спасбросками в листе: «Телосложение, Мудрость». Пустая
// строка — ничего.
[[nodiscard]] auto FormatSaveMask(std::uint32_t mask) -> std::string;
// Разбор того же списка; «—», «нет», «off» и пустая строка дают 0.
[[nodiscard]] auto ParseSaveMask(std::string_view text)
    -> std::optional<std::uint32_t>;

}  // namespace dnd
