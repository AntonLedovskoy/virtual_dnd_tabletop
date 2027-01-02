#include "core/menu_model.h"

#include <array>
#include <charconv>
#include <system_error>

#include "core/focus_order.h"

namespace dnd {
namespace {
constexpr std::array<MenuField, 2> kHostFields{
    MenuField::kPort,
    MenuField::kPassword,
};
constexpr std::array<MenuField, 4> kJoinFields{
    MenuField::kAddress,
    MenuField::kPort,
    MenuField::kName,
    MenuField::kPassword,
};

auto ParsePositiveInt(std::string_view text, int& value) -> bool {
  if (text.empty()) {
    return false;
  }
  int parsed = 0;
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
      parsed <= 0) {
    return false;
  }
  value = parsed;
  return true;
}
}  // namespace

auto MenuFieldOrder(MenuTab tab) -> std::span<const MenuField> {
  switch (tab) {
    case MenuTab::kHost:
      return kHostFields;
    case MenuTab::kJoin:
      return kJoinFields;
    case MenuTab::kEditor:
      break;
  }
  return {};
}

auto MenuFieldLimit(MenuField field) -> std::size_t {
  switch (field) {
    case MenuField::kAddress:
      return kMenuAddressBytes;
    case MenuField::kPort:
      return kMenuPortBytes;
    case MenuField::kName:
      return kMenuNameBytes;
    case MenuField::kPassword:
      return kMenuPasswordBytes;
    case MenuField::kNone:
      break;
  }
  return 0;
}

auto MenuFieldEdit(MenuState& menu, MenuField field) -> TextFieldState* {
  if (menu.tab == MenuTab::kEditor) {
    return nullptr;
  }
  switch (field) {
    case MenuField::kAddress:
      return menu.tab == MenuTab::kJoin ? &menu.address : nullptr;
    case MenuField::kPort:
      return &menu.port;
    case MenuField::kName:
      return menu.tab == MenuTab::kJoin ? &menu.name : nullptr;
    case MenuField::kPassword:
      return &menu.password;
    case MenuField::kNone:
      break;
  }
  return nullptr;
}

auto MenuFieldEdit(const MenuState& menu, MenuField field)
    -> const TextFieldState* {
  // Вкладка «Карта» полей не рисует и не редактирует их, но редактор по Enter
  // отдаёт игру и читает порт и пароль хоста из тех же полей меню.
  switch (field) {
    case MenuField::kAddress:
      return menu.tab == MenuTab::kJoin ? &menu.address : nullptr;
    case MenuField::kPort:
      return &menu.port;
    case MenuField::kName:
      return menu.tab == MenuTab::kJoin ? &menu.name : nullptr;
    case MenuField::kPassword:
      return &menu.password;
    case MenuField::kNone:
      break;
  }
  return nullptr;
}

auto MenuFieldText(const MenuState& menu, MenuField field) -> std::string_view {
  const TextFieldState* edit = MenuFieldEdit(menu, field);
  return edit == nullptr ? std::string_view{} : edit->edit.Text();
}

auto ActiveMenuEdit(MenuState& menu) -> TextFieldState* {
  return MenuFieldEdit(menu, menu.active_field);
}

auto MenuFocusChain(MenuTab tab) -> std::span<const MenuFocusItem> {
  // Вкладки идут первыми и в порядке MenuTab: индекс вкладки в цепочке равен
  // её значению, поэтому клик по вкладке сразу даёт индекс фокуса.
  static constexpr std::array<MenuFocusItem, 3> k_tabs{
      {
          {.tab = MenuTab::kHost, .field = MenuField::kNone, .action = false},
          {.tab = MenuTab::kJoin, .field = MenuField::kNone, .action = false},
          {.tab = MenuTab::kEditor, .field = MenuField::kNone, .action = false},
      },
  };
  static constexpr std::array<MenuFocusItem, 6> k_host_chain{
      {
          k_tabs[0],
          k_tabs[1],
          k_tabs[2],
          {.tab = MenuTab::kHost, .field = MenuField::kPort, .action = false},
          {
              .tab = MenuTab::kHost,
              .field = MenuField::kPassword,
              .action = false,
          },
          {.tab = MenuTab::kHost, .field = MenuField::kNone, .action = true},
      },
  };
  static constexpr std::array<MenuFocusItem, 8> k_join_chain{
      {
          k_tabs[0],
          k_tabs[1],
          k_tabs[2],
          {
              .tab = MenuTab::kJoin,
              .field = MenuField::kAddress,
              .action = false,
          },
          {.tab = MenuTab::kJoin, .field = MenuField::kPort, .action = false},
          {.tab = MenuTab::kJoin, .field = MenuField::kName, .action = false},
          {
              .tab = MenuTab::kJoin,
              .field = MenuField::kPassword,
              .action = false,
          },
          {.tab = MenuTab::kJoin, .field = MenuField::kNone, .action = true},
      },
  };
  static constexpr std::array<MenuFocusItem, 4> k_editor_chain{
      {
          k_tabs[0],
          k_tabs[1],
          k_tabs[2],
          {.tab = MenuTab::kEditor, .field = MenuField::kNone, .action = true},
      },
  };
  switch (tab) {
    case MenuTab::kHost:
      return k_host_chain;
    case MenuTab::kJoin:
      return k_join_chain;
    case MenuTab::kEditor:
      break;
  }
  return k_editor_chain;
}

auto MenuFocusIndexOf(MenuTab tab, MenuField field) -> int {
  const std::span<const MenuFocusItem> chain = MenuFocusChain(tab);
  for (std::size_t index = 0; index < chain.size(); ++index) {
    if (chain[index].field == field && !chain[index].action) {
      return static_cast<int>(index);
    }
  }
  return kNoFocus;
}

auto ParsePort(std::string_view text, std::uint16_t& port) -> bool {
  int value = 0;
  if (!ParsePositiveInt(text, value) || value > 65535) {
    return false;
  }
  port = static_cast<std::uint16_t>(value);
  return true;
}

auto SplitHostPort(std::string_view text) -> HostAddress {
  HostAddress address{.host = std::string(text)};
  const std::size_t colon = text.rfind(':');
  if (colon == std::string_view::npos || colon + 1 >= text.size()) {
    return address;
  }
  std::uint16_t port = 0;
  if (!ParsePort(text.substr(colon + 1), port)) {
    return address;
  }
  address.host = std::string(text.substr(0, colon));
  address.port = port;
  address.has_port = true;
  return address;
}

auto SummarizeParty(const Overlay& overlay, bool exists, bool mismatch)
    -> PartySummary {
  PartySummary summary;
  if (!exists) {
    return summary;
  }
  if (mismatch) {
    summary.state = PartyState::kMismatch;
    return summary;
  }
  if (!HasOverlayChanges(overlay)) {
    summary.state = PartyState::kNew;
    return summary;
  }
  summary.state = PartyState::kContinued;
  summary.changed_scenes = overlay.scenes.size();
  for (const OverlayScene& scene : overlay.scenes) {
    if (scene.snapshot.has_value()) {
      ++summary.played_scenes;
    }
  }
  return summary;
}

auto MenuCommandForChar(MenuTab tab, char key) -> MenuCommand {
  if (tab != MenuTab::kHost) {
    return MenuCommand::kNone;
  }
  switch (key) {
    case 'n':
    case 'N':
      return MenuCommand::kNewParty;
    case 'r':
    case 'R':
      return MenuCommand::kResetScene;
    case 'a':
    case 'A':
      return MenuCommand::kAcceptParty;
    default:
      return MenuCommand::kNone;
  }
}

}  // namespace dnd
