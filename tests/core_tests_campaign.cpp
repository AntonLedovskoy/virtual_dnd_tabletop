#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "core/abilities.h"
#include "core/aoe.h"
#include "core/attack.h"
#include "core/autosave.h"
#include "core/bestiary.h"
#include "core/camera.h"
#include "core/campaign.h"
#include "core/campaign_io.h"
#include "core/campaign_save.h"
#include "core/chacha20.h"
#include "core/chat_command.h"
#include "core/chat_input.h"
#include "core/client_view.h"
#include "core/conditions.h"
#include "core/content_library.h"
#include "core/content_parser.h"
#include "core/delete_confirm.h"
#include "core/dice.h"
#include "core/editor_paint.h"
#include "core/editor_token.h"
#include "core/equipment_catalog.h"
#include "core/game_server.h"
#include "core/game_state.h"
#include "core/grid_map.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/local_transport.h"
#include "core/log_history.h"
#include "core/log_scroll.h"
#include "core/menu_model.h"
#include "core/monster_catalog.h"
#include "core/movement.h"
#include "core/navigation.h"
#include "core/overlay.h"
#include "core/overlay_io.h"
#include "core/overlay_save.h"
#include "core/ownership.h"
#include "core/password.h"
#include "core/player_name.h"
#include "core/scene_io.h"
#include "core/serialization.h"
#include "core/session_crypto.h"
#include "core/session_log.h"
#include "core/sha256.h"
#include "core/sheet.h"
#include "core/skills.h"
#include "core/status_message.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "core/version.h"
#include "core/visibility.h"
#include "core/x25519.h"
#include "test_support.h"

namespace {
auto TestCampaign() -> void {
  dnd::GridMap first_map(5, 4);
  first_map.SetBlocked(CellAt(1, 1), true);
  const dnd::GameSnapshot first{
      .map = first_map,
      .tokens =
          {
              dnd::Token{
                  .id = 1,
                  .name = "hero",
                  .kind = dnd::TokenKind::kPlayer,
                  .cell = CellAt(0, 0),
              },
          },
      .next_token_id = 2,
  };
  const dnd::GameSnapshot second{
      .map = dnd::GridMap(3, 3),
      .next_token_id = 1,
  };

  dnd::Campaign campaign = dnd::MakeCampaign(first, "");
  Expect(
      campaign.scenes.size() == 1 && campaign.scenes.front().name == "Сцена 1",
      "empty scene name gets a default");
  Expect(campaign.active == 0, "campaign starts on its only scene");
  Expect(dnd::NextSceneName(campaign) == "Сцена 2",
         "next scene name avoids used ones");

  campaign.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(campaign),
      .name = "Сцена 2",
      .snapshot = second,
  });
  campaign.active = 1;
  Expect(dnd::NextSceneName(campaign) == "Сцена 3",
         "next scene name counts existing scenes");
  Expect(!dnd::IsSceneNameAvailable(campaign, "Сцена 1"),
         "an existing scene name is unavailable");
  Expect(dnd::IsSceneNameAvailable(campaign, "Сцена 1", 0),
         "a scene may keep its own name");
  Expect(!dnd::IsSceneNameAvailable(campaign, ""),
         "an empty scene name is rejected");
  Expect(!dnd::RenameScene(campaign, 1, "Сцена 1"),
         "rename rejects a duplicate name");
  Expect(dnd::RenameScene(campaign, 1, "Подземелье"),
         "rename accepts a free name");
  campaign.scenes.front().note = "Герои спустились в подземелье";

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_campaign.bin";
  Expect(dnd::WriteCampaign(campaign, path), "campaign writes");
  const std::optional<dnd::Campaign> loaded = dnd::ReadCampaign(path);
  Expect(loaded.has_value(), "campaign reads back");
  if (loaded.has_value()) {
    Expect(loaded->scenes.size() == 2, "scene count survives the roundtrip");
    Expect(loaded->active == 1, "active scene survives the roundtrip");
    Expect(loaded->scenes.front().id == 1 && loaded->scenes.back().id == 2 &&
               loaded->next_scene_id == 3,
           "scene ids and the id counter survive the roundtrip");
    Expect(loaded->scenes.front().name == "Сцена 1" &&
               loaded->scenes.back().name == "Подземелье",
           "scene names survive the roundtrip");
    Expect(loaded->scenes.front().note == "Герои спустились в подземелье",
           "scene notes survive the roundtrip");
    Expect(loaded->scenes.front().snapshot.map.Width() == 5 &&
               loaded->scenes.front().snapshot.map.IsBlocked(CellAt(1, 1)),
           "scene walls survive the roundtrip");
    Expect(loaded->scenes.front().snapshot.tokens.size() == 1 &&
               loaded->scenes.front().snapshot.tokens.front().name == "hero",
           "scene tokens survive the roundtrip");
    Expect(loaded->scenes.back().snapshot.map.Width() == 3,
           "second scene keeps its own map");
  }
  std::filesystem::remove(path);
  Expect(!dnd::ReadCampaign(path).has_value(), "missing campaign is rejected");

  const std::filesystem::path bad_path =
      std::filesystem::temp_directory_path() /
      "dnd_core_tests_campaign_bad.bin";
  {
    std::ofstream out(bad_path, std::ios::binary | std::ios::trunc);
    out.write("DNDC", 4);
  }
  Expect(!dnd::ReadCampaign(bad_path).has_value(),
         "truncated campaign is rejected");
  std::filesystem::remove(bad_path);

  // Библиотека кампаний: только *.dndcamp, по алфавиту.
  const std::filesystem::path library =
      std::filesystem::temp_directory_path() / "dnd_core_tests_library";
  std::error_code cleanup_error;
  std::filesystem::remove_all(library, cleanup_error);
  std::filesystem::create_directories(library);
  Expect(dnd::WriteCampaign(campaign, library / "b_campaign.dndcamp"),
         "second campaign writes");
  Expect(dnd::WriteCampaign(campaign, library / "a_campaign.dndcamp"),
         "first campaign writes");
  {
    std::ofstream out(library / "notes.txt", std::ios::binary);
    out.write("not a campaign", 14);
  }
  const std::vector<std::string> files = dnd::ListCampaignFiles(library);
  Expect(files.size() == 2 && files.front() == "a_campaign.dndcamp" &&
             files.back() == "b_campaign.dndcamp",
         "campaign library lists only .dndcamp files sorted");
  Expect(dnd::ListCampaignFiles(library / "nowhere").empty(),
         "a missing campaign directory lists nothing");
  std::filesystem::remove_all(library, cleanup_error);
}

