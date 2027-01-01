#include "test_support.h"

auto main() -> int {
  try {
    RunSpellTests();
    RunGridTests();
    RunVisionTests();
    RunOwnershipTests();
    RunDamageRestTests();
    RunConditionsTests();
    RunAttackTests();
    RunContentTests();
    RunLevelTests();
    RunMiscTests();
    RunEncounterTests();
    RunSheetTests();
    RunAoeTests();
    RunSerializationTests();
    RunGameServerGoldenTests();
    RunEquipmentTests();
    RunCampaignTests();
    RunChatTests();
    RunProtocolTests();
    RunCryptoTests();
    RunUiModelTests();
    RunAppLogicTests();
    RunTextEditTests();
    RunButtonTests();
    RunTokenBarTests();
  } catch (const std::exception& error) {
    std::fprintf(stderr, "unexpected exception: %s\n", error.what());
    return 1;
  }

  if (g_failures == 0) {
    std::printf("all core checks passed\n");
    return 0;
  }
  std::fprintf(stderr, "%d core check(s) failed\n", g_failures);
  return 1;
}