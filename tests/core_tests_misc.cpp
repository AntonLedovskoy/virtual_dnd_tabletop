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
auto TestUtf8() -> void {
  const std::string text = "Привет";
  Expect(dnd::PreviousCodePointStart(text) == text.size() - 2,
         "previous code point starts before the last Cyrillic letter");
  std::string shortened = text;
  shortened.resize(dnd::PreviousCodePointStart(shortened));
  Expect(shortened == "Приве",
         "removing the last code point keeps valid UTF-8");

  std::string truncated = text;
  dnd::TruncateUtf8(truncated, 5);
  Expect(truncated == "Пр", "truncation never splits a UTF-8 sequence");
  truncated = text;
  dnd::TruncateUtf8(truncated, 6);
  Expect(truncated == "При", "truncation keeps complete characters");
  Expect(dnd::PreviousCodePointStart("") == 0, "empty text has no code point");

  std::string appended = "Пр";
  dnd::AppendUtf8(appended, "ивет", 5);
  Expect(appended == "Пр", "appending respects the byte limit");
  dnd::AppendUtf8(appended, "и", 6);
  Expect(appended == "При",
         "appending fits a code point that ends on the limit");

  std::string erased = "Привет";
  dnd::EraseLastCodePoint(erased);
  Expect(erased == "Приве", "erase drops the last Cyrillic letter");
  dnd::EraseLastCodePoint(erased);
  Expect(erased == "Прив", "erase works on a shorter string");
  std::string empty;
  dnd::EraseLastCodePoint(empty);
  Expect(empty.empty(), "erase leaves an empty string empty");
}

auto TestPlayerNames() -> void {
  Expect(dnd::PlayerNameKey("Player") == "player",
         "ASCII names fold to lowercase");
  Expect(dnd::PlayerNameKey("ИГРОК") == dnd::PlayerNameKey("игрок"),
         "Cyrillic names fold to lowercase");
  Expect(dnd::PlayerNameKey("ЁЖ") == dnd::PlayerNameKey("ёж"),
         "Cyrillic Ё folds to lowercase");
  Expect(dnd::PlayerNameKey("ÀÉÎ") == dnd::PlayerNameKey("àéî"),
         "Latin-1 names fold to lowercase");
  Expect(dnd::PlayerNameKey("Łukasz") == dnd::PlayerNameKey("łukasz"),
         "Latin Extended-A names fold to lowercase");
  Expect(dnd::PlayerNameKey("ΣΟΦΟΣ") == dnd::PlayerNameKey("σοφος"),
         "Greek names fold, including the final sigma");
  Expect(dnd::SamePlayerName("Player", "PLAYER"), "names compare without case");
  Expect(dnd::SamePlayerName("Игрок", "иГРОК"),
         "Cyrillic names compare without case");
  Expect(!dnd::SamePlayerName("player", "player2"),
         "different names stay different");
  Expect(!dnd::SamePlayerName("player", "player "),
         "trailing spaces still matter");
  Expect(!dnd::SamePlayerName("", "dm"), "an empty name differs from a name");
  Expect(dnd::SamePlayerName("", ""), "empty names are equal");
  Expect(dnd::PlayerNameKey("DM") == "dm", "the reserved name folds too");
}