// Кампания уходит на диск в фоновом потоке: кадр не ждёт, а новая просьба
// заменяет ещё не начатую запись, поэтому на диске остаётся свежий мир.

auto TestCampaignSaver() -> void {
  const dnd::GameSnapshot map_snapshot{
      .map = dnd::GridMap(4, 4),
      .next_token_id = 1,
  };
  dnd::Campaign campaign = dnd::MakeCampaign(map_snapshot, "Фон");
  campaign.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(campaign),
      .name = "Вторая",
      .snapshot = map_snapshot,
  });
  campaign.active = 1;

  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "dnd_core_tests_saver.dndcamp";
  std::error_code cleanup_error;
  std::filesystem::remove(path, cleanup_error);

  dnd::CampaignSaver saver;
  Expect(!saver.Busy(), "a saver starts idle");
  saver.Request(campaign, path);
  Expect(saver.Busy(), "a request keeps the saver busy until the disk answers");
  Expect(!saver.TakeResult().has_value(),
         "nothing is reported before the write finishes");

  int waited = 0;
  while (saver.Busy() && waited < 2000) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ++waited;
  }
  const std::optional<bool> result = saver.TakeResult();
  Expect(result.has_value() && *result, "background save reports success");
  Expect(!saver.TakeResult().has_value(), "a result is reported only once");
  const std::optional<dnd::Campaign> loaded = dnd::ReadCampaign(path);
  Expect(loaded.has_value() && loaded->scenes.size() == 2 &&
             loaded->active == 1 && loaded->scenes.back().name == "Вторая",
         "the background write produces a readable campaign");

  campaign.active = 0;
  saver.Request(campaign, path);
  Expect(saver.Flush(), "Flush reports the last write succeeded");
  Expect(!saver.Busy(), "Flush leaves the saver idle");
  const std::optional<dnd::Campaign> newer = dnd::ReadCampaign(path);
  Expect(newer.has_value() && newer->active == 0,
         "the latest request wins on disk");

  saver.Request(campaign, std::filesystem::temp_directory_path() /
                              "dnd_no_such_dir" / "campaign.dndcamp");
  Expect(!saver.Flush(), "a failed write is reported");
  Expect(!saver.TakeResult().has_value(), "Flush consumes the result");

  // Деструктор дописывает уже поставленную просьбу, а не теряет её.
  {
    dnd::CampaignSaver last;
    last.Request(campaign, path);
  }
  Expect(dnd::ReadCampaign(path).has_value(),
         "the destructor finishes a queued write");
  std::filesystem::remove(path, cleanup_error);
}

