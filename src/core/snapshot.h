#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/aoe.h"
#include "core/encounter.h"
#include "core/grid_map.h"
#include "core/light.h"
#include "core/map_background.h"
#include "core/spell.h"
#include "core/token.h"

namespace dnd {

// Память тумана одной стороны: что она уже исследовала на этой карте.
// Видимое множество не хранится — оно пересчитывается при загрузке сцены,
// поэтому в файле и в сети достаточно исследованных клеток.
struct FogRecord {
  // Имя игрока; пустое — общий обзор партии до выбора персонажа.
  std::string owner;
  // По клеткам карты в порядке строк: 1 — клетка разведана.
  std::vector<std::uint8_t> explored;
};

// Полное авторитетное состояние мира: достаточно, чтобы собрать GameState
// заново — и для подключающихся клиентов, и для файлов сохранения.
struct GameSnapshot {
  GridMap map{1, 1};
  std::vector<Token> tokens;
  TokenId next_token_id = 1;
  Encounter encounter;
  // Шаблон области, который DM показывает столу.
  AoeTemplate aoe;
  // Картинка под сеткой: имя файла рядом с .exe, прозрачность и масштаб.
  MapBackground background;
  // Клетки, которые DM навсегда открыл столу: их видят все игроки, даже без
  // своего персонажа рядом. Хранятся в сцене, снимаются /reveal off.
  std::vector<Cell> revealed;
  // Туман игроков на этой сцене: переживает смену сцены, сохранение и отмену.
  std::vector<FogRecord> fog;
  // Игровые часы сцены: отдых и /time двигают их, состояния тикают по ним.
  int game_time_seconds = 0;
  // Когда начался последний длинный отдых; -1 — его ещё не было. По этому
  // времени сервер не даёт отдыхать чаще, чем раз в 16 часов.
  int last_long_rest_seconds = -1;
  // Длительные эффекты (10.3): области урона, туман, тьма, свет. Тикают в
  // начале хода токена, при входе в клетку и по игровому времени.
  std::vector<ActiveEffect> effects;
};

// Длительный эффект на сцене (область урона, туман, тьма, свет). Живёт в
// GameSnapshot::effects: участвует в тумане (свет/затемнение) и тикает уроном
// в начале хода токена и при входе в клетку эффекта (упрощение — повторный
// тик в тот же ход не отмечается, см. AGENTS.md).
struct ActiveEffect {
  std::string name;
  // 0 — без заклинателя (ручной эффект DM); иначе концентрация этого токена.
  TokenId caster = 0;
  Cell cell{};
  // Площадь эффекта: kNone — одиночная клетка (cell). Стены режут область так
  // же, как шаблон DM (core/aoe): дальний урон не уходит за стену.
  AoeTemplate aoe;
  std::string damage;  // пусто — без урона (туман, свет, «ускорение»).
  DamageType damage_type = DamageType::kNone;
  int save_dc = 0;  // 0 — спасброска при тике нет (урон всегда полный).
  Ability save_ability = Ability::kConstitution;
  int seconds =
      0;  // 0 — без срока (концентрация живёт по состоянию kConcentration).
  bool concentration = false;
  // Затемнение клетки эффекта: тьма перекрывает свет, туман — слабое.
  Obscurement obscurement = Obscurement::kNone;
  // Свет клетки эффекта (0 — не переопределяет; 1 — тусклый, 2 — яркий).
  std::uint8_t light_override = 0;
};

// Когда длительный эффект тикает уроном: в начале хода токена и при входе в
// клетку эффекта (d20 против цели в клетке эффекта/его площади).
enum class ActiveEffectTrigger : std::uint8_t {
  kTurnStart = 0,
  kEnter = 1,
};

}  // namespace dnd
