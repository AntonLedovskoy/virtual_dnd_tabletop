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
#include "core/chat_history.h"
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
#include "core/focus_order.h"
#include "core/game_server.h"
#include "core/game_state.h"
#include "core/grid_map.h"
#include "core/hit_points.h"
#include "core/levels.h"
#include "core/light.h"
#include "core/local_transport.h"
#include "core/log_history.h"
#include "core/log_scroll.h"
#include "core/marquee.h"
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
#include "core/scrollbar.h"
#include "core/serialization.h"
#include "core/session_crypto.h"
#include "core/session_log.h"
#include "core/sha256.h"
#include "core/sheet.h"
#include "core/skills.h"
#include "core/status_message.h"
#include "core/text_field.h"
#include "core/ui_hint.h"
#include "core/units.h"
#include "core/update.h"
#include "core/utf8.h"
#include "core/version.h"
#include "core/visibility.h"
#include "core/x25519.h"
#include "test_support.h"

namespace {
auto TestCamera() -> void {
  const dnd::Camera plain{};
  Expect(plain.cell_size == dnd::kDefaultCellSize, "camera starts at 48 px");
  Expect(dnd::CameraCellAt(plain, 0.0F, 0.0F) == CellAt(0, 0),
         "top-left pixel is the first cell");
  Expect(dnd::CameraCellAt(plain, 47.9F, 47.9F) == CellAt(0, 0),
         "the whole first cell maps to zero");
  Expect(dnd::CameraCellAt(plain, 48.0F, 48.0F) == CellAt(1, 1),
         "a cell boundary starts the next cell");
  Expect(dnd::CameraCellAt(plain, -1.0F, -1.0F) == CellAt(-1, -1),
         "pixels left of the map give negative cells");

  dnd::Camera shifted{};
  shifted.x = -96.0F;
  shifted.y = -48.0F;
  Expect(dnd::CameraCellAt(shifted, 0.0F, 0.0F) == CellAt(2, 1),
         "camera offset shifts cell coordinates");
  Expect(dnd::CameraCellAt(shifted, 95.0F, 47.0F) == CellAt(3, 1),
         "floor keeps the point inside the cell under it");

  const dnd::Camera centered = dnd::CenteredCamera(1280.0F, 720.0F, 24, 12);
  Expect(Near(centered.x, 64.0F) && Near(centered.y, 72.0F),
         "a 24x12 map is centered in a 1280x720 window");
  const dnd::Camera small = dnd::CenteredCamera(100.0F, 100.0F, 24, 12, 24.0F);
  Expect(Near(small.x, -238.0F) && Near(small.y, -94.0F),
         "a map larger than the window starts off-screen and centered");

  dnd::Camera panned{};
  dnd::PanCamera(panned, 5.0F, -3.0F);
  dnd::PanCamera(panned, 2.0F, -4.0F);
  Expect(Near(panned.x, 7.0F) && Near(panned.y, -7.0F),
         "panning adds the mouse delta");

  dnd::Camera zoom{};
  zoom.cell_size = 50.0F;
  zoom.x = 10.0F;
  zoom.y = 20.0F;
  dnd::ZoomCamera(zoom, 100.0F, 100.0F, 2.0F);
  Expect(Near(zoom.cell_size, 58.0F), "wheel changes the cell size by 4 px");
  Expect(Near(zoom.x, 100.0F - (90.0F / 50.0F * 58.0F)),
         "zoom keeps the world point under the cursor on x");
  Expect(Near(zoom.y, 100.0F - (80.0F / 50.0F * 58.0F)),
         "zoom keeps the world point under the cursor on y");

  dnd::Camera clamped{};
  clamped.cell_size = 90.0F;
  dnd::ZoomCamera(clamped, 0.0F, 0.0F, 10.0F);
  Expect(Near(clamped.cell_size, dnd::kMaxCellSize), "zoom stops at 96 px");
  dnd::ZoomCamera(clamped, 0.0F, 0.0F, -100.0F);
  Expect(Near(clamped.cell_size, dnd::kMinCellSize), "zoom stops at 24 px");

  const dnd::Camera untouched = clamped;
  dnd::ZoomCamera(clamped, 10.0F, 10.0F, 0.0F);
  Expect(Near(clamped.cell_size, untouched.cell_size) &&
             Near(clamped.x, untouched.x) && Near(clamped.y, untouched.y),
         "zero wheel leaves the camera untouched");

  const dnd::Camera on_cell =
      dnd::CameraOnCell(1280.0F, 720.0F, 100, 100, CellAt(80, 90));
  Expect(Near(on_cell.x, 640.0F - (80.5F * 48.0F)) &&
             Near(on_cell.y, 360.0F - (90.5F * 48.0F)),
         "camera centers the focus cell on a large map");
  Expect(dnd::CameraCellAt(on_cell, 640.0F, 360.0F) == CellAt(80, 90),
         "the focus cell is under the window center");
  const dnd::Camera on_edge =
      dnd::CameraOnCell(1280.0F, 720.0F, 100, 100, CellAt(0, 0));
  Expect(Near(on_edge.x, 0.0F) && Near(on_edge.y, 0.0F),
         "a focus cell at the map edge does not scroll the map away");
  const dnd::Camera small_on_cell =
      dnd::CameraOnCell(1280.0F, 720.0F, 10, 10, CellAt(1, 1));
  Expect(Near(small_on_cell.x, 400.0F) && Near(small_on_cell.y, 120.0F),
         "a small map stays centered whatever the focus cell");

  const dnd::FogOfWar no_fog(4, 4);
  const std::vector<dnd::Token> focus_tokens = {
      dnd::Token{.id = 1,
                 .owner = "Bob",
                 .kind = dnd::TokenKind::kPlayer,
                 .cell = CellAt(2, 2)},
      dnd::Token{.id = 2,
                 .owner = "",
                 .kind = dnd::TokenKind::kPlayer,
                 .cell = CellAt(7, 8)},
      dnd::Token{.id = 3,
                 .owner = "dm",
                 .kind = dnd::TokenKind::kMonster,
                 .cell = CellAt(9, 9)},
  };
  Expect(dnd::InitialFocusCell(focus_tokens, no_fog, "ann") == CellAt(7, 8),
         "without a character the first claimable one is shown");
  const std::vector<dnd::Token> own_tokens = {
      focus_tokens[1],
      dnd::Token{.id = 4,
                 .owner = "Ann",
                 .kind = dnd::TokenKind::kPlayer,
                 .cell = CellAt(5, 6)},
  };
  Expect(dnd::InitialFocusCell(own_tokens, no_fog, "ann") == CellAt(5, 6),
         "the player's own character wins over a claimable one");
  Expect(
      dnd::InitialFocusCell({focus_tokens[0]}, no_fog, "ann") == CellAt(2, 2),
      "a party character is shown when nothing is claimable");
  Expect(
      dnd::InitialFocusCell({focus_tokens[2]}, no_fog, "ann") == CellAt(9, 9),
      "a visible monster is better than an empty map");
  Expect(!dnd::InitialFocusCell({}, no_fog, "ann").has_value(),
         "no tokens and no explored cells leave the camera centered");
  dnd::FogOfWar explored(4, 4);
  explored.SetCell(CellAt(1, 1), true, true);
  explored.SetCell(CellAt(2, 1), true, true);
  Expect(dnd::InitialFocusCell({}, explored, "ann") == CellAt(2, 1),
         "without tokens the explored area is shown");
}

auto TestAutosave() -> void {
  using Clock = dnd::AutosaveTimer::Clock;
  const Clock::time_point start{};
  dnd::AutosaveTimer timer;
  Expect(!timer.Dirty(), "autosave starts clean");
  Expect(!timer.Due(start + std::chrono::hours(1)),
         "a clean timer is never due");

  timer.MarkChanged(start);
  Expect(timer.Dirty(), "a change marks the campaign dirty");
  Expect(!timer.Due(start + std::chrono::seconds{7}),
         "autosave waits for the full delay");
  timer.MarkChanged(start + std::chrono::seconds{5});
  Expect(!timer.Due(start + std::chrono::seconds{7}),
         "later changes do not move the first deadline");
  Expect(timer.Due(start + dnd::kAutosaveDelay),
         "autosave fires eight seconds after the first change");

  timer.SaveFailed(start + std::chrono::seconds{10});
  Expect(timer.Dirty() && !timer.Due(start + std::chrono::seconds{17}) &&
             timer.Due(start + std::chrono::seconds{18}),
         "a failed write retries after another full delay");

  timer.Saved();
  Expect(!timer.Dirty() && !timer.Due(start + std::chrono::seconds{100}),
         "a successful write clears the timer");

  timer.MarkChanged(start + std::chrono::seconds{20});
  timer.ChangedDuringSave(start + std::chrono::seconds{25});
  Expect(timer.Dirty() && !timer.Due(start + std::chrono::seconds{32}) &&
             timer.Due(start + std::chrono::seconds{33}),
         "a change during the write schedules another pass");
}

auto TestLogScroll() -> void {
  dnd::LogScroll scroll(5);
  Expect(scroll.Offset() == 0, "log starts at the newest line");
  scroll.Scroll(1, 10);
  Expect(scroll.Offset() == 1, "PageUp moves one line up until the page");
  scroll.Scroll(100, 10);
  Expect(scroll.Offset() == 5, "scrolling up stops at total minus page");
  scroll.Scroll(-2, 10);
  Expect(scroll.Offset() == 3, "scrolling down reduces the offset");

  scroll.OnAppend(12);
  Expect(scroll.Offset() == 5, "new lines do not shift the lines being read");
  scroll.OnAppend(20);
  Expect(scroll.Offset() == 13, "several new lines shift by the amount grown");
  scroll.ToNewest();
  Expect(scroll.Offset() == 0, "End returns to the newest line");
  scroll.OnAppend(25);
  Expect(scroll.Offset() == 0, "sticking to the bottom survives new lines");

  scroll.Scroll(100, 25);
  Expect(scroll.Offset() == 20, "a long log scrolls by its full history");
  scroll.OnAppend(19);
  Expect(scroll.Offset() == 14, "shrinking the log clamps the offset");
  scroll.Scroll(3, 2);
  Expect(scroll.Offset() == 0, "a log shorter than the page cannot scroll");

  dnd::LogScroll window_scroll(3);
  window_scroll.Scroll(100, 10);
  Expect(window_scroll.Offset() == 7, "a small page scrolls to the first line");
  window_scroll.SetVisibleLines(8);
  Expect(window_scroll.Offset() == 2,
         "a bigger page clamps the scroll position");

  dnd::LogScroll jump(4);
  jump.SetOffset(100, 20);
  Expect(jump.Offset() == 16, "jumping sets the offset clamped to the log");
  jump.SetOffset(-5, 20);
  Expect(jump.Offset() == 0, "a negative jump returns to the newest line");
}

auto TestScrollbar() -> void {
  using dnd::ScrollbarHit;
  using dnd::ScrollbarMetrics;
  // Список целиком в окне: полосы нет, бегунок нулевой.
  const ScrollbarMetrics fit =
      dnd::ComputeScrollbar(5, 7, 0, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(!fit.visible, "a list shorter than the window draws no scrollbar");
  Expect(fit.thumb_h == 0.0F && fit.thumb_y == 0.0F,
         "an absent scrollbar has no thumb");
  const ScrollbarMetrics exact =
      dnd::ComputeScrollbar(7, 7, 0, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(!exact.visible, "a list of exactly one page draws no scrollbar");
  Expect(!dnd::ComputeScrollbar(10, 0, 0, 10.0F, 20.0F, 8.0F, 100.0F).visible,
         "an empty window has no scrollbar");

  // Середина длинного списка: бегунок ровно посередине дорожки.
  const ScrollbarMetrics mid =
      dnd::ComputeScrollbar(20, 10, 5, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(mid.visible, "a long list gets a scrollbar");
  Expect(mid.max_offset == 10, "max offset is total minus window");
  Expect(mid.thumb_h == 50.0F, "half the list visible takes half the track");
  Expect(mid.thumb_y == 45.0F, "the middle offset centers the thumb");

  // Начало и конец списка прижимают бегунок к краям дорожки.
  const ScrollbarMetrics top =
      dnd::ComputeScrollbar(20, 10, 0, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(top.thumb_y == 20.0F, "offset zero puts the thumb at the top");
  const ScrollbarMetrics bottom =
      dnd::ComputeScrollbar(20, 10, 99, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(bottom.offset == 10, "an offset past the end is clamped");
  Expect(bottom.thumb_y == 70.0F,
         "the last offset puts the thumb at the bottom edge");

  // Очень длинный список: бегунок не тоньше минимума.
  const ScrollbarMetrics tiny =
      dnd::ComputeScrollbar(1000, 10, 0, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(tiny.thumb_h == dnd::kScrollbarMinThumb,
         "a huge list keeps the minimum thumb height");

  // Короче самой дорожки — бегунок не вылезает за неё.
  const ScrollbarMetrics short_track =
      dnd::ComputeScrollbar(10, 5, 0, 10.0F, 20.0F, 8.0F, 16.0F);
  Expect(short_track.visible && short_track.thumb_h == 16.0F,
         "a short track is all thumb");

  // Попадание мышью: бегунок, дорожка, мимо.
  Expect(dnd::ScrollbarHitTest(mid, 14.0F, 60.0F) == ScrollbarHit::kThumb,
         "a point on the thumb hits the thumb");
  Expect(dnd::ScrollbarHitTest(mid, 14.0F, 25.0F) == ScrollbarHit::kTrack,
         "a point above the thumb hits the track");
  Expect(dnd::ScrollbarHitTest(mid, 14.0F, 97.0F) == ScrollbarHit::kTrack,
         "a point below the thumb hits the track");
  Expect(dnd::ScrollbarHitTest(mid, 5.0F, 60.0F) == ScrollbarHit::kNone,
         "a point left of the track hits nothing");
  Expect(dnd::ScrollbarHitTest(mid, 14.0F, 130.0F) == ScrollbarHit::kNone,
         "a point below the track hits nothing");
  Expect(dnd::ScrollbarHitTest(fit, 14.0F, 60.0F) == ScrollbarHit::kNone,
         "an absent scrollbar never hits");

  // Курсор ведёт бегунок: центр дорожки — середина списка, края — начало и
  // конец.
  Expect(dnd::ScrollbarOffsetForY(mid, 70.0F) == 5,
         "the track center maps to the middle offset");
  Expect(dnd::ScrollbarOffsetForY(mid, 0.0F) == 0,
         "above the track maps to the first row");
  Expect(dnd::ScrollbarOffsetForY(mid, 200.0F) == 10,
         "below the track maps to the last window");
  Expect(dnd::ScrollbarOffsetForY(fit, 70.0F) == 0,
         "an absent scrollbar maps to zero");

  // Смена размера окна и длины списка пересчитывает бегунок.
  const ScrollbarMetrics before =
      dnd::ComputeScrollbar(20, 10, 5, 10.0F, 20.0F, 8.0F, 100.0F);
  const ScrollbarMetrics taller =
      dnd::ComputeScrollbar(20, 15, before.offset, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(taller.visible && taller.max_offset == 5,
         "a taller window leaves less to scroll");
  Expect(taller.thumb_h == 75.0F, "a taller window grows the thumb");
  Expect(taller.offset == 5, "the current offset survives the resize");
  const ScrollbarMetrics grown =
      dnd::ComputeScrollbar(40, 15, taller.offset, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(grown.max_offset == 25 && grown.offset == 5,
         "a longer list adds scroll range but keeps the offset");
  const ScrollbarMetrics shrunk =
      dnd::ComputeScrollbar(10, 15, grown.offset, 10.0F, 20.0F, 8.0F, 100.0F);
  Expect(!shrunk.visible, "a list that fits again loses the scrollbar");

  // Сколько строк влезает в высоту: только целые строки, не меньше одной.
  Expect(dnd::VisibleRowsInHeight(100.0F, 20.0F, 8) == 5,
         "height fits whole rows only");
  Expect(dnd::VisibleRowsInHeight(100.0F, 20.0F, 3) == 3,
         "visible rows never exceed the list");
  Expect(dnd::VisibleRowsInHeight(10.0F, 20.0F, 8) == 1,
         "a small window keeps one row");
  Expect(dnd::VisibleRowsInHeight(0.0F, 20.0F, 8) == 0,
         "no height leaves no rows");
}

auto TestMarquee() -> void {
  Expect(dnd::MarqueeShift(0.0F, 5.0) == 0.0F, "a line that fits never moves");
  Expect(dnd::MarqueeShift(-5.0F, 5.0) == 0.0F,
         "negative overflow stays still");
  const float overflow = 2.0F * dnd::kMarqueeSpeed;
  const double travel = 2.0;
  Expect(dnd::MarqueeShift(overflow, 0.5 * dnd::kMarqueePause) == 0.0F,
         "the marquee waits before moving");
  Expect(Near(dnd::MarqueeShift(overflow, dnd::kMarqueePause + (travel * 0.5)),
              overflow * 0.5F),
         "the marquee moves at the shared speed");
  Expect(dnd::MarqueeShift(overflow, dnd::kMarqueePause + travel) == overflow,
         "the marquee reaches the end");
  Expect(dnd::MarqueeShift(overflow, (2.0 * dnd::kMarqueePause) + travel) ==
             overflow,
         "the marquee rests at the end");
  Expect(Near(dnd::MarqueeShift(overflow,
                                (2.0 * dnd::kMarqueePause) + (travel * 1.5)),
              overflow * 0.5F),
         "the marquee returns halfway");
  Expect(
      dnd::MarqueeShift(overflow, 2.0 * (dnd::kMarqueePause + travel)) == 0.0F,
      "the marquee loops back to the start");
}

auto TestDeleteConfirm() -> void {
  using Clock = dnd::DeleteConfirm::Clock;
  const Clock::time_point start{};
  dnd::DeleteConfirm confirm;
  Expect(!confirm.Request(7, start), "the first Del only warns");
  Expect(confirm.Pending() == 7, "the warned object is remembered");
  Expect(confirm.Request(7, start + std::chrono::seconds{1}),
         "a repeat within three seconds confirms");
  Expect(confirm.Pending() == dnd::kNoConfirmId,
         "a confirmed request is cleared");
  Expect(!confirm.Request(7, start + std::chrono::seconds{2}),
         "after a delete the next warning starts over");

  dnd::DeleteConfirm other;
  Expect(!other.Request(8, start), "another object starts its own warning");
  Expect(!other.Request(9, start + std::chrono::seconds{1}),
         "a different object does not confirm the first");
  Expect(!other.Request(8, start + std::chrono::seconds{5}),
         "a repeat after the delay only warns again");
  Expect(other.Request(8, start + std::chrono::seconds{6}),
         "a fresh repeat confirms");

  dnd::DeleteConfirm deadline;
  Expect(!deadline.Request(1, start),
         "the deadline check starts with a warning");
  Expect(deadline.Request(1, start + dnd::kDeleteConfirmDelay),
         "the repeat exactly on the deadline still confirms");
}

auto TestStatusMessage() -> void {
  using Clock = dnd::StatusMessage::Clock;
  const Clock::time_point start{};
  dnd::StatusMessage status;
  Expect(status.Empty(), "a status starts empty");

  status.Set("нельзя удалить последнюю карту", start);
  Expect(status.Text() == "нельзя удалить последнюю карту",
         "a status keeps its text");
  status.Expire(start + std::chrono::seconds{2});
  Expect(!status.Empty(), "the status stays for three seconds");
  status.Expire(start + dnd::kStatusMessageTtl);
  Expect(status.Empty(), "the status expires on the deadline");
  Expect(status.Text().empty(), "an expired status is gone");

  status.Set("first", start);
  status.Set("second", start + std::chrono::seconds{1});
  status.Expire(start + dnd::kStatusMessageTtl);
  Expect(status.Text() == "second", "a new text restarts the deadline");
  status.Expire(start + std::chrono::seconds{4});
  Expect(status.Empty(), "the restarted deadline expires");

  status.Set("hidden", start);
  status.Clear();
  Expect(status.Empty(), "clear hides the status at once");
}

auto TestMenuModel() -> void {
  const std::span<const dnd::MenuField> host =
      dnd::MenuFieldOrder(dnd::MenuTab::kHost);
  Expect(host.size() == 2 && host[0] == dnd::MenuField::kPort &&
             host[1] == dnd::MenuField::kPassword,
         "the host tab edits port and password");
  const std::span<const dnd::MenuField> join =
      dnd::MenuFieldOrder(dnd::MenuTab::kJoin);
  Expect(join.size() == 4 && join[0] == dnd::MenuField::kAddress &&
             join[1] == dnd::MenuField::kPort &&
             join[2] == dnd::MenuField::kName &&
             join[3] == dnd::MenuField::kPassword,
         "the join tab edits address, port, name and password");
  Expect(dnd::MenuFieldOrder(dnd::MenuTab::kEditor).empty(),
         "the editor tab has no text fields");

  Expect(dnd::MenuFieldLimit(dnd::MenuField::kPort) == 5,
         "the port field holds five bytes");
  Expect(dnd::MenuFieldLimit(dnd::MenuField::kName) == 64,
         "the name field holds 64 bytes");
  Expect(dnd::MenuFieldLimit(dnd::MenuField::kNone) == 0,
         "no field accepts no text");

  dnd::MenuState menu;
  menu.active_field = dnd::MenuField::kPort;
  Expect(dnd::ActiveMenuEdit(menu) == &menu.port,
         "the active field points at the port widget");
  Expect(
      dnd::MenuFieldText(menu, dnd::MenuField::kPort) == menu.port.edit.Text(),
      "the field text is read through the widget");
  menu.tab = dnd::MenuTab::kJoin;
  menu.active_field = dnd::MenuField::kAddress;
  Expect(dnd::ActiveMenuEdit(menu) == &menu.address,
         "the join tab edits the address");
  menu.tab = dnd::MenuTab::kHost;
  Expect(dnd::ActiveMenuEdit(menu) == nullptr,
         "the host tab has no address field");
  menu.tab = dnd::MenuTab::kEditor;
  menu.active_field = dnd::MenuField::kPort;
  Expect(dnd::ActiveMenuEdit(menu) == nullptr,
         "the editor tab does not edit text");
  // Редактор отдаёт игру по Enter и берёт порт с паролем из полей меню.
  Expect(
      dnd::MenuFieldText(menu, dnd::MenuField::kPort) == menu.port.edit.Text(),
      "the editor host reads the shared port field");
  Expect(dnd::MenuFieldText(menu, dnd::MenuField::kPassword) ==
             menu.password.edit.Text(),
         "the editor host reads the shared password field");

  std::uint16_t port = 0;
  Expect(dnd::ParsePort("7777", port) && port == 7777, "a plain port parses");
  Expect(dnd::ParsePort("65535", port) && port == 65535,
         "the largest port parses");
  Expect(!dnd::ParsePort("0", port), "port zero is rejected");
  Expect(!dnd::ParsePort("65536", port), "ports above 65535 are rejected");
  Expect(!dnd::ParsePort("", port), "an empty port is rejected");
  Expect(!dnd::ParsePort("-1", port), "a negative port is rejected");
  Expect(!dnd::ParsePort(" 80", port), "leading spaces are rejected");
  Expect(!dnd::ParsePort("80 ", port), "trailing spaces are rejected");
  Expect(!dnd::ParsePort("80a", port), "trailing letters are rejected");

  const dnd::HostAddress named = dnd::SplitHostPort("example.org:7778");
  Expect(named.host == "example.org" && named.has_port && named.port == 7778,
         "host:port splits into host and port");
  const dnd::HostAddress plain_host = dnd::SplitHostPort("example.org");
  Expect(plain_host.host == "example.org" && !plain_host.has_port,
         "a host without a port stays whole");
  const dnd::HostAddress bad_port = dnd::SplitHostPort("example.org:0");
  Expect(bad_port.host == "example.org:0" && !bad_port.has_port,
         "an invalid port keeps the whole address");
  const dnd::HostAddress empty_host = dnd::SplitHostPort(":7777");
  Expect(
      empty_host.host.empty() && empty_host.has_port && empty_host.port == 7777,
      "an empty host with a port is reported as such");

  // Строка партии: нет файла, новая партия, продолжение или чужая версия.
  const dnd::GameSnapshot plain{.map = dnd::GridMap(3, 3), .next_token_id = 1};
  const dnd::Campaign campaign = dnd::MakeCampaign(plain, "Шаблон");
  dnd::Overlay overlay = dnd::FreshOverlay(campaign);
  dnd::PartySummary summary = dnd::SummarizeParty(overlay, false, false);
  Expect(summary.state == dnd::PartyState::kNone,
         "a missing party file is reported as none");
  summary = dnd::SummarizeParty(overlay, true, false);
  Expect(summary.state == dnd::PartyState::kNew,
         "an empty party file is a new party");
  Expect(dnd::SetSceneSnapshot(overlay, campaign.scenes.front().id, plain) &&
             dnd::SetSceneName(overlay, 7, "Имя"),
         "the party has changes to count");
  summary = dnd::SummarizeParty(overlay, true, false);
  Expect(summary.state == dnd::PartyState::kContinued &&
             summary.changed_scenes == 2 && summary.played_scenes == 1,
         "a continued party counts changed and played scenes");
  summary = dnd::SummarizeParty(overlay, true, true);
  Expect(summary.state == dnd::PartyState::kMismatch,
         "a party from another campaign needs confirmation");

  Expect(dnd::MenuCommandForChar(dnd::MenuTab::kHost, 'n') ==
                 dnd::MenuCommand::kNewParty &&
             dnd::MenuCommandForChar(dnd::MenuTab::kHost, 'R') ==
                 dnd::MenuCommand::kResetScene &&
             dnd::MenuCommandForChar(dnd::MenuTab::kHost, 'a') ==
                 dnd::MenuCommand::kAcceptParty,
         "the host tab maps party keys");
  Expect(dnd::MenuCommandForChar(dnd::MenuTab::kJoin, 'n') ==
             dnd::MenuCommand::kNone,
         "other tabs do not start a new party");
}

auto TestUiHint() -> void {
  const auto has = [](const std::vector<dnd::Hint>& hints,
                      dnd::Hint hint) -> bool {
    return std::ranges::find(hints, hint) != hints.end();
  };
  const auto no_duplicates = [](const std::vector<dnd::Hint>& hints) -> bool {
    for (std::size_t i = 0; i < hints.size(); ++i) {
      for (std::size_t j = i + 1; j < hints.size(); ++j) {
        if (hints[i] == hints[j]) {
          return false;
        }
      }
    }
    return true;
  };

  // Игрок без выделения: общие клавиши и приглашение выбрать токен, без
  // клавиш токена и без добавок DM.
  const dnd::HintContext player;
  const std::vector<dnd::Hint> player_hints = dnd::BottomHints(player);
  Expect(!player_hints.empty() && player_hints[0] == dnd::Hint::kChat,
         "the bottom hint starts with chat");
  Expect(has(player_hints, dnd::Hint::kJournal),
         "the journal is offered to every role");
  Expect(has(player_hints, dnd::Hint::kExitMenu),
         "every role can return to the menu");
  Expect(has(player_hints, dnd::Hint::kSelect),
         "no selection asks to pick a token");
  Expect(!has(player_hints, dnd::Hint::kAttack) &&
             !has(player_hints, dnd::Hint::kSheet),
         "no selection hides token keys");
  Expect(!has(player_hints, dnd::Hint::kDmSpawn) &&
             !has(player_hints, dnd::Hint::kScenes) &&
             !has(player_hints, dnd::Hint::kSpellbook),
         "a player gets no DM hints");
  Expect(no_duplicates(player_hints),
         "the bottom hint lists every action once");

  // Свой персонаж: клавиши токена и лист; цвет меняет только DM.
  dnd::HintContext own;
  own.has_selection = true;
  own.can_view_sheet = true;
  const std::vector<dnd::Hint> own_hints = dnd::BottomHints(own);
  Expect(!has(own_hints, dnd::Hint::kSelect),
         "a selection hides the pick hint");
  Expect(has(own_hints, dnd::Hint::kAttack) &&
             has(own_hints, dnd::Hint::kSave) &&
             has(own_hints, dnd::Hint::kSheet) &&
             has(own_hints, dnd::Hint::kConditions),
         "a selection shows token keys");
  Expect(has(own_hints, dnd::Hint::kJump) && !has(own_hints, dnd::Hint::kCrawl),
         "a standing token offers jump but not crawl");
  own.prone = true;
  Expect(has(dnd::BottomHints(own), dnd::Hint::kCrawl),
         "a prone token offers crawling");
  Expect(!has(own_hints, dnd::Hint::kInspiration),
         "a token without inspiration offers no H hint");
  own.prone = false;
  own.has_inspiration = true;
  Expect(has(dnd::BottomHints(own), dnd::Hint::kInspiration),
         "heroic inspiration adds the H hint");
  own.has_inspiration = false;
  Expect(
      !has(own_hints, dnd::Hint::kClaim) && !has(own_hints, dnd::Hint::kColor),
      "an owned character offers neither claim nor colour");

  // Чужой персонаж: состояния и лист на просмотр, цвет — нет.
  dnd::HintContext foreign;
  foreign.has_selection = true;
  foreign.can_view_sheet = true;
  const std::vector<dnd::Hint> foreign_hints = dnd::BottomHints(foreign);
  Expect(has(foreign_hints, dnd::Hint::kAttack) &&
             has(foreign_hints, dnd::Hint::kMoveRange),
         "a foreign token still shows attack and reach");
  Expect(has(foreign_hints, dnd::Hint::kConditions),
         "a foreign token still shows conditions");
  Expect(has(foreign_hints, dnd::Hint::kSheet),
         "a foreign character sheet opens for viewing");
  Expect(!has(foreign_hints, dnd::Hint::kColor) &&
             !has(foreign_hints, dnd::Hint::kClaim),
         "a foreign character hides colour and claim");

  // Свободный персонаж игроку без своего: забрать.
  dnd::HintContext claimable;
  claimable.has_selection = true;
  claimable.can_claim = true;
  const std::vector<dnd::Hint> claimable_hints = dnd::BottomHints(claimable);
  Expect(has(claimable_hints, dnd::Hint::kClaim),
         "a free character offers claim");
  dnd::HintContext dm_claim;
  dm_claim.is_dm = true;
  dm_claim.has_selection = true;
  dm_claim.can_dm_claim = true;
  Expect(has(dnd::BottomHints(dm_claim), dnd::Hint::kDmClaim),
         "the DM is offered to take a free character");
  Expect(!has(claimable_hints, dnd::Hint::kDmClaim),
         "a player is not offered the DM claim key");

  // DM: добавки роли, а ход — только в бою.
  dnd::HintContext dm;
  dm.is_dm = true;
  dm.has_selection = true;
  std::vector<dnd::Hint> dm_hints = dnd::BottomHints(dm);
  Expect(has(dm_hints, dnd::Hint::kDmSpawn) &&
             has(dm_hints, dnd::Hint::kBestiary) &&
             has(dm_hints, dnd::Hint::kSpellbook) &&
             has(dm_hints, dnd::Hint::kScenes) &&
             has(dm_hints, dnd::Hint::kDmUndo),
         "the DM gets spawn, bestiary, spellbook, scenes and undo");
  Expect(has(dm_hints, dnd::Hint::kColor), "the DM can recolour tokens");
  Expect(no_duplicates(dm_hints), "the DM hint lists every action once");
  Expect(!has(dm_hints, dnd::Hint::kDmTurn),
         "out of combat the DM has no turn key");
  dm.in_combat = true;
  dm_hints = dnd::BottomHints(dm);
  Expect(has(dm_hints, dnd::Hint::kDmTurn), "in combat the DM advances turns");

  // Прокрученный лог напоминает про End.
  dnd::HintContext scrolled;
  scrolled.log_scrolled = true;
  Expect(has(dnd::BottomHints(scrolled), dnd::Hint::kLogNewest),
         "a scrolled log hints at End");

  // Открытый режим показывает только свои клавиши.
  dnd::HintContext aoe;
  aoe.mode = dnd::HintMode::kAoe;
  aoe.is_dm = true;
  const std::vector<dnd::Hint> aoe_hints = dnd::BottomHints(aoe);
  Expect(aoe_hints.size() == 1 && aoe_hints[0] == dnd::Hint::kAoeKeys,
         "the area template shows only its own keys");
  dnd::HintContext sheet;
  sheet.mode = dnd::HintMode::kSheet;
  Expect(dnd::BottomHints(sheet) ==
             std::vector<dnd::Hint>{dnd::Hint::kSheetViewKeys},
         "a player's sheet shows only view keys");
  sheet.is_dm = true;
  Expect(
      dnd::BottomHints(sheet) == std::vector<dnd::Hint>{dnd::Hint::kSheetKeys},
      "the DM's sheet shows editing keys");
  dnd::HintContext conditions;
  conditions.mode = dnd::HintMode::kConditions;
  Expect(dnd::BottomHints(conditions) ==
             std::vector<dnd::Hint>{dnd::Hint::kConditionsViewKeys},
         "a player's conditions show only view keys");
  conditions.is_dm = true;
  Expect(dnd::BottomHints(conditions) ==
             std::vector<dnd::Hint>{dnd::Hint::kConditionsKeys},
         "the DM's conditions show editing keys");
  dnd::HintContext scenes;
  scenes.mode = dnd::HintMode::kScenes;
  Expect(dnd::BottomHints(scenes) ==
             std::vector<dnd::Hint>{dnd::Hint::kScenesKeys},
         "the scene list shows only its own keys");
  dnd::HintContext spellbook;
  spellbook.mode = dnd::HintMode::kSpellbook;
  Expect(dnd::BottomHints(spellbook) ==
             std::vector<dnd::Hint>{dnd::Hint::kSpellbookKeys},
         "the spellbook shows only its own keys");
  dnd::HintContext bestiary;
  bestiary.mode = dnd::HintMode::kBestiary;
  Expect(dnd::BottomHints(bestiary) ==
             std::vector<dnd::Hint>{dnd::Hint::kBestiaryKeys},
         "the bestiary shows only its own keys");
  dnd::HintContext actions;
  actions.mode = dnd::HintMode::kActions;
  Expect(dnd::BottomHints(actions) ==
             std::vector<dnd::Hint>{dnd::Hint::kActionsKeys},
         "the action panel shows only its own keys");
  dnd::HintContext combat;
  combat.mode = dnd::HintMode::kCombat;
  Expect(dnd::BottomHints(combat) ==
             std::vector<dnd::Hint>{dnd::Hint::kCombatKeys},
         "the combat panel shows only its own keys");
  // У каждого режима есть своя строка-подсказка, и она же остаётся в таблице
  // для DM: режим не смешивает клавиши стола со своими.
  Expect(no_duplicates(dm_hints) && !has(dm_hints, dnd::Hint::kSpellbookKeys),
         "mode keys do not leak into the table hint");
}

auto TestNavigation() -> void {
  Expect(dnd::WrapIndex(0, -1, 3) == 2, "wrapping left from the first item");
  Expect(dnd::WrapIndex(2, 1, 3) == 0, "wrapping right from the last item");
  Expect(dnd::WrapIndex(1, 3, 5) == 4, "wrapping skips whole laps");
  Expect(dnd::WrapIndex(4, 3, 5) == 2, "wrapping handles a negative result");
  Expect(dnd::WrapIndex(2, 1, 0) == 0, "an empty list wraps to zero");

  Expect(dnd::StepIndex(0, -1, 3) == 0, "the first item cannot step up");
  Expect(dnd::StepIndex(2, 1, 3) == 2, "the last item cannot step down");
  Expect(dnd::StepIndex(1, -1, 3) == 0, "stepping up moves one item");
  Expect(dnd::StepIndex(1, 1, 3) == 2, "stepping down moves one item");
  Expect(dnd::StepIndex(1, 0, 3) == 1, "a zero step keeps the index");
  Expect(dnd::StepIndex(5, 1, 3) == 2, "an out-of-range index is clamped");
  Expect(dnd::StepIndex(4, -1, 0) == 0, "an empty list steps to zero");

  Expect(dnd::IndexAfterDelete(0, 2) == 0,
         "deleting the first item opens the new first");
  Expect(dnd::IndexAfterDelete(1, 2) == 0,
         "deleting a middle item opens the previous one");
  Expect(dnd::IndexAfterDelete(2, 2) == 1,
         "deleting the last item opens the previous one");
  Expect(dnd::IndexAfterDelete(5, 2) == 1,
         "a stale removed index still opens the last remaining item");
  Expect(dnd::IndexAfterDelete(0, 0) == 0,
         "deleting the only item leaves index zero");

  Expect(dnd::IndexForDigit(1, 3) == 0, "digit 1 opens the first scene");
  Expect(dnd::IndexForDigit(3, 3) == 2, "digit 3 opens the third scene");
  Expect(!dnd::IndexForDigit(4, 3).has_value(),
         "a digit without a scene opens nothing");
  Expect(!dnd::IndexForDigit(0, 3).has_value(), "digit zero opens nothing");
  Expect(dnd::IndexForDigit(9, 10) == 8,
         "digit 9 reaches the ninth scene in a longer campaign");

  Expect(dnd::ScrollWindow(0, 1, 20, 9) == 1, "scrolling moves the window");
  Expect(dnd::ScrollWindow(3, -2, 20, 9) == 1, "scrolling back moves it up");
  Expect(dnd::ScrollWindow(0, -1, 20, 9) == 0,
         "the window stops at the first row");
  Expect(dnd::ScrollWindow(20, 1, 20, 9) == 11,
         "an out-of-range start is clamped to the last window");
  Expect(dnd::ScrollWindow(9, 5, 20, 9) == 11,
         "the window stops when the last row is visible");
  Expect(dnd::ScrollWindow(2, 3, 6, 9) == 0, "a short list never scrolls");
  Expect(dnd::ScrollWindow(1, 1, 9, 9) == 0,
         "a list of exactly one window does not scroll");
  Expect(dnd::ScrollWindow(4, 1, 20, 0) == 0, "an empty window starts at zero");

  Expect(dnd::CenterWindow(0, 20, 6) == 0,
         "centering the first row starts at zero");
  Expect(dnd::CenterWindow(10, 20, 6) == 7,
         "centering puts the row in the middle of the window");
  Expect(dnd::CenterWindow(19, 20, 6) == 14,
         "centering the last row stops at the end of the list");
  Expect(dnd::CenterWindow(3, 5, 6) == 0, "a short list is centered at zero");
  Expect(dnd::CenterWindow(10, 20, 0) == 0, "an empty window starts at zero");

  Expect(dnd::FollowWindow(0, 20, 8) == 0, "a row inside the window keeps it");
  Expect(dnd::FollowWindow(7, 20, 8) == 0,
         "the last visible row keeps the window");
  Expect(dnd::FollowWindow(8, 20, 8) == 1,
         "stepping past the window scrolls it by one");
  Expect(dnd::FollowWindow(19, 20, 8) == 12,
         "the window stops at the end of the list");
  Expect(dnd::FollowWindow(3, 5, 8) == 0, "a short list never scrolls");

  Expect(dnd::ClampRowToWindow(2, 5, 20, 8) == 5,
         "a scrolled-away row above the window moves to its first line");
  Expect(dnd::ClampRowToWindow(15, 5, 20, 8) == 12,
         "a row below the window moves to its last line");
  Expect(dnd::ClampRowToWindow(7, 5, 20, 8) == 7,
         "a visible row is left alone");
  Expect(dnd::ClampRowToWindow(19, 99, 20, 8) == 19,
         "a stale window start is clamped before keeping the row");
  Expect(dnd::ClampRowToWindow(5, 0, 0, 8) == 0,
         "an empty list clamps to zero");
}

auto TestEditorPaint() -> void {
  dnd::PaintDrag drag;
  Expect(!drag.Active(), "a paint stroke starts idle");
  const std::vector<dnd::Cell> idle = drag.Move(dnd::Cell{.x = 4, .y = 2});
  Expect(idle.empty() && !drag.Active(), "a move without Begin paints nothing");

  drag.Begin(dnd::Cell{.x = 0, .y = 0});
  Expect(drag.Move(dnd::Cell{.x = 0, .y = 0}).empty(),
         "the same cell paints nothing");
  const std::vector<dnd::Cell> diagonal = drag.Move(dnd::Cell{.x = 3, .y = 3});
  Expect(diagonal.size() == 4, "a diagonal stroke walks every cell");
  Expect(diagonal.front() == dnd::Cell{.x = 0, .y = 0} &&
             diagonal.back() == dnd::Cell{.x = 3, .y = 3},
         "the diagonal stroke includes both ends");
  Expect(diagonal[1] == dnd::Cell{.x = 1, .y = 1},
         "the diagonal stroke has no holes");

  const std::vector<dnd::Cell> jump = drag.Move(dnd::Cell{.x = 10, .y = 0});
  Expect(jump.size() == 8, "a far move paints every cell of the line");
  Expect(jump.front() == dnd::Cell{.x = 3, .y = 3} &&
             jump.back() == dnd::Cell{.x = 10, .y = 0},
         "the jump starts at the previous cell");
  Expect(jump[7] == dnd::Cell{.x = 10, .y = 0},
         "the jump ends exactly on the cursor cell");

  drag.End();
  Expect(!drag.Active(), "End finishes the stroke");
  Expect(drag.Move(dnd::Cell{.x = 0, .y = 0}).empty(),
         "a move right after End paints nothing");

  const std::vector<dnd::Cell> line =
      dnd::LineCells(dnd::Cell{.x = 5, .y = 5}, dnd::Cell{.x = 5, .y = 5});
  Expect(line.size() == 1 && line.front() == dnd::Cell{.x = 5, .y = 5},
         "a zero-length line is one cell");
}

auto TestEditorTokenMove() -> void {
  dnd::GridMap map(4, 4);
  std::vector<dnd::Token> tokens;
  dnd::Token first;
  first.id = 1;
  first.name = "Первый";
  first.cell = dnd::Cell{.x = 1, .y = 1};
  tokens.push_back(first);
  dnd::Token second;
  second.id = 2;
  second.name = "Второй";
  second.cell = dnd::Cell{.x = 2, .y = 1};
  tokens.push_back(second);

  Expect(dnd::CanPlaceToken(map, tokens, dnd::Cell{.x = 0, .y = 0}, 1),
         "a free floor cell accepts a token");
  Expect(!dnd::CanPlaceToken(map, tokens, dnd::Cell{.x = 2, .y = 1}, 1),
         "a cell with another token is occupied");
  Expect(dnd::CanPlaceToken(map, tokens, dnd::Cell{.x = 2, .y = 1}, 2),
         "the moving token does not block its own cell");
  Expect(!dnd::CanPlaceToken(map, tokens, dnd::Cell{.x = 4, .y = 0}, 1),
         "a cell outside the map is rejected");
  map.SetTerrain(dnd::Cell{.x = 3, .y = 3}, dnd::Terrain::kWall);
  Expect(!dnd::CanPlaceToken(map, tokens, dnd::Cell{.x = 3, .y = 3}, 1),
         "a wall cell is rejected");

  Expect(dnd::MoveTokenToCell(tokens, map, 1, dnd::Cell{.x = 0, .y = 0}),
         "a free cell moves the token");
  Expect(tokens[0].cell == dnd::Cell{.x = 0, .y = 0}, "the token moved");
  Expect(!dnd::MoveTokenToCell(tokens, map, 1, dnd::Cell{.x = 2, .y = 1}),
         "a move onto another token is refused");
  Expect(tokens[0].cell == dnd::Cell{.x = 0, .y = 0},
         "a refused move keeps the position");
  Expect(!dnd::MoveTokenToCell(tokens, map, 1, dnd::Cell{.x = 0, .y = 0}),
         "a move to the same cell changes nothing");
  Expect(!dnd::MoveTokenToCell(tokens, map, 9, dnd::Cell{.x = 0, .y = 2}),
         "an unknown token does not move");

  Expect(dnd::TrimTokenName("  Гоблин \t") == "Гоблин",
         "a token name is trimmed");
  Expect(dnd::TrimTokenName("   ").empty(), "a blank token name is empty");
}

auto TestFocusOrder() -> void {
  // Цепочка Tab: из «нет фокуса» обход начинается с края, дальше по кругу.
  Expect(
      dnd::NextFocusIndex(dnd::kNoFocus, 4, dnd::FocusDirection::kForward) == 0,
      "Tab from nowhere focuses the first widget");
  Expect(dnd::NextFocusIndex(dnd::kNoFocus, 4,
                             dnd::FocusDirection::kBackward) == 3,
         "Shift+Tab from nowhere focuses the last widget");
  Expect(dnd::NextFocusIndex(0, 4, dnd::FocusDirection::kForward) == 1,
         "Tab moves forward");
  Expect(dnd::NextFocusIndex(3, 4, dnd::FocusDirection::kForward) == 0,
         "Tab wraps to the first widget");
  Expect(dnd::NextFocusIndex(0, 4, dnd::FocusDirection::kBackward) == 3,
         "Shift+Tab wraps to the last widget");
  Expect(
      dnd::NextFocusIndex(2, 0, dnd::FocusDirection::kForward) == dnd::kNoFocus,
      "an empty chain has no focus");
  Expect(dnd::NextFocusIndex(7, 3, dnd::FocusDirection::kForward) == 0,
         "a stale focus restarts the walk from the edge");

  Expect(dnd::FocusIndexValid(0, 2) && dnd::FocusIndexValid(1, 2),
         "focus inside the chain is valid");
  Expect(!dnd::FocusIndexValid(dnd::kNoFocus, 2) && !dnd::FocusIndexValid(2, 2),
         "no focus and out-of-range indexes are invalid");
}

auto TestTextFieldState() -> void {
  dnd::TextFieldState field(8);
  Expect(!field.focused && field.edit.MaxBytes() == 8,
         "a new field is out of focus and keeps its byte limit");

  field.edit.SetText("привет");
  field.edit.MoveCaret(dnd::CaretMove::kCharLeft, false);
  field.Focus(10.0);
  Expect(field.focused && field.edit.Caret() == field.edit.Size(),
         "focus puts the caret at the end");
  Expect(field.blink.Visible(10.0),
         "focus restarts the blink at the visible phase");
  Expect(!field.blink.Visible(10.0 + dnd::kCaretBlinkSeconds),
         "the caret hides after one half period");
  Expect(field.blink.Visible(10.0 + 2.0 * dnd::kCaretBlinkSeconds),
         "the caret comes back on the next phase");

  field.edit.SelectAll();
  field.Touch(12.0);
  Expect(field.blink.Visible(12.0) && field.edit.HasSelection(),
         "a touch revives the caret and keeps the selection");
  field.Blur();
  Expect(!field.focused && !field.edit.HasSelection(),
         "blur collapses the selection");

  // Состав IME (preedit) живёт вне текста и снимается при потере фокуса.
  field.SetComposition("にほん");
  Expect(field.HasComposition() && field.composition == "にほん" &&
             field.edit.Text() == "прив",
         "composition is shown beside the text, not inserted into it");
  field.Focus(20.0);
  Expect(!field.HasComposition(), "focus starts without a composition");
  field.SetComposition("にほん");
  field.Blur();
  Expect(!field.HasComposition(), "blur drops the unfinished composition");
  field.SetComposition("にほん");
  field.ClearComposition();
  Expect(!field.HasComposition(), "clear composition drops the preedit");

  // Прокрутка: пока текст влезает, её нет; каретка справа держит запас.
  Expect(dnd::ClampFieldScroll(0.0F, 40.0F, 120.0F, 200.0F) == 0.0F,
         "a short text never scrolls");
  Expect(dnd::ClampFieldScroll(0.0F, 195.0F, 400.0F, 200.0F) ==
             195.0F - 200.0F + dnd::kFieldScrollMargin,
         "a caret at the right edge scrolls the text");
  Expect(dnd::ClampFieldScroll(500.0F, 480.0F, 400.0F, 200.0F) == 200.0F,
         "scrolling stops at the end of the text");
  Expect(dnd::ClampFieldScroll(120.0F, 100.0F, 400.0F, 200.0F) == 100.0F,
         "a caret behind the window scrolls back to it");
}

auto TestSceneDeleteRules() -> void {
  dnd::Campaign campaign = dnd::MakeCampaign(dnd::GameSnapshot{}, "Одна");
  Expect(!dnd::CanDeleteScene(campaign),
         "the last scene of a campaign cannot be deleted");
  campaign.scenes.push_back(dnd::Scene{.id = dnd::NextSceneId(campaign),
                                       .name = "Вторая",
                                       .note = "",
                                       .snapshot = {}});
  Expect(dnd::CanDeleteScene(campaign),
         "a campaign with two scenes allows deletion");
}

auto TestMenuFocusChain() -> void {
  // Цепочка Tab: вкладки, поля вкладки, кнопка действия. Индекс вкладки равен
  // её значению, поэтому клик по вкладке сразу даёт индекс фокуса.
  const std::span<const dnd::MenuFocusItem> host =
      dnd::MenuFocusChain(dnd::MenuTab::kHost);
  Expect(host.size() == 6,
         "the host tab has three tabs, two fields and the button");
  Expect(host[0].tab == dnd::MenuTab::kHost &&
             host[1].tab == dnd::MenuTab::kJoin &&
             host[2].tab == dnd::MenuTab::kEditor,
         "tabs open the focus chain");
  Expect(host[3].field == dnd::MenuField::kPort &&
             host[4].field == dnd::MenuField::kPassword,
         "host fields follow the tabs");
  Expect(host.back().action, "the action button closes the host chain");

  const std::span<const dnd::MenuFocusItem> join =
      dnd::MenuFocusChain(dnd::MenuTab::kJoin);
  Expect(join.size() == 8, "the join tab has four fields");
  Expect(join[3].field == dnd::MenuField::kAddress &&
             join[6].field == dnd::MenuField::kPassword,
         "join fields keep the Tab order of the tab");
  Expect(join.back().action, "the join tab ends with the button");

  const std::span<const dnd::MenuFocusItem> editor =
      dnd::MenuFocusChain(dnd::MenuTab::kEditor);
  Expect(editor.size() == 4 && editor.back().action,
         "the editor tab has no fields");

  Expect(
      dnd::MenuFocusIndexOf(dnd::MenuTab::kJoin, dnd::MenuField::kAddress) == 3,
      "the address sits right after the tabs");
  Expect(dnd::MenuFocusIndexOf(dnd::MenuTab::kHost, dnd::MenuField::kAddress) ==
             dnd::kNoFocus,
         "a field of another tab is not in the chain");
}

auto TestChatInput() -> void {
  dnd::ChatInput chat;
  Expect(!chat.Active() && chat.Text().empty(), "chat starts closed");
  chat.Open();
  Expect(chat.Active() && chat.Text().empty(), "Enter opens an empty line");
  chat.Append("привет");
  Expect(chat.Text() == "привет", "chat accepts Cyrillic text");
  chat.Backspace();
  Expect(chat.Text() == "приве", "backspace removes a whole code point");
  chat.Backspace();
  Expect(chat.Text() == "прив", "backspace keeps the line valid");

  chat.OpenWith("/aoe ");
  Expect(chat.Active() && chat.Text() == "/aoe ",
         "the area template primes the damage command");
  const std::string taken = chat.Take();
  Expect(taken == "/aoe " && chat.Text().empty() && chat.Active(),
         "taking the line clears it and keeps the input open");
  chat.Close();
  Expect(!chat.Active() && chat.Text().empty(), "Esc closes and clears");

  chat.Open();
  for (int i = 0; i < 100; ++i) {
    chat.Append("я");
  }
  Expect(chat.Text().size() == dnd::kMaxChatInputBytes,
         "chat stops at the byte limit");
  chat.Append("я");
  Expect(chat.Text().size() == dnd::kMaxChatInputBytes &&
             dnd::PreviousCodePointStart(chat.Text()) ==
                 dnd::kMaxChatInputBytes - 2,
         "the byte limit never splits a Cyrillic letter");

  // Каретка строки чата: текст вставляется в позицию, а не только в конец.
  dnd::ChatInput typed;
  typed.Open(0.0);
  typed.Append("привет", 0.0);
  Expect(typed.Field().edit.Caret() == typed.Text().size(),
         "typing leaves the caret at the end");
  typed.Field().edit.MoveCaret(dnd::CaretMove::kCharLeft, false);
  typed.Append("!", 0.0);
  Expect(typed.Text() == "приве!т",
         "text is inserted at the caret, not only at the end");
  typed.Field().edit.SelectAll();
  typed.Backspace();
  Expect(typed.Text().empty(), "backspace with a selection clears the line");
}

auto TestChatHistory() -> void {
  dnd::ChatHistory history;
  std::string line;
  Expect(!history.Browsing() && !history.Previous("", line),
         "an empty history has nothing to browse");

  history.Push("/roll d20");
  history.Push("/roll d20");
  history.Push("");
  Expect(history.Size() == 1, "duplicates and empty lines are not stored");
  history.Push("/heal 5");
  Expect(history.Size() == 2, "a different line is stored");

  // Стрелка вверх начинает просмотр только с пустого поля.
  Expect(!history.Previous("черновик", line),
         "browsing does not start over typed text");
  Expect(history.Previous("", line) && line == "/heal 5" && history.Browsing(),
         "the first arrow up shows the newest line");
  Expect(history.Previous("", line) && line == "/roll d20",
         "the next arrow up goes back");
  Expect(!history.Previous("", line), "the start of history stops browsing");
  Expect(history.Next(line) && line == "/heal 5",
         "the arrow down goes forward");
  Expect(history.Next(line) && line.empty() && !history.Browsing(),
         "going past the newest line restores the saved draft");
  Expect(!history.Next(line), "the arrow down does nothing without browsing");

  // Черновик, который был в поле до первого шага, возвращается на выходе.
  Expect(history.Previous("", line) && history.Previous("", line) &&
             line == "/roll d20",
         "browsing reaches the oldest line");
  Expect(history.Next(line) && history.Next(line) && line.empty(),
         "leaving history returns the empty draft");
  history.Reset();
  Expect(!history.Browsing(), "reset ends the browse");

  // Предел истории: самые старые строки вытесняются.
  dnd::ChatHistory bounded;
  for (int i = 0; i < 60; ++i) {
    bounded.Push("строка " + std::to_string(i));
  }
  Expect(bounded.Size() == dnd::kMaxChatHistoryLines,
         "the chat history keeps its last lines");
  std::string oldest;
  (void)bounded.Previous("", oldest);
  while (bounded.Previous("", oldest)) {
  }
  Expect(oldest == "строка 10", "the oldest line is evicted, not the newest");
}

}  // namespace

auto RunUiModelTests() -> void {
  TestCamera();
  TestAutosave();
  TestLogScroll();
  TestScrollbar();
  TestMarquee();
  TestDeleteConfirm();
  TestStatusMessage();
  TestMenuModel();
  TestUiHint();
  TestNavigation();
  TestEditorPaint();
  TestEditorTokenMove();
  TestSceneDeleteRules();
  TestFocusOrder();
  TestTextFieldState();
  TestMenuFocusChain();
  TestChatInput();
  TestChatHistory();
}