// Стабильные id сцен: имя и индекс меняются, а оверлей партии ссылается на id.

auto TestSceneIds() -> void {
  dnd::Campaign campaign = dnd::MakeCampaign(dnd::GameSnapshot{}, "Первая");
  Expect(campaign.scenes.front().id == 1 && campaign.next_scene_id == 2,
         "a new campaign numbers its first scene");
  const std::optional<dnd::Scene> copy = dnd::CopyScene(campaign, 0);
  Expect(copy.has_value() && copy->id == 2 && copy->name == "Первая" &&
             !copy->overlay_only,
         "a scene copy gets a new id and keeps the name");
  if (!copy.has_value()) {
    return;
  }
  campaign.scenes.push_back(*copy);
  Expect(campaign.next_scene_id == 3, "the scene id counter moves forward");
  Expect(dnd::FindSceneIndex(campaign, 2) == 1, "a scene is found by id");
  Expect(dnd::FindSceneIndex(campaign, 99) == dnd::kNoScene,
         "an unknown scene id is not found");
  Expect(!dnd::CopyScene(campaign, 5).has_value(),
         "copying a missing scene is refused");
  campaign.scenes.erase(campaign.scenes.begin() + 1);
  Expect(dnd::NextSceneId(campaign) == 3, "a deleted scene id is not reused");

  dnd::Overlay overlay;
  const dnd::SceneId first = dnd::NextOverlaySceneId(overlay);
  const dnd::SceneId second = dnd::NextOverlaySceneId(overlay);
  Expect(first == dnd::kOverlaySceneIdBase &&
             second == dnd::kOverlaySceneIdBase + 1,
         "party scene ids live in their own range");
}

// Слияние: записи партии поверх кампании по id, база не меняется.

auto TestOverlayMerge() -> void {
  const dnd::GameSnapshot plain{.map = dnd::GridMap(4, 4), .next_token_id = 1};
  dnd::Campaign base = dnd::MakeCampaign(plain, "Пролог");
  base.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(base),
      .name = "Пещера",
      .snapshot = plain,
  });
  base.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(base),
      .name = "Финал",
      .snapshot = plain,
  });
  base.active = 1;
  const dnd::SceneId prologue = base.scenes[0].id;
  const dnd::SceneId cave = base.scenes[1].id;
  const dnd::SceneId finale = base.scenes[2].id;

  dnd::Overlay overlay;
  overlay.campaign_fingerprint = dnd::CampaignFingerprint(base);
  dnd::GameSnapshot played = plain;
  played.game_time_seconds = 600;
  Expect(dnd::SetSceneSnapshot(overlay, prologue, played),
         "a played scene gets an overlay snapshot");
  Expect(dnd::SetSceneName(overlay, cave, "Глубина"),
         "an overlay renames a campaign scene");
  Expect(dnd::SetSceneNote(overlay, cave, "Заметка партии"),
         "an overlay stores a scene note");
  const dnd::SceneId added = dnd::NextOverlaySceneId(overlay);
  dnd::GameSnapshot added_snapshot = plain;
  added_snapshot.game_time_seconds = 120;
  Expect(dnd::AddScene(overlay, added, "Новая", added_snapshot),
         "a scene created in the party is added");
  dnd::SetActive(overlay, added);

  const dnd::OverlayMerge merged = dnd::ApplyOverlay(base, overlay);
  Expect(!merged.rolled_back && merged.campaign.scenes.size() == 4,
         "the merge keeps every scene");
  Expect(base.scenes.size() == 3 && base.scenes[0].name == "Пролог" &&
             base.scenes[0].snapshot.game_time_seconds == 0 &&
             base.scenes[1].name == "Пещера" && base.active == 1,
         "the merge does not touch the campaign");
  const std::size_t played_index =
      dnd::FindSceneIndex(merged.campaign, prologue);
  Expect(played_index != dnd::kNoScene &&
             merged.campaign.scenes[played_index].snapshot.game_time_seconds ==
                 600,
         "the played snapshot wins over the campaign");
  const std::size_t renamed_index = dnd::FindSceneIndex(merged.campaign, cave);
  Expect(renamed_index != dnd::kNoScene &&
             merged.campaign.scenes[renamed_index].name == "Глубина" &&
             merged.campaign.scenes[renamed_index].note == "Заметка партии",
         "the overlay name and note win");
  const std::size_t party_index = dnd::FindSceneIndex(merged.campaign, added);
  Expect(party_index != dnd::kNoScene &&
             merged.campaign.scenes[party_index].overlay_only &&
             merged.campaign.active == party_index,
         "a party scene is marked as missing from the campaign");

  // Tombstone скрывает базовую сцену; активной становится следующая.
  Expect(dnd::RemoveScene(overlay, cave),
         "a scene can be deleted in the party");
  dnd::SetActive(overlay, 0);
  const dnd::OverlayMerge without_cave = dnd::ApplyOverlay(base, overlay);
  Expect(dnd::FindSceneIndex(without_cave.campaign, cave) == dnd::kNoScene &&
             without_cave.campaign.scenes.size() == 3,
         "a tombstone hides the campaign scene");
  Expect(without_cave.campaign.active ==
             dnd::FindSceneIndex(without_cave.campaign, finale),
         "deleting the active scene moves to the next one");

  // Сцена, удалённая в редакторе, но сыгранная в партии, не теряется.
  dnd::Campaign edited = base;
  edited.scenes.erase(edited.scenes.begin());
  edited.active = 0;
  const dnd::OverlayMerge rescued = dnd::ApplyOverlay(edited, overlay);
  const std::size_t rescued_index =
      dnd::FindSceneIndex(rescued.campaign, prologue);
  Expect(
      rescued_index != dnd::kNoScene &&
          rescued.campaign.scenes[rescued_index].overlay_only &&
          rescued.campaign.scenes[rescued_index].snapshot.game_time_seconds ==
              600,
      "a scene deleted in the editor keeps the party progress");

  // Дубль имени после слияния получает суффикс, кампания не меняется.
  dnd::Overlay clash;
  Expect(dnd::SetSceneName(clash, cave, "Пролог"),
         "an overlay may ask for a taken name");
  const dnd::OverlayMerge renamed = dnd::ApplyOverlay(base, clash);
  const std::size_t clash_index = dnd::FindSceneIndex(renamed.campaign, cave);
  Expect(clash_index != dnd::kNoScene &&
             renamed.campaign.scenes[clash_index].name == "Пролог (2)" &&
             base.scenes[0].name == "Пролог",
         "a duplicate name gets a suffix after the merge");

  // Пустой итог откатывается к кампании с предупреждением.
  dnd::Overlay empty;
  for (const dnd::Scene& scene : base.scenes) {
    Expect(dnd::RemoveScene(empty, scene.id), "a base scene can be tombstoned");
  }
  const dnd::OverlayMerge rolled = dnd::ApplyOverlay(base, empty);
  Expect(rolled.rolled_back &&
             rolled.campaign.scenes.size() == base.scenes.size() &&
             rolled.campaign.scenes[0].name == "Пролог",
         "an overlay that hides every scene falls back to the campaign");
  Expect(!dnd::SetSceneSnapshot(empty, prologue, played),
         "a deleted scene takes no snapshot");
  Expect(!dnd::AddScene(empty, prologue, "Чужая", plain),
         "a campaign id cannot be used for a party scene");

  // Номера сцен партии не переиспользуются после удаления.
  dnd::Overlay ids;
  const dnd::SceneId first = dnd::NextOverlaySceneId(ids);
  Expect(dnd::AddScene(ids, first, "А", plain), "a party scene is added");
  const dnd::SceneId second = dnd::NextOverlaySceneId(ids);
  Expect(second > first && dnd::RemoveScene(ids, first) &&
             dnd::NextOverlaySceneId(ids) > second,
         "deleted party scene ids are not reused");
}