auto TestVersion() -> void {
  dnd::Version version;
  const auto parse = [&version](std::string_view text) -> bool {
    return dnd::ParseVersion(text, version);
  };

  Expect(parse("0.5.2") && version.major == 0 && version.minor == 5 &&
             version.patch == 2 && !version.dirty,
         "a plain version parses as a release");
  Expect(parse("v0.5.2") && dnd::FormatVersion(version) == "0.5.2",
         "a tag with the v prefix parses the same");
  Expect(parse("0.5.2-3-gabc123") && version.major == 0 && version.minor == 5 &&
             version.patch == 2 && version.dirty,
         "commits past the tag make a developer build");
  Expect(parse("0.5.2-3-gabc123-dirty") && version.dirty,
         "a dirty describe is a developer build");
  Expect(parse("0.0.0-dirty") && version.dirty,
         "the no-git fallback is a developer build");

  const dnd::Version before = version;
  Expect(!parse("") && !parse("0.5") && !parse("0.5.2.1") && !parse("x0.5.2") &&
             !parse("0.5.-2") && !parse("0.5.2-") && !parse(" 0.5.2") &&
             !parse("99999999999.0.0"),
         "malformed versions are rejected");
  Expect(version.major == before.major && version.minor == before.minor &&
             version.patch == before.patch && version.dirty == before.dirty,
         "a rejected version leaves the output untouched");

  Expect(parse("1.2.3"), "version for comparisons parses");
  const dnd::Version older{.major = 1, .minor = 2, .patch = 3};
  const dnd::Version newer_patch{.major = 1, .minor = 2, .patch = 4};
  const dnd::Version newer_minor{.major = 1, .minor = 3, .patch = 0};
  const dnd::Version newer_major{.major = 2, .minor = 0, .patch = 0};
  const dnd::Version dirty_same{
      .major = 1,
      .minor = 2,
      .patch = 3,
      .dirty = true,
  };
  Expect(dnd::CompareVersion(older, older) == 0 &&
             dnd::CompareVersion(older, newer_patch) == -1 &&
             dnd::CompareVersion(newer_patch, older) == 1,
         "versions compare by patch number");
  Expect(dnd::CompareVersion(older, newer_minor) == -1 &&
             dnd::CompareVersion(newer_minor, newer_major) == -1,
         "minor and major outrank a patch difference");
  Expect(dnd::CompareVersion(older, dirty_same) == 0,
         "dirty does not change the numeric order");
  Expect(dnd::FormatVersion(dirty_same) == "1.2.3-dirty",
         "a developer build is formatted with -dirty");
}

