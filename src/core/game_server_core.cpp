#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <utility>

#include "core/abilities.h"
#include "core/attack.h"
#include "core/clock.h"
#include "core/conditions.h"
#include "core/dice.h"
#include "core/game_server.h"
#include "core/levels.h"
#include "core/movement.h"
#include "core/ownership.h"
#include "core/player_name.h"
#include "core/scene_light.h"
#include "core/server_text.h"
#include "core/skills.h"
#include "core/spell.h"
#include "core/units.h"

namespace dnd {

namespace {
constexpr int kMaxDiceCount = 20;

constexpr int kMinDiceSides = 2;

constexpr int kMaxDiceSides = 100;

constexpr std::size_t kMaxChatLength = 256;

constexpr std::size_t kMaxTokenName = 64;

constexpr std::size_t kMaxNotes = 512;

constexpr std::size_t kMaxDamageExpression = 64;

constexpr std::size_t kMaxRollLabel = 64;

constexpr int kMaxHp = 1000000;

constexpr int kMaxAc = 1000;

constexpr int kMaxSpeed = 1000;

constexpr int kMaxBonus = 100;

constexpr int kMaxTempHp = 1000;

constexpr std::size_t kMaxConditions = 16;

constexpr std::size_t kMaxConditionLength = 32;
}  // namespace

GameServer::GameServer(const GameSnapshot& snapshot, int sight_radius,
                       std::uint32_t rng_seed)
    : state_(snapshot),
      weapons_(DefaultWeapons()),
      armors_(DefaultArmors()),
      party_fog_(state_.Map().Width(), state_.Map().Height()),
      sight_radius_(sight_radius),
      rng_(rng_seed) {
  RestoreFog(snapshot.fog);
  RecomputeFog();
}

auto GameServer::SetEquipmentCatalog(std::vector<WeaponTemplate> weapons,
                                     std::vector<ArmorTemplate> armors)
    -> void {
  weapons_ = std::move(weapons);
  armors_ = std::move(armors);
}

auto GameServer::Reset(GameSnapshot snapshot) -> void {
  const std::vector<FogRecord> records = std::move(snapshot.fog);
  snapshot.fog.clear();
  state_ = GameState(std::move(snapshot));
  // Мир заменён: старые слепки вида описывают другую карту и токены.
  sent_views_.clear();
  pending_opportunities_.clear();
  RestoreFog(records);
  RecomputeFog();
}

auto GameServer::HandleCommand(const Command& command, const std::string& actor,
                               bool can_control_all) -> CommandOutcome {
  return std::visit(
      [&](const auto& cmd) -> CommandOutcome {
        using T = std::decay_t<decltype(cmd)>;
        if constexpr (std::is_same_v<T, MoveToken>) {
          return HandleMove(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, Say>) {
          return HandleSay(cmd, actor);
        } else if constexpr (std::is_same_v<T, RollDice>) {
          return HandleRoll(cmd, actor);
        } else if constexpr (std::is_same_v<T, RollExpression>) {
          return HandleRollExpression(cmd, actor);
        } else if constexpr (std::is_same_v<T, AddToken>) {
          return HandleAddToken(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, RemoveToken>) {
          return HandleRemoveToken(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenHp>) {
          return HandleSetHp(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetInitiative>) {
          return HandleSetInitiative(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, ClaimToken>) {
          return HandleClaimToken(cmd, actor);
        } else if constexpr (std::is_same_v<T, ReleaseToken>) {
          return HandleReleaseToken(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenOwner>) {
          return HandleSetTokenOwner(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, RenameToken>) {
          return HandleRenameToken(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenMaxHp>) {
          return HandleSetTokenMaxHp(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenColor>) {
          return HandleSetTokenColor(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenPortrait>) {
          return HandleSetTokenPortrait(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetTokenLight>) {
          return HandleSetTokenLight(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, UpdateTokenSheet>) {
          return HandleUpdateTokenSheet(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, UpdateTokenCombat>) {
          return HandleUpdateTokenCombat(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, StartEncounter>) {
          return HandleStartEncounter(can_control_all);
        } else if constexpr (std::is_same_v<T, EndEncounter>) {
          return HandleEndEncounter(can_control_all);
        } else if constexpr (std::is_same_v<T, SetEncounterComposition>) {
          return HandleSetEncounterComposition(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SetAoe>) {
          return HandleSetAoe(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, AttackToken>) {
          return HandleAttack(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, DamageToken>) {
          return HandleDamage(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, HealToken>) {
          return HandleHeal(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, RestParty>) {
          return HandleRest(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, FallToken>) {
          return HandleFall(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, AdvanceTime>) {
          return HandleAdvanceTime(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, AoeDamage>) {
          return HandleAoeDamage(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, DeathSave>) {
          return HandleDeathSave(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, Stabilize>) {
          return HandleStabilize(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, PingAt>) {
          return HandlePing(cmd, actor);
        } else if constexpr (std::is_same_v<T, SetMapBackground>) {
          return HandleSetMapBackground(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, RevealArea>) {
          return HandleReveal(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, HideArea>) {
          return HandleHide(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, ClearRevealed>) {
          return HandleClearRevealed(can_control_all);
        } else if constexpr (std::is_same_v<T, AwardXp>) {
          return HandleAwardXp(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, UseTurnAction>) {
          return HandleUseTurnAction(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SkillCheck>) {
          return HandleSkillCheck(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, EquipWeapon>) {
          return HandleEquipWeapon(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetArmor>) {
          return HandleSetArmor(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetShield>) {
          return HandleSetShield(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SelectAttack>) {
          return HandleSelectAttack(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, AddSpell>) {
          return HandleAddSpell(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, CastSpell>) {
          return HandleCastSpell(cmd, actor, can_control_all);
        } else if constexpr (std::is_same_v<T, SetInspiration>) {
          return HandleSetInspiration(cmd, can_control_all);
        } else if constexpr (std::is_same_v<T, SpendInspiration>) {
          return HandleSpendInspiration(cmd, actor, can_control_all);
        } else {
          return HandleNextTurn(can_control_all);
        }
      },
      command);
}

auto GameServer::CanControl(const Token& token, const std::string& actor,
                            bool can_control_all) -> bool {
  if (can_control_all) {
    return true;
  }
  // Персонажи заблокированы, пока их кто-нибудь не заберёт. У монстров и NPC
  // владелец всегда DM, поэтому свободными они не бывают.
  if (token.kind == TokenKind::kPlayer && token.owner.empty()) {
    return false;
  }
  if (token.owner.empty()) {
    return true;
  }
  return SamePlayerName(token.owner, actor);
}

auto GameServer::FindWeapon(std::string_view id) const
    -> const WeaponTemplate* {
  for (const WeaponTemplate& weapon : weapons_) {
    if (weapon.id == id) {
      return &weapon;
    }
  }
  return nullptr;
}

auto GameServer::FindArmor(std::string_view id) const -> const ArmorTemplate* {
  for (const ArmorTemplate& armor : armors_) {
    if (armor.id == id) {
      return &armor;
    }
  }
  return nullptr;
}

auto GameServer::IsPartyVisible(Cell cell) const -> bool {
  return party_fog_.IsVisible(cell) || state_.IsRevealed(cell);
}

auto GameServer::PlayerFog(std::string_view actor) const -> const FogOfWar* {
  const std::string key = PlayerNameKey(actor);
  const auto it = fogs_.find(key);
  if (it == fogs_.end()) {
    return nullptr;
  }
  // Туман прошлой партии не должен закрывать общий обзор: пока у игрока нет
  // персонажа, он видит то же, что и вся партия.
  if (!character_owners_.contains(key)) {
    return nullptr;
  }
  return &it->second;
}

auto GameServer::Snapshot() const -> GameSnapshot {
  GameSnapshot snapshot = state_.Snapshot();
  snapshot.fog = FogRecords();
  return snapshot;
}

auto GameServer::FindToken(TokenId id) const -> const Token* {
  for (const Token& token : state_.Tokens()) {
    if (token.id == id) {
      return &token;
    }
  }
  return nullptr;
}

auto GameServer::RestoreFog(const std::vector<FogRecord>& records) -> void {
  const int width = state_.Map().Width();
  const int height = state_.Map().Height();
  const auto cells =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  fogs_.clear();
  party_fog_ = FogOfWar(width, height);
  for (const FogRecord& record : records) {
    // Снимок другой карты: исследованное некуда переносить, начинаем заново.
    if (record.explored.size() != cells) {
      continue;
    }
    FogOfWar fog(width, height);
    fog.Restore(FogSnapshot{
        .width = width,
        .height = height,
        .explored = record.explored,
    });
    if (record.owner.empty()) {
      party_fog_ = std::move(fog);
    } else {
      fogs_.insert_or_assign(PlayerNameKey(record.owner), std::move(fog));
    }
  }
}

auto GameServer::FogRecords() const -> std::vector<FogRecord> {
  std::vector<FogRecord> records;
  records.reserve(fogs_.size() + 1);
  records.push_back(FogRecord{.owner = {}, .explored = party_fog_.Explored()});
  for (const auto& [owner, fog] : fogs_) {
    records.push_back(FogRecord{.owner = owner, .explored = fog.Explored()});
  }
  return records;
}

auto GameServer::RecomputeFog() -> void {
  // Свет сцены считается один раз: свойства клеток плюс свет всех токенов.
  // Он же нужен атакам: дым и тьма закрывают взгляд (core/conditions).
  light_ = ComputeLightField(state_.Map(), TokenLightSources(state_.Tokens()));
  const auto observer = [](const Token& token) -> Observer {
    return Observer{.cell = token.cell,
                    .darkvision_cells = token.darkvision_cells,
                    .blinded = HasCondition(token, kBlinded)};
  };
  // Слепой, лежачий без сознания и мёртвый персонаж обзора не даёт.
  const auto sees = [](const Token& token) -> bool {
    return !HasCondition(token, kBlinded) &&
           !HasCondition(token, kUnconscious) && !HasCondition(token, kDead);
  };

  std::map<std::string, std::vector<Observer>, std::less<>> observers;
  std::vector<Observer> party_observers;
  character_owners_.clear();
  for (const Token& token : state_.Tokens()) {
    if (token.kind != TokenKind::kPlayer) {
      continue;
    }
    // Владелец персонажа остаётся владельцем и тогда, когда персонаж ослеплён,
    // без сознания или мёртв: такой игрок смотрит в свой пустой туман, а не
    // получает партийный обзор. Взятые DM-ом персонажи тумана игрока не
    // создают: DM видит весь стол, а партийный обзор их видит как обычных.
    const bool player_owned =
        !token.owner.empty() && !SamePlayerName(token.owner, kDmOwner);
    if (player_owned) {
      character_owners_.insert(PlayerNameKey(token.owner));
    }
    if (!sees(token)) {
      continue;
    }
    party_observers.push_back(observer(token));
    if (player_owned) {
      observers[PlayerNameKey(token.owner)].push_back(observer(token));
    }
  }

  const std::vector<Cell>& revealed = state_.Revealed();
  party_fog_.Recompute(state_.Map(), party_observers, light_, sight_radius_);
  party_fog_.Reveal(revealed);
  // Игрок без персонажа больше не видит клетку, но помнит исследованное.
  for (auto& [owner, fog] : fogs_) {
    const auto it = observers.find(owner);
    fog.Recompute(state_.Map(),
                  it == observers.end() ? std::vector<Observer>{} : it->second,
                  light_, sight_radius_);
    fog.Reveal(revealed);
  }
  for (const std::string& owner : character_owners_) {
    if (fogs_.contains(owner)) {
      continue;
    }
    FogOfWar fog(state_.Map().Width(), state_.Map().Height());
    const auto it = observers.find(owner);
    fog.Recompute(state_.Map(),
                  it == observers.end() ? std::vector<Observer>{} : it->second,
                  light_, sight_radius_);
    fog.Reveal(revealed);
    fogs_.emplace(owner, std::move(fog));
  }
}

auto GameServer::FindSpell(std::string_view spell_id) const
    -> const SpellTemplate* {
  const auto it = std::find_if(spells_.begin(),  // NOLINT(modernize-use-ranges)
                               spells_.end(),    // NOLINT(modernize-use-ranges)
                               [&spell_id](const SpellTemplate& entry) -> bool {
                                 return entry.id == spell_id;
                               });
  return it == spells_.end() ? nullptr : &*it;
}

auto GameServer::SetSpellCatalog(std::vector<SpellTemplate> spells) -> void {
  spells_ = std::move(spells);
}

}  // namespace dnd