// Удаление активной сцены в партии: соседняя становится активной, её id
// переживает перезапуск, а последнюю сцену объединённого списка не удалить.

auto TestPartySceneDelete() -> void {
  const dnd::GameSnapshot plain{.map = dnd::GridMap(4, 4), .next_token_id = 1};
  dnd::Campaign base = dnd::MakeCampaign(plain, "Пролог");
  base.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(base),
      .name = "Пещера",
      .snapshot = plain,
  });
  base.scenes.push_back(dnd::Scene{
      .id = dnd::NextSceneId(base),
      .name = "Финал",
      .snapshot = plain,
  });
  base.active = 1;
  const dnd::SceneId cave = base.scenes[1].id;

  dnd::Overlay overlay = dnd::FreshOverlay(base);
  dnd::Campaign merged = dnd::ApplyOverlay(base, overlay).campaign;
  Expect(merged.scenes.size() == 3 && merged.active == 1,
         "the party starts on the campaign's active scene");
  for (const dnd::Scene& scene : merged.scenes) {
    Expect(dnd::SetSceneSnapshot(overlay, scene.id, scene.snapshot),
           "a played scene is recorded");
  }

  Expect(dnd::DeletePartyScene(merged, overlay, merged.active),
         "the active scene is deleted in the party");
  const dnd::SceneId neighbour = merged.scenes[merged.active].id;
  Expect(merged.scenes.size() == 2 && neighbour != cave &&
             dnd::FindSceneIndex(merged, cave) == dnd::kNoScene,
         "the deleted scene leaves the merged list");
  Expect(overlay.active == neighbour,
         "the neighbouring scene id is stored in the overlay");

  // id активной сцены доезжает до файла партии и восстанавливает выбор.
  const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     "dnd_core_tests_party_delete.dndoverlay";
  Expect(dnd::WriteOverlay(overlay, path), "the party is written");
  const std::optional<dnd::Overlay> loaded = dnd::ReadOverlay(path);
  Expect(loaded.has_value() && loaded->active == neighbour,
         "the neighbouring id survives the restart");
  if (loaded.has_value()) {
    const dnd::OverlayMerge reopened = dnd::ApplyOverlay(base, *loaded);
    Expect(reopened.campaign.active ==
               dnd::FindSceneIndex(reopened.campaign, neighbour),
           "the reopened party stays on the neighbouring scene");
  }
  std::filesystem::remove(path);

  // Сцена, созданная в партии, удаляется из записей оверлея.
  const dnd::SceneId added = dnd::NextOverlaySceneId(overlay);
  Expect(dnd::AddScene(overlay, added, "Новая", plain),
         "a party scene is added");
  merged.scenes.push_back(
      dnd::Scene{.id = added, .name = "Новая", .snapshot = plain});
  merged.active = merged.scenes.size() - 1;
  Expect(dnd::DeletePartyScene(merged, overlay, merged.active) &&
             dnd::FindOverlayScene(overlay, added) == nullptr,
         "a party scene is deleted without a tombstone");
  Expect(overlay.active == merged.scenes[merged.active].id,
         "the party scene deletion stores the new active id");

  // Последнюю сцену объединённого списка удалить нельзя.
  while (merged.scenes.size() > 1) {
    Expect(dnd::DeletePartyScene(merged, overlay, merged.active),
           "scenes are deleted down to the last one");
  }
  Expect(merged.scenes.size() == 1 && !dnd::CanDeleteScene(merged) &&
             !dnd::DeletePartyScene(merged, overlay, 0) &&
             merged.scenes.size() == 1,
         "the last scene of the merged list stays");
}

// Файл партии: DNDO, строгий декодер, атомарная запись.