auto TestUpdateManifest() -> void {
  const std::string json = R"json( {
  "version": "v0.3.0",
  "protocol": 42,
  "url": "https://example.com/v0.3.0/virtual_dnd_tabletop.exe",
  "sha256": "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF",
  "notes": "строка\nс \u00e9 и \"кавычками\"",
  "published": "2026-11-22",
  "unknown": {"nested": [1, true, null, "x"]}
 } )json";
  dnd::UpdateManifest manifest;
  Expect(dnd::ParseUpdateManifest(json, manifest),
         "a full manifest with unknown fields parses");
  Expect(manifest.version.major == 0 && manifest.version.minor == 3 &&
             manifest.version.patch == 0,
         "the manifest version is parsed");
  Expect(manifest.protocol == 42, "the protocol number is parsed");
  Expect(manifest.sha256 ==
             "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
         "sha256 is normalized to lower case");
  Expect(manifest.notes == "строка\nс é и \"кавычками\"",
         "JSON escapes and unicode are decoded");
  Expect(manifest.published == "2026-11-22", "published is kept as text");

  dnd::UpdateManifest unchanged = manifest;
  const auto rejects = [&unchanged](std::string_view text) -> bool {
    dnd::UpdateManifest candidate = unchanged;
    return !dnd::ParseUpdateManifest(text, candidate) &&
           candidate.url == unchanged.url &&
           candidate.sha256 == unchanged.sha256 &&
           candidate.version.major == unchanged.version.major;
  };
  Expect(rejects(R"json({"version":"0.2.0"})json"),
         "a manifest without url and sha256 is rejected");
  Expect(rejects(R"json({"version":"0.2.0","url":"x","sha256":"0123"})json"),
         "a short sha256 is rejected");
  Expect(rejects(R"json({"version":"0.2.0","url":"x","sha256":
      "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"})json"),
         "a non-hex sha256 is rejected");
  Expect(rejects(R"json({"version":"0.2.0","url":"x","sha256":
          "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",})json"),
         "trailing commas are rejected");
  Expect(rejects(R"json({"version":"0.2.0","url":"x","sha256":
          "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"} garbage)json"),
         "trailing garbage is rejected");
  Expect(rejects(R"json({"version":nope})json"), "broken JSON is rejected");

  const dnd::Version current{.major = 0, .minor = 2, .patch = 0};
  dnd::UpdateManifest newer;
  Expect(dnd::ParseUpdateManifest(
             R"json({"version":"0.2.1","url":"x","sha256":
              "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"})json",
             newer),
         "a minimal manifest parses");
  Expect(dnd::IsUpdateAvailable(current, newer), "a newer manifest is offered");
  Expect(!dnd::IsUpdateAvailable(newer.version, newer),
         "the same version is not offered again");
  Expect(!dnd::IsUpdateAvailable(dnd::Version{.major = 1}, newer),
         "an older manifest is not offered");
  dnd::Version dirty = current;
  dirty.dirty = true;
  Expect(!dnd::IsUpdateAvailable(dirty, newer),
         "a developer build never offers updates");
  Expect(dnd::IsUpdateAvailable(dirty, newer, true),
         "DND_UPDATE_MANIFEST lets a developer build test the cycle");
  Expect(newer.files.empty(), "a manifest without files updates the exe only");

  // Ассеты: путь только внутри assets/, поля обязательны, повторы и опасные
  // пути отвергают манифест целиком — половина файлов хуже, чем ничего.
  const std::string sha(64, 'a');
  const auto entry = [&sha](std::string_view path, std::string_view url,
                            std::string_view size) -> std::string {
    return std::string(R"json({"path":")json") + std::string(path) +
           R"json(","url":")json" + std::string(url) +
           R"json(","sha256":")json" + sha + R"json(","size":)json" +
           std::string(size) + R"json(,"future":{"nested":[1,true]}})json";
  };
  const auto manifest_with = [&sha](std::string_view files) -> std::string {
    return std::string(
               R"json({"version":"0.3.0","url":"x.exe","sha256":")json") +
           sha + R"json(","files":)json" + std::string(files) + "}";
  };
  const auto rejects_files = [&manifest_with](std::string_view files) -> bool {
    dnd::UpdateManifest candidate;
    return !dnd::ParseUpdateManifest(manifest_with(files), candidate);
  };
  const auto many_files = [&entry](int count) -> std::string {
    std::string text = "[";
    for (int i = 0; i < count; ++i) {
      if (i > 0) {
        text += ',';
      }
      text += entry("assets/f" + std::to_string(i) + ".bin", "f", "1");
    }
    text += ']';
    return text;
  };

  dnd::UpdateManifest with_files;
  Expect(dnd::ParseUpdateManifest(
             manifest_with(
                 "[" + entry("assets/fonts/DejaVuSans.ttf", "f.ttf", "1024") +
                 "]"),
             with_files),
         "a files array parses");
  Expect(with_files.files.size() == 1 &&
             with_files.files[0].path == "assets/fonts/DejaVuSans.ttf" &&
             with_files.files[0].url == "f.ttf" &&
             with_files.files[0].sha256 == sha &&
             with_files.files[0].size == 1024,
         "an asset keeps path, url, sha256 and size");
  Expect(rejects_files("[" + entry("assets/../exe.exe", "f", "1") + "]"),
         "a parent segment is rejected");
  Expect(rejects_files("[" + entry("virtual_dnd_tabletop.exe", "f", "1") + "]"),
         "a path outside assets/ is rejected");
  Expect(
      rejects_files("[" + entry("assets/fonts/x.ttf.update", "f", "1") + "]"),
      "the staging suffix is reserved");
  Expect(rejects_files("[" + entry("assets//x.ttf", "f", "1") + "]"),
         "an empty segment is rejected");
  Expect(rejects_files("[" + entry("assets/x.ttf", "f", "0") + "]"),
         "a zero size is rejected");
  Expect(rejects_files("[" + entry("assets/X.ttf", "f", "1") + "," +
                       entry("assets/x.ttf", "f", "1") + "]"),
         "paths differing only by case are one file");
  Expect(rejects_files(
             std::string(R"json([{"path":"assets/x.ttf","sha256":")json") +
             sha + R"json(","size":1}])json"),
         "an asset without a url is rejected");
  Expect(rejects_files(many_files(static_cast<int>(dnd::kMaxUpdateFiles) + 1)),
         "more assets than the limit is rejected");
  Expect(!rejects_files(many_files(static_cast<int>(dnd::kMaxUpdateFiles))),
         "the asset limit itself is allowed");
  Expect(rejects_files(R"json({"assets":"not an array"})json"),
         "files must be an array");

  Expect(dnd::IsSafeUpdatePath("assets/fonts/DejaVuSans.ttf"),
         "a plain asset path is safe");
  Expect(!dnd::IsSafeUpdatePath("assets/x:y"), "a colon is not allowed");
  Expect(!dnd::IsSafeUpdatePath("assets/x."), "a trailing dot is not allowed");
  Expect(!dnd::IsSafeUpdatePath("/assets/x"), "an absolute path is rejected");
  Expect(!dnd::IsSafeUpdatePath("assets\\x"), "a backslash is rejected");
  Expect(!dnd::IsSafeUpdatePath("assets/"), "a bare directory is rejected");
}

