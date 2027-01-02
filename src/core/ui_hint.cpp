#include "core/ui_hint.h"

namespace dnd {

auto BottomHints(const HintContext& context) -> std::vector<Hint> {
  switch (context.mode) {
    case HintMode::kAoe:
      return {Hint::kAoeKeys};
    case HintMode::kSheet:
      return {context.is_dm ? Hint::kSheetKeys : Hint::kSheetViewKeys};
    case HintMode::kBestiary:
      return {Hint::kBestiaryKeys};
    case HintMode::kSpellbook:
      return {Hint::kSpellbookKeys};
    case HintMode::kScenes:
      return {Hint::kScenesKeys};
    case HintMode::kConditions:
      return {
          context.is_dm ? Hint::kConditionsKeys : Hint::kConditionsViewKeys,
      };
    case HintMode::kActions:
      return {Hint::kActionsKeys};
    case HintMode::kCombat:
      return {Hint::kCombatKeys};
    case HintMode::kTable:
      break;
  }

  std::vector<Hint> hints{
      Hint::kChat, Hint::kHelp, Hint::kExitMenu, Hint::kLog, Hint::kJournal,
  };
  if (context.log_scrolled) {
    hints.push_back(Hint::kLogNewest);
  }
  if (context.can_claim) {
    hints.push_back(Hint::kClaim);
  }
  if (context.can_dm_claim) {
    hints.push_back(Hint::kDmClaim);
  }
  // Без выделения половина клавиш только пишет «сначала выберите токен».
  if (!context.has_selection) {
    hints.push_back(Hint::kSelect);
  } else {
    hints.insert(hints.end(), {
                                  Hint::kAttack,
                                  Hint::kWeapon,
                                  Hint::kSave,
                                  Hint::kMoveRange,
                                  Hint::kRuler,
                                  Hint::kConditions,
                                  Hint::kActions,
                              });
    if (context.has_inspiration) {
      hints.push_back(Hint::kInspiration);
    }
    hints.push_back(Hint::kJump);
    if (context.prone) {
      hints.push_back(Hint::kCrawl);
    }
    if (context.can_view_sheet) {
      hints.push_back(Hint::kSheet);
    }
    if (context.is_dm) {
      hints.push_back(Hint::kColor);
    }
    if (context.is_dm) {
      hints.insert(hints.end(), {
                                    Hint::kInitiative,
                                    Hint::kDmAdjust,
                                    Hint::kDmDelete,
                                    Hint::kDmCombat,
                                });
      if (context.in_combat) {
        hints.push_back(Hint::kDmTurn);
      }
    }
  }
  if (context.is_dm) {
    hints.insert(hints.end(), {
                                  Hint::kDmSpawn,
                                  Hint::kAoe,
                                  Hint::kBestiary,
                                  Hint::kSpellbook,
                                  Hint::kScenes,
                                  Hint::kDmComposition,
                                  Hint::kDmUndo,
                              });
  }
  return hints;
}

}  // namespace dnd