auto TestOverlayRoundtrip() -> void {
  const dnd::GameSnapshot plain{
      .map = dnd::GridMap(3, 3),
      .tokens = {{.id = 1, .name = "Герой", .class_name = "Воин"}},
      .next_token_id = 2,
  };
  auto base = dnd::MakeCampaign(plain, "Шаблон");
  const auto with_class = dnd::CampaignFingerprint(base);
  base.scenes.front().snapshot.tokens.front().class_name.clear();
  std::uint64_t previous = 14695981039346656037ULL;
  for (const auto byte : dnd::EncodeCampaignAs(base, 26)) {
    previous ^= byte;
    previous *= 1099511628211ULL;
  }
  Expect(dnd::CampaignFingerprint(base) == previous && with_class != previous,
         "Пустые поля сохраняют отпечаток версии 26, выбор класса меняет его");
  dnd::Overlay overlay;
  overlay.campaign_fingerprint = 0x123456789ABCDEF0ULL;
  const dnd::SceneId added = dnd::NextOverlaySceneId(overlay);
  Expect(dnd::AddScene(overlay, added, "Новая", plain),
         "a party scene is encoded");
  Expect(dnd::SetSceneName(overlay, 7, "Имя") &&
             dnd::SetSceneNote(overlay, 7, "Заметка") &&
             dnd::RemoveScene(overlay, 8),
         "name, note and tombstone records are encoded");
  dnd::SetActive(overlay, added);

  const std::vector<std::uint8_t> payload =
      dnd::EncodeOverlayAs(overlay, dnd::kOverlayVersion);
  Expect(!payload.empty(), "an overlay encodes");
  Expect(dnd::EncodeOverlayAs(overlay, 0).empty(),
         "an unknown overlay version is not encoded");

  constexpr std::uint32_t overlay_magic = 0x4F444E44U;
  const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     "dnd_core_tests_overlay.dndoverlay";
  Expect(dnd::OverlayPath(std::filesystem::path("campaign.dndcamp")) ==
             std::filesystem::path("campaign.dndoverlay"),
         "the party file sits next to the campaign with its own extension");
  for (const auto version : {10U, 11U}) {
    WriteVersionedFile(path, overlay_magic, version,
                       dnd::EncodeOverlayAs(overlay, version));
    const auto restored = dnd::ReadOverlay(path);
    const auto* scene =
        restored ? dnd::FindOverlayScene(*restored, added) : nullptr;
    Expect(scene != nullptr && scene->snapshot &&
               scene->snapshot->tokens.size() == 1 &&
               scene->snapshot->tokens.front().class_name ==
                   (version >= 11 ? "Воин" : ""),
           "Класс в версии оверлея");
  }
  WriteVersionedFile(path, overlay_magic, dnd::kOverlayVersion, payload);
  const std::optional<dnd::Overlay> loaded = dnd::ReadOverlay(path);
  Expect(loaded.has_value(), "an overlay reads back");
  if (loaded.has_value()) {
    Expect(loaded->campaign_fingerprint == overlay.campaign_fingerprint,
           "the campaign fingerprint survives the roundtrip");
    Expect(loaded->active == added &&
               loaded->next_scene_id == overlay.next_scene_id,
           "the active scene and the id counter survive the roundtrip");
    Expect(loaded->scenes.size() == overlay.scenes.size(),
           "every overlay record survives the roundtrip");
    const dnd::OverlayScene* named = dnd::FindOverlayScene(*loaded, 7);
    Expect(named != nullptr && named->name == "Имя" &&
               named->note == "Заметка" && !named->deleted &&
               !named->snapshot.has_value(),
           "an overlay name and note survive the roundtrip");
    const dnd::OverlayScene* tombstone = dnd::FindOverlayScene(*loaded, 8);
    Expect(tombstone != nullptr && tombstone->deleted &&
               !tombstone->snapshot.has_value(),
           "a tombstone survives the roundtrip");
    const dnd::OverlayScene* party = dnd::FindOverlayScene(*loaded, added);
    Expect(party != nullptr && party->snapshot.has_value() &&
               party->snapshot->map.Width() == 3,
           "a party scene snapshot survives the roundtrip");
  }
  std::filesystem::remove(path);

  std::vector<std::uint8_t> unknown_flag = payload;
  // Запись 0: id (8 байт) идёт после отпечатка, active, next и счётчика.
  constexpr std::size_t first_flags = 3 * 8 + 4 + 8;
  unknown_flag[first_flags] |= 0x10U;
  WriteVersionedFile(path, overlay_magic, dnd::kOverlayVersion, unknown_flag);
  Expect(!dnd::ReadOverlay(path).has_value(),
         "an unknown record flag is rejected");

  std::vector<std::uint8_t> mixed_flags = payload;
  mixed_flags[first_flags] = 0x01U | 0x02U;
  WriteVersionedFile(path, overlay_magic, dnd::kOverlayVersion, mixed_flags);
  Expect(!dnd::ReadOverlay(path).has_value(),
         "a tombstone with fields is rejected");

  const std::vector<std::uint8_t> truncated(payload.begin(), payload.end() - 1);
  WriteVersionedFile(path, overlay_magic, dnd::kOverlayVersion, truncated);
  Expect(!dnd::ReadOverlay(path).has_value(),
         "a truncated overlay is rejected");
  WriteVersionedFile(path, overlay_magic, dnd::kOverlayVersion + 1, payload);
  Expect(!dnd::ReadOverlay(path).has_value(),
         "an overlay from a newer version is rejected");
  std::filesystem::remove(path);

  const std::filesystem::path written =
      std::filesystem::temp_directory_path() /
      "dnd_core_tests_overlay_write.dndoverlay";
  Expect(dnd::WriteOverlay(overlay, written), "the overlay is written");
  std::filesystem::path temp = written;
  temp += ".tmp";
  Expect(!std::filesystem::exists(temp),
         "the atomic write leaves no temporary file");
  Expect(dnd::ReadOverlay(written).has_value(),
         "the written overlay reads back");
  std::filesystem::remove(written);
}