auto TestUpdateAssetPlan() -> void {
  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "dnd_core_tests_assets";
  std::error_code code;
  std::filesystem::remove_all(directory, code);
  std::filesystem::create_directories(directory / "assets/fonts");

  const auto write = [&directory](std::string_view name,
                                  std::string_view text) -> void {
    std::ofstream file(directory / std::string(name),
                       std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
  };
  const auto exists = [&directory](std::string_view name) -> bool {
    std::error_code exists_code;
    return std::filesystem::exists(directory / std::string(name), exists_code);
  };
  const auto hex = [](std::string_view text) -> std::string {
    return dnd::HexDigest(dnd::Sha256(text));
  };
  const auto make = [&hex](std::string path,
                           std::string_view text) -> dnd::UpdateFile {
    dnd::UpdateFile file;
    file.path = std::move(path);
    file.url = "https://example.com/" + file.path;
    file.sha256 = hex(text);
    file.size = text.size();
    return file;
  };

  write("assets/fonts/DejaVuSans.ttf", "font");
  write("assets/fonts/Old.ttf", "old");
  const dnd::UpdateFile font = make("assets/fonts/DejaVuSans.ttf", "font");
  const dnd::UpdateFile missing = make("assets/fonts/Extra.ttf", "extra");
  const dnd::UpdateFile changed = make("assets/fonts/Old.ttf", "new");

  dnd::UpdateDownloadPlan plan;
  dnd::PlanAssetDownloads(directory, {font, missing, changed}, plan);
  Expect(plan.files.size() == 2 && plan.files[0].path == missing.path &&
             plan.files[1].path == changed.path,
         "only missing or changed assets are planned");
  Expect(plan.total_bytes == missing.size + changed.size,
         "the plan sums the bytes it will fetch");

  dnd::PlanAssetDownloads(directory, {font}, plan);
  Expect(plan.files.empty() && plan.total_bytes == 0,
         "a matching asset is not downloaded again");

  // Скачанное лежит рядом с местом назначения и убирается на старте.
  const std::filesystem::path staged =
      dnd::StagedUpdatePath(directory, font.path);
  Expect(staged == directory / "assets/fonts/DejaVuSans.ttf.update",
         "the staged copy sits next to its target");
  write("assets/fonts/DejaVuSans.ttf.update", "half");
  dnd::RemoveStagedAssets(directory);
  Expect(!exists("assets/fonts/DejaVuSans.ttf.update") &&
             exists("assets/fonts/DejaVuSans.ttf"),
         "staged copies are swept and real assets stay");

  std::filesystem::remove_all(directory, code);
}

auto TestUpdateAdvice() -> void {
  const auto make = [](int minor) -> dnd::Version {
    return dnd::Version{.major = 0, .minor = minor, .patch = 0};
  };
  using dnd::UpdateAdvice;
  const dnd::Version older = make(35);
  const dnd::Version current = make(36);
  const dnd::Version newer = make(37);

  Expect(
      dnd::AdviseUpdate(older, current, current) == UpdateAdvice::kUpdateMine,
      "a stale client is told to update");
  Expect(
      dnd::AdviseUpdate(current, older, current) == UpdateAdvice::kUpdateHost,
      "a stale host is named as the one to update");
  Expect(dnd::AdviseUpdate(current, current, newer) ==
             UpdateAdvice::kNewerAvailable,
         "equal versions with a newer release stay compatible");
  Expect(
      dnd::AdviseUpdate(current, current, current) == UpdateAdvice::kUpToDate,
      "equal versions without a newer release are up to date");
  Expect(dnd::AdviseUpdate(current, current, std::nullopt) ==
             UpdateAdvice::kUnknown,
         "no manifest means the player checks manually");
  Expect(dnd::AdviseUpdate(older, current, std::nullopt) ==
             UpdateAdvice::kUpdateMine,
         "the host comparison needs no manifest");
  Expect(dnd::AdviseUpdate(current, newer, newer) == UpdateAdvice::kUpdateMine,
         "the host can be many releases ahead");
  Expect(dnd::AdviseUpdate(newer, current, older) == UpdateAdvice::kUpdateHost,
         "an older manifest does not change who is behind");
  dnd::Version dirty = current;
  dirty.dirty = true;
  Expect(dnd::AdviseUpdate(dirty, current, current) == UpdateAdvice::kUpToDate,
         "dirty does not change the verdict");
}

auto TestStartupRecovery() -> void {
  using dnd::StartupAction;
  Expect(dnd::PlanStartupRecovery(true, false, false) == StartupAction::kNone,
         "a clean folder needs nothing");
  Expect(dnd::PlanStartupRecovery(true, true, false) == StartupAction::kCleanup,
         "a leftover old exe is cleaned up");
  Expect(dnd::PlanStartupRecovery(true, false, true) == StartupAction::kCleanup,
         "a stale download is cleaned up");
  Expect(dnd::PlanStartupRecovery(true, true, true) == StartupAction::kCleanup,
         "old and downloaded files are cleaned up after a swap");
  Expect(dnd::PlanStartupRecovery(false, true, false) ==
             StartupAction::kRestoreOld,
         "a missing exe with an old one is restored");
  Expect(
      dnd::PlanStartupRecovery(false, true, true) == StartupAction::kRestoreOld,
      "the old exe wins over an unfinished download");
  Expect(dnd::PlanStartupRecovery(false, false, true) ==
             StartupAction::kFinishSwap,
         "a missing exe is finished from the downloaded one");
  Expect(dnd::PlanStartupRecovery(false, false, false) == StartupAction::kNone,
         "an empty folder has nothing to recover");

  const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "dnd_core_tests_update";
  std::error_code cleanup_error;
  std::filesystem::remove_all(directory, cleanup_error);
  std::filesystem::create_directories(directory);
  const auto write = [&directory](std::string_view name,
                                  std::string_view text) -> void {
    std::ofstream file(directory / std::string(name),
                       std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
  };
  const auto read = [&directory](std::string_view name) -> std::string {
    std::ifstream file(directory / std::string(name), std::ios::binary);
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  };
  const auto exists = [&directory](std::string_view name) -> bool {
    std::error_code code;
    return std::filesystem::exists(directory / std::string(name), code);
  };

  // Подмена завершена: old и недокачанный update убираются, exe не тронут.
  write(dnd::kExecutableName, "new");
  write(dnd::kPreviousExeName, "old");
  write(dnd::kUpdateExeName, "half");
  std::string error;
  Expect(dnd::ApplyStartupRecovery(directory, StartupAction::kCleanup, error),
         "cleanup succeeds");
  Expect(read(dnd::kExecutableName) == "new" &&
             !exists(dnd::kPreviousExeName) && !exists(dnd::kUpdateExeName),
         "cleanup keeps the current exe and removes leftovers");

  // Обрыв после первого rename: старый бинарник возвращается на место.
  write(dnd::kPreviousExeName, "old");
  Expect(
      dnd::ApplyStartupRecovery(directory, StartupAction::kRestoreOld, error),
      "restore old succeeds");
  Expect(read(dnd::kExecutableName) == "old" && !exists(dnd::kPreviousExeName),
         "restore old puts the previous exe back");

  // Обрыв после скачивания: update становится exe.
  write(dnd::kUpdateExeName, "downloaded");
  Expect(
      dnd::ApplyStartupRecovery(directory, StartupAction::kFinishSwap, error),
      "finish swap succeeds");
  Expect(read(dnd::kExecutableName) == "downloaded" &&
             !exists(dnd::kUpdateExeName),
         "finish swap installs the downloaded exe");

  // Недокачанный ассет — тоже остаток обновления: рабочий exe его не читает.
  std::filesystem::create_directories(directory / "assets/fonts");
  write("assets/fonts/DejaVuSans.ttf", "font");
  write("assets/fonts/DejaVuSans.ttf.update", "half");
  Expect(dnd::ApplyStartupRecovery(directory, StartupAction::kCleanup, error),
         "cleanup also handles assets");
  Expect(exists("assets/fonts/DejaVuSans.ttf") &&
             !exists("assets/fonts/DejaVuSans.ttf.update"),
         "a staged asset is removed, the real one stays");

  Expect(dnd::ApplyStartupRecovery(directory, StartupAction::kNone, error),
         "nothing to do is not an error");
  std::filesystem::remove_all(directory, cleanup_error);
}

}  // namespace

auto RunMiscTests() -> void {
  TestUtf8();
  TestPlayerNames();
  TestVersion();
  TestUpdateManifest();
  TestUpdateAssetPlan();
  TestUpdateAdvice();
  TestStartupRecovery();
}
