#include "render/menu_renderer.h"

#include <algorithm>
#include <span>
#include <string>

#include "app/strings.h"
#include "core/focus_order.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {
namespace {

constexpr SDL_Color kBackground{
    .r = 0x18, .g = 0x18, .b = 0x20, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kPanel{
    .r = 0x0c, .g = 0x0c, .b = 0x12, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kBorder{
    .r = 0x3a, .g = 0x3a, .b = 0x48, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kActive{
    .r = 0x6c, .g = 0xa8, .b = 0xff, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kText{
    .r = 0xdc, .g = 0xdc, .b = 0xe4, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kHint{
    .r = 0x80, .g = 0x80, .b = 0x90, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kButton{
    .r = 0x50, .g = 0x7a, .b = 0xc8, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kButtonDisabled{
    .r = 0x32, .g = 0x32, .b = 0x40, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kButtonText{
    .r = 0xff, .g = 0xff, .b = 0xff, .a = SDL_ALPHA_OPAQUE};
constexpr SDL_Color kError{
    .r = 0xff, .g = 0x90, .b = 0x90, .a = SDL_ALPHA_OPAQUE};

constexpr float kPanelWidth = 640.0F;
constexpr float kPanelHeight = 660.0F;
constexpr float kFieldHeight = 44.0F;
// Диалог несовпадения версий: шире кнопки, но уже панели меню.
constexpr float kMismatchWidth = 560.0F;
constexpr float kMismatchHeight = 280.0F;
constexpr float kMismatchButtonHeight = 40.0F;

auto SetDrawColor(SDL_Renderer* renderer, SDL_Color color) -> void {
  SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
}

auto PartyText(const MenuState& state) -> std::string {
  std::string text(strings::kPartyLabel);
  switch (state.party_state) {
    case PartyState::kNone:
      text += strings::kPartyNone;
      break;
    case PartyState::kNew:
      text += strings::kPartyNew;
      break;
    case PartyState::kContinued:
      text += strings::kPartyContinued;
      text += std::to_string(state.party_scenes);
      break;
    case PartyState::kMismatch:
      text += strings::kPartyMismatch;
      break;
  }
  return text;
}

// Поле меню рисуется тем же виджетом, что и остальные поля ввода: рамка по
// фокусу, каретка с миганием, выделение, маска пароля по code point.
auto DrawField(SDL_Renderer* renderer, TextRenderer* text,
               TextFieldCache& cache, const SDL_FRect& rect,
               std::string_view label, TextFieldState& field, bool password,
               double now) -> void {
  if (text == nullptr || rect.w <= 0.0F || rect.h <= 0.0F) {
    return;
  }
  const SDL_FRect inner = TextFieldTextRect(rect);
  const TextFieldMetrics& metrics =
      cache.Get(*text, field.edit.Text(), password);
  // Прокрутку держим только у сфокусированного поля: иначе ушёл бы текст у
  // поля, в котором никто не набирает.
  if (field.focused) {
    const std::size_t caret = BoundaryIndexOfByte(metrics, field.edit.Caret());
    const float caret_x = metrics.boundary_x[caret];
    field.scroll_x = ClampFieldScroll(field.scroll_x, caret_x,
                                      metrics.boundary_x.back(), inner.w);
  } else {
    field.scroll_x = 0.0F;
  }
  const TextFieldView view{
      .text = field.edit.Text(),
      .caret = field.edit.Caret(),
      .anchor = field.edit.Anchor(),
      .scroll_x = field.scroll_x,
      .focused = field.focused,
      .caret_visible = field.blink.Visible(now),
      .password = password,
      .placeholder = {},
      .label = label,
  };
  DrawTextField(renderer, text, cache, rect, view, DefaultTextFieldStyle());
}

// Модальный диалог поверх меню: версии сторон, вердикт и кнопки. Рисуется
// последним, чтобы шапка и поля меню под ним не перекрывали текст.
auto DrawMismatch(SDL_Renderer* renderer, TextRenderer* text,
                  const MenuLayout& layout, const MenuMismatch& mismatch)
    -> void {
  if (text == nullptr || !mismatch.visible) {
    return;
  }
  DrawPanelBox(renderer, layout.mismatch_panel, kBackground, kActive);

  const float left = layout.mismatch_panel.x + 20.0F;
  const float width = layout.mismatch_panel.w - 40.0F;
  float y = layout.mismatch_panel.y + 18.0F;
  text->Draw(mismatch.title, left, y, kText, width);
  y += 40.0F;
  constexpr float line_step = 24.0F;
  text->Draw(mismatch.mine, left, y, kText, width);
  y += line_step;
  text->Draw(mismatch.host, left, y, kText, width);
  y += line_step;
  text->Draw(mismatch.latest, left, y, kHint, width);
  y += line_step + 8.0F;
  text->DrawWrapped(mismatch.advice, left, y, kHint, width);
  text->Draw(std::string(strings::kMismatchHint), left,
             layout.mismatch_action.y - 28.0F, kHint, width);

  SetDrawColor(renderer, kButtonDisabled);
  SDL_RenderFillRect(renderer, &layout.mismatch_close);
  SetDrawColor(renderer, kBorder);
  SDL_RenderRect(renderer, &layout.mismatch_close);
  text->DrawCentered(mismatch.close, layout.mismatch_close, kText);
  if (!mismatch.action.empty()) {
    SetDrawColor(renderer, kButton);
    SDL_RenderFillRect(renderer, &layout.mismatch_action);
    SetDrawColor(renderer, kBorder);
    SDL_RenderRect(renderer, &layout.mismatch_action);
    text->DrawCentered(mismatch.action, layout.mismatch_action, kButtonText);
  }
}

}  // namespace

auto ComputeMenuLayout(int window_width, int window_height, MenuTab tab)
    -> MenuLayout {
  const float panel_x = (static_cast<float>(window_width) - kPanelWidth) / 2.0F;
  const float panel_y =
      (static_cast<float>(window_height) - kPanelHeight) / 2.0F;
  const float field_x = panel_x + 40.0F;
  const float field_width = kPanelWidth - 80.0F;

  MenuLayout layout{};
  layout.host_tab = SDL_FRect{panel_x + 30.0F, panel_y + 80.0F, 180.0F, 44.0F};
  layout.join_tab = SDL_FRect{panel_x + 230.0F, panel_y + 80.0F, 180.0F, 44.0F};
  layout.editor_tab =
      SDL_FRect{panel_x + 430.0F, panel_y + 80.0F, 180.0F, 44.0F};
  // Шапка: строка названия и, при обновлении, полоса с кнопками вместо
  // подзаголовка. Раскладка полей ниже не сдвигается.
  layout.update_banner =
      SDL_FRect{field_x, panel_y + 34.0F, field_width, 42.0F};
  constexpr float button_height = 32.0F;
  constexpr float dismiss_width = 80.0F;
  constexpr float action_width = 248.0F;
  constexpr float banner_padding = 6.0F;
  layout.update_dismiss =
      SDL_FRect{field_x + field_width - banner_padding - dismiss_width,
                panel_y + 39.0F, dismiss_width, button_height};
  layout.update_action =
      SDL_FRect{layout.update_dismiss.x - 8.0F - action_width, panel_y + 39.0F,
                action_width, button_height};
  // Диалог версий стоит по центру окна: он модальный и не зависит от вкладки.
  const float mismatch_x =
      (static_cast<float>(window_width) - kMismatchWidth) / 2.0F;
  const float mismatch_y =
      (static_cast<float>(window_height) - kMismatchHeight) / 2.0F;
  layout.mismatch_panel =
      SDL_FRect{mismatch_x, mismatch_y, kMismatchWidth, kMismatchHeight};
  layout.mismatch_action =
      SDL_FRect{mismatch_x + 20.0F,
                mismatch_y + kMismatchHeight - 20.0F - kMismatchButtonHeight,
                280.0F, kMismatchButtonHeight};
  layout.mismatch_close =
      SDL_FRect{mismatch_x + kMismatchWidth - 20.0F - 160.0F,
                mismatch_y + kMismatchHeight - 20.0F - kMismatchButtonHeight,
                160.0F, kMismatchButtonHeight};
  if (tab == MenuTab::kEditor) {
    layout.action_button =
        SDL_FRect{field_x, panel_y + 200.0F, field_width, 50.0F};
  } else if (tab == MenuTab::kHost) {
    // Вкладка хоста плотнее остальных: под кнопкой ещё адрес, подсказка про
    // порт, статус и нижняя подсказка, и всё это должно влезать в панель.
    layout.port_field =
        SDL_FRect{field_x, panel_y + 172.0F, field_width, kFieldHeight};
    layout.password_field =
        SDL_FRect{field_x, panel_y + 260.0F, field_width, kFieldHeight};
    layout.campaign_line =
        SDL_FRect{field_x, panel_y + 314.0F, field_width, 24.0F};
    layout.party_line =
        SDL_FRect{field_x, panel_y + 390.0F, field_width, 44.0F};
    layout.action_button =
        SDL_FRect{field_x, panel_y + 442.0F, field_width, 50.0F};
  } else {
    layout.address_field =
        SDL_FRect{field_x, panel_y + 160.0F, field_width, kFieldHeight};
    layout.port_field =
        SDL_FRect{field_x, panel_y + 240.0F, field_width, kFieldHeight};
    layout.name_field =
        SDL_FRect{field_x, panel_y + 320.0F, field_width, kFieldHeight};
    layout.password_field =
        SDL_FRect{field_x, panel_y + 400.0F, field_width, kFieldHeight};
    layout.action_button =
        SDL_FRect{field_x, panel_y + 490.0F, field_width, 50.0F};
  }
  return layout;
}

auto MenuFieldRect(const MenuLayout& layout, MenuField field) -> SDL_FRect {
  switch (field) {
    case MenuField::kAddress:
      return layout.address_field;
    case MenuField::kPort:
      return layout.port_field;
    case MenuField::kName:
      return layout.name_field;
    case MenuField::kPassword:
      return layout.password_field;
    case MenuField::kNone:
      break;
  }
  return SDL_FRect{};
}

auto DrawMenu(SDL_Renderer* renderer, TextRenderer* text, MenuState& state,
              MenuFieldCaches& caches, int focus, double now,
              const std::vector<std::string>& local_addresses,
              const MenuUpdate& update, const MenuMismatch& mismatch) -> void {
  int window_width = 0;
  int window_height = 0;
  if (text == nullptr || !RenderSize(renderer, window_width, window_height)) {
    return;
  }
  SetDrawColor(renderer, kBackground);
  SDL_RenderClear(renderer);

  const auto panel_x = (static_cast<float>(window_width) - kPanelWidth) / 2.0F;
  const auto panel_y =
      (static_cast<float>(window_height) - kPanelHeight) / 2.0F;
  const SDL_FRect panel{panel_x, panel_y, kPanelWidth, kPanelHeight};
  DrawPanelBox(renderer, panel, kPanel, kBorder);

  const auto field_width = kPanelWidth - 80.0F;
  text->Draw(std::string(strings::kMenuTitle), panel_x + 40.0F, panel_y + 8.0F,
             kText, field_width);
  if (state.tab == MenuTab::kHost && !state.version.empty()) {
    const std::string version =
        std::string(strings::kVersionLabel) + state.version + " | " +
        std::string(strings::kProtocolLabel) + std::to_string(state.protocol);
    const TextMetrics metrics = text->Measure(version);
    text->Draw(version, panel_x + kPanelWidth - 40.0F - metrics.width,
               panel_y + 8.0F, kHint);
  }
  if (!update.visible) {
    text->Draw(std::string(strings::kMenuSubtitle), panel_x + 40.0F,
               panel_y + 48.0F, kHint, field_width);
  }

  const MenuLayout layout =
      ComputeMenuLayout(window_width, window_height, state.tab);

  if (update.visible) {
    // Версия и кнопки на месте подзаголовка: шапка не раздвигает поля.
    DrawPanelBox(renderer, layout.update_banner, kPanel, kActive);
    const float text_width =
        layout.update_action.x - (layout.update_banner.x + 12.0F) - 10.0F;
    const TextMetrics metrics = text->Measure(update.message);
    text->Draw(update.message, layout.update_banner.x + 12.0F,
               layout.update_banner.y +
                   ((layout.update_banner.h - metrics.height) / 2.0F),
               kText, text_width);
    SetDrawColor(renderer, update.action_enabled ? kButton : kButtonDisabled);
    SDL_RenderFillRect(renderer, &layout.update_action);
    SetDrawColor(renderer, kBorder);
    SDL_RenderRect(renderer, &layout.update_action);
    SDL_RenderRect(renderer, &layout.update_dismiss);
    text->DrawCentered(update.action, layout.update_action, kButtonText);
    text->DrawCentered(update.dismiss, layout.update_dismiss, kText);
  }

  SetDrawColor(renderer, state.tab == MenuTab::kHost ? kActive : kPanel);
  SDL_RenderFillRect(renderer, &layout.host_tab);
  SetDrawColor(renderer, state.tab == MenuTab::kJoin ? kActive : kPanel);
  SDL_RenderFillRect(renderer, &layout.join_tab);
  SetDrawColor(renderer, state.tab == MenuTab::kEditor ? kActive : kPanel);
  SDL_RenderFillRect(renderer, &layout.editor_tab);
  SetDrawColor(renderer, kBorder);
  SDL_RenderRect(renderer, &layout.host_tab);
  SDL_RenderRect(renderer, &layout.join_tab);
  SDL_RenderRect(renderer, &layout.editor_tab);
  text->DrawCentered(std::string(strings::kHostTab), layout.host_tab,
                     state.tab == MenuTab::kHost ? kButtonText : kText);
  text->DrawCentered(std::string(strings::kJoinTab), layout.join_tab,
                     state.tab == MenuTab::kJoin ? kButtonText : kText);
  text->DrawCentered(std::string(strings::kEditorTab), layout.editor_tab,
                     state.tab == MenuTab::kEditor ? kButtonText : kText);

  if (state.tab == MenuTab::kHost) {
    DrawField(renderer, text, caches.port, layout.port_field,
              std::string(strings::kPort), state.port, false, now);
    DrawField(renderer, text, caches.password, layout.password_field,
              std::string(strings::kPasswordOptional), state.password, true,
              now);
    // Что именно начнётся по кнопке: файл кампании, активная сцена и размер.
    const std::string campaign =
        state.campaign_file.empty() ? "—" : state.campaign_file;
    text->Draw(
        std::string(strings::kCampaignFile) + campaign + " (" +
            std::to_string(
                state.campaign_count == 0 ? 0 : state.campaign_index + 1) +
            "/" + std::to_string(state.campaign_count) + ")",
        layout.campaign_line.x, layout.campaign_line.y, kText, field_width);
    const std::string scene = state.scene_name.empty() ? "—" : state.scene_name;
    text->Draw(std::string(strings::kCampaignScene) + scene + " | " +
                   std::string(strings::kCampaignSceneCount) +
                   std::to_string(state.scene_count),
               panel_x + 40.0F, layout.campaign_line.y + 22.0F, kText,
               field_width);
    text->Draw(std::string(strings::kCampaignHint), panel_x + 40.0F,
               layout.campaign_line.y + 46.0F, kHint, field_width);
    const bool mismatch = state.party_state == PartyState::kMismatch;
    text->Draw(PartyText(state), layout.party_line.x, layout.party_line.y,
               mismatch ? kError : kText, field_width);
    // Высота строки партии для правильного смещения подсказки
    const float party_text_height =
        text->Measure(PartyText(state), field_width).height;
    const std::string_view hint =
        mismatch ? strings::kPartyMismatchHint : strings::kPartyHint;
    text->Draw(hint, layout.party_line.x,
               layout.party_line.y + party_text_height + 6.0F, kHint,
               field_width);
  } else if (state.tab == MenuTab::kJoin) {
    DrawField(renderer, text, caches.address, layout.address_field,
              std::string(strings::kAddress), state.address, false, now);
    DrawField(renderer, text, caches.port, layout.port_field,
              std::string(strings::kPort), state.port, false, now);
    DrawField(renderer, text, caches.name, layout.name_field,
              std::string(strings::kPlayerName), state.name, false, now);
    DrawField(renderer, text, caches.password, layout.password_field,
              std::string(strings::kPassword), state.password, true, now);
  } else {
    text->DrawWrapped(std::string(strings::kEditorDescription), panel_x + 40.0F,
                      panel_y + 160.0F, kText, field_width);
  }

  SetDrawColor(renderer, state.busy ? kButtonDisabled : kButton);
  SDL_RenderFillRect(renderer, &layout.action_button);
  SetDrawColor(renderer, kBorder);
  SDL_RenderRect(renderer, &layout.action_button);
  std::string action = std::string(strings::kConnect);
  if (state.tab == MenuTab::kHost) {
    action = std::string(strings::kStartHost);
  } else if (state.tab == MenuTab::kEditor) {
    action = std::string(strings::kOpenEditor);
  }
  text->DrawCentered(state.busy ? std::string(strings::kConnecting) : action,
                     layout.action_button, kButtonText);

  auto status_y = layout.action_button.y + layout.action_button.h + 12.0F;
  if (state.tab == MenuTab::kHost) {
    // Адрес и подпись в одной строке: две строки адресов выталкивали статус
    // и нижнюю подсказку за панель.
    const std::string_view address_label = strings::kHostAddress;
    const float label_width = text->Measure(address_label).width;
    text->Draw(address_label, panel_x + 40.0F, status_y, kHint, field_width);
    std::string addresses;
    for (std::size_t i = 0; i < local_addresses.size() && i < 2; ++i) {
      if (!addresses.empty()) {
        addresses += ", ";
      }
      addresses += local_addresses[i] + ":" +
                   std::string(MenuFieldText(state, MenuField::kPort));
    }
    const float value_x = panel_x + 40.0F + label_width + 8.0F;
    const float value_width = std::max(0.0F, field_width - label_width - 8.0F);
    text->Draw(addresses.empty() ? std::string(strings::kNoAddress) : addresses,
               value_x, status_y, kText, value_width);
    status_y += text->LineHeight() + 2.0F;
    status_y =
        text->DrawWrapped(std::string(strings::kFirewallHint), panel_x + 40.0F,
                          status_y, kHint, field_width) +
        8.0F;
  }

  const std::string status =
      state.busy ? std::string(strings::kConnecting) : state.status;
  const bool is_error = !state.busy && !state.status.empty();
  const float status_bottom =
      text->DrawWrapped(status, panel_x + 40.0F, status_y,
                        is_error ? kError : kHint, field_width);

  const float tab_hint_y = status_bottom + 10.0F;
  text->Draw(std::string(strings::kTabHint), panel_x + 40.0F, tab_hint_y, kHint,
             field_width);

  // Кольцо фокуса: видно, какой виджет заберёт Enter, Space и стрелки. Клик
  // и Tab ставят его на вкладки, поля и кнопку действия.
  const std::span<const MenuFocusItem> chain = MenuFocusChain(state.tab);
  if (FocusIndexValid(focus, static_cast<int>(chain.size()))) {
    const MenuFocusItem& item = chain[static_cast<std::size_t>(focus)];
    SDL_FRect target{};
    if (item.action) {
      target = layout.action_button;
    } else if (item.field != MenuField::kNone) {
      target = MenuFieldRect(layout, item.field);
    } else {
      switch (item.tab) {
        case MenuTab::kHost:
          target = layout.host_tab;
          break;
        case MenuTab::kJoin:
          target = layout.join_tab;
          break;
        case MenuTab::kEditor:
          target = layout.editor_tab;
          break;
      }
    }
    const SDL_FRect ring{.x = target.x - 2.0F,
                         .y = target.y - 2.0F,
                         .w = target.w + 4.0F,
                         .h = target.h + 4.0F};
    StrokeRoundedRect(renderer, ring, kButtonRadius, 2.0F, kActive);
  }

  DrawMismatch(renderer, text, layout, mismatch);
}

}  // namespace dnd