// Партия не меняет авторский файл кампании ни в памяти, ни на диске.

auto TestCampaignUntouched() -> void {
  const dnd::GameSnapshot plain{.map = dnd::GridMap(5, 5), .next_token_id = 1};
  const dnd::Campaign campaign = dnd::MakeCampaign(plain, "Шаблон");
  const std::filesystem::path campaign_path =
      std::filesystem::temp_directory_path() /
      "dnd_core_tests_untouched.dndcamp";
  Expect(dnd::WriteCampaign(campaign, campaign_path),
         "the campaign is written before the party");
  const auto read_bytes =
      [](const std::filesystem::path& path) -> std::vector<std::uint8_t> {
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    bytes.assign(std::istreambuf_iterator<char>(in),
                 std::istreambuf_iterator<char>());
    return bytes;
  };
  const std::vector<std::uint8_t> before = read_bytes(campaign_path);

  dnd::Overlay overlay;
  overlay.campaign_fingerprint = dnd::CampaignFingerprint(campaign);
  const dnd::SceneId id = campaign.scenes.front().id;
  Expect(dnd::SetSceneName(overlay, id, "Партия") &&
             dnd::SetSceneSnapshot(overlay, id, plain),
         "the party changes its own copy of the scene");
  const std::filesystem::path overlay_path =
      std::filesystem::temp_directory_path() /
      "dnd_core_tests_untouched.dndoverlay";
  Expect(dnd::WriteOverlay(overlay, overlay_path),
         "the party is written next to the campaign");
  Expect(read_bytes(campaign_path) == before,
         "writing the party does not touch the campaign file");

  const dnd::OverlayMerge merged = dnd::ApplyOverlay(campaign, overlay);
  Expect(merged.campaign.scenes.front().name == "Партия" &&
             campaign.scenes.front().name == "Шаблон",
         "the merge leaves the campaign object unchanged");
  std::filesystem::remove(campaign_path);
  std::filesystem::remove(overlay_path);
}

// Партия считается изменённой, только когда в ней есть записи сцен: пустой
// оверлей и смена активной сцены сами по себе — ещё не продолжение.

auto TestOverlayDirty() -> void {
  const dnd::GameSnapshot plain{.map = dnd::GridMap(3, 3), .next_token_id = 1};
  const dnd::Campaign campaign = dnd::MakeCampaign(plain, "Шаблон");
  dnd::Overlay overlay = dnd::FreshOverlay(campaign);
  Expect(overlay.campaign_fingerprint == dnd::CampaignFingerprint(campaign) &&
             overlay.next_scene_id == dnd::kOverlaySceneIdBase,
         "a fresh party remembers the campaign and starts its own ids");
  Expect(!dnd::HasOverlayChanges(overlay), "a fresh party has no changes");
  dnd::SetActive(overlay, campaign.scenes.front().id);
  Expect(!dnd::HasOverlayChanges(overlay),
         "the active scene alone is not a party change");

  const dnd::SceneId id = campaign.scenes.front().id;
  Expect(dnd::SetSceneSnapshot(overlay, id, plain),
         "a played scene is recorded");
  Expect(dnd::HasOverlayChanges(overlay),
         "a recorded scene makes the party dirty");
  Expect(dnd::ClearScene(overlay, id), "a scene record is cleared");
  Expect(!dnd::HasOverlayChanges(overlay),
         "clearing the only record makes the party clean again");
  Expect(!dnd::ClearScene(overlay, id), "a missing record is not cleared");

  const dnd::SceneId added = dnd::NextOverlaySceneId(overlay);
  Expect(dnd::AddScene(overlay, added, "Новая", plain) &&
             dnd::HasOverlayChanges(overlay),
         "a party scene makes the party dirty");
  Expect(dnd::RemoveScene(overlay, added) && !dnd::HasOverlayChanges(overlay),
         "removing a party scene leaves no record behind");
}

// Партия уходит на диск в фоновом потоке: кадр не ждёт, а новая просьба
// заменяет ещё не начатую запись.

auto TestOverlaySaver() -> void {
  const dnd::GameSnapshot plain{.map = dnd::GridMap(4, 4), .next_token_id = 1};
  const dnd::Campaign campaign = dnd::MakeCampaign(plain, "Фон");
  dnd::Overlay overlay = dnd::FreshOverlay(campaign);
  const dnd::SceneId id = campaign.scenes.front().id;
  Expect(dnd::SetSceneSnapshot(overlay, id, plain),
         "the party has something to write");
  dnd::SetActive(overlay, id);

  const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     "dnd_core_tests_overlay_saver.dndoverlay";
  std::error_code cleanup_error;
  std::filesystem::remove(path, cleanup_error);

  dnd::OverlaySaver saver;
  Expect(!saver.Busy(), "an overlay saver starts idle");
  saver.Request(overlay, path);
  Expect(saver.Busy(), "a request keeps the saver busy until the disk answers");
  Expect(!saver.TakeResult().has_value(),
         "nothing is reported before the write finishes");

  int waited = 0;
  while (saver.Busy() && waited < 2000) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    ++waited;
  }
  const std::optional<bool> result = saver.TakeResult();
  Expect(result.has_value() && *result, "background party save succeeds");
  Expect(!saver.TakeResult().has_value(), "a result is reported only once");
  const std::optional<dnd::Overlay> loaded = dnd::ReadOverlay(path);
  Expect(
      loaded.has_value() && loaded->active == id && loaded->scenes.size() == 1,
      "the background write produces a readable party");

  overlay.active = 0;
  saver.Request(overlay, path);
  Expect(saver.Flush(), "Flush reports the last party write succeeded");
  Expect(!saver.Busy(), "Flush leaves the overlay saver idle");
  const std::optional<dnd::Overlay> newer = dnd::ReadOverlay(path);
  Expect(newer.has_value() && newer->active == 0,
         "the latest party request wins on disk");

  saver.Request(overlay, std::filesystem::temp_directory_path() /
                             "dnd_no_such_dir" / "party.dndoverlay");
  Expect(!saver.Flush(), "a failed party write is reported");
  Expect(!saver.TakeResult().has_value(), "Flush consumes the party result");

  // Смена кампании после ошибки: повторная запись свежей партии доходит до
  // диска, поэтому переход можно разрешать.
  saver.Request(overlay, path);
  Expect(saver.Flush() && dnd::ReadOverlay(path).has_value(),
         "a retry after a failed party write reaches the disk");

  {
    dnd::OverlaySaver last;
    last.Request(overlay, path);
  }
  Expect(dnd::ReadOverlay(path).has_value(),
         "the overlay saver destructor finishes a queued write");
  std::filesystem::remove(path, cleanup_error);
}

// Испорченные байты — обычное дело при обрыве связи или битом файле.
// Декодеры
// должны отвечать отказом, а не падать и не читать за границей буфера; случайно
// принятые данные обязаны переживать повторное кодирование.
}  // namespace

auto RunCampaignTests() -> void {
  TestCampaign();
  TestCampaignSaver();
  TestSceneIds();
  TestOverlayMerge();
  TestPartySceneDelete();
  TestOverlayRoundtrip();
  TestCampaignUntouched();
  TestOverlayDirty();
  TestOverlaySaver();
}
