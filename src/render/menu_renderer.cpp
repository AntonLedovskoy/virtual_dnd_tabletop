#include "render/menu_renderer.h"

#include <algorithm>
#include <span>
#include <string>

#include "app/strings.h"
#include "core/button.h"
#include "core/focus_order.h"
#include "render/button.h"
#include "render/shape_renderer.h"
#include "render/text_renderer.h"
#include "render/ui_renderer.h"

namespace dnd {
namespace {

[[nodiscard]] auto PointInRect(const SDL_FRect& rect, float x, float y)
    -> bool {
  return x >= rect.x && x < rect.x + rect.w && y >= rect.y &&
         y < rect.y + rect.h;
}

}  // namespace

// Какой виджет меню под точкой (пиксельные координаты события, та же
// геометрия, что у DrawMenu). Видимость баннера обновления и диалога версий
// проверяет вызывающий (они модальные): прямоугольники в раскладке есть
// всегда, но попадание в них живо только когда виджет на экране.
[[nodiscard]] auto MenuHitTest(const MenuLayout& layout, float x, float y,
                               MenuTab tab) -> MenuWidget {
  if (PointInRect(layout.update_action, x, y)) {
    return MenuWidget::kUpdateAction;
  }
  if (PointInRect(layout.update_dismiss, x, y)) {
    return MenuWidget::kUpdateDismiss;
  }
  if (PointInRect(layout.host_tab, x, y)) {
    return MenuWidget::kHostTab;
  }
  if (PointInRect(layout.join_tab, x, y)) {
    return MenuWidget::kJoinTab;
  }
  if (PointInRect(layout.editor_tab, x, y)) {
    return MenuWidget::kEditorTab;
  }
  if (PointInRect(layout.action_button, x, y)) {
    return MenuWidget::kActionButton;
  }
  if (tab == MenuTab::kHost) {
    if (PointInRect(layout.campaign_line, x, y)) {
      return MenuWidget::kCampaignLine;
    }
    if (PointInRect(layout.party_line, x, y)) {
      return MenuWidget::kPartyLine;
    }
  }
  if (PointInRect(layout.mismatch_action, x, y)) {
    return MenuWidget::kMismatchAction;
  }
  if (PointInRect(layout.mismatch_close, x, y)) {
    return MenuWidget::kMismatchClose;
  }
  return MenuWidget::kNone;
}

auto MenuPartyDialogHitTest(const MenuLayout& layout, float x, float y)
    -> PartyDialogButton {
  if (PointInRect(layout.party_accept_button, x, y)) {
    return PartyDialogButton::kAccept;
  }
  if (PointInRect(layout.party_new_button, x, y)) {
    return PartyDialogButton::kNewParty;
  }
  return PartyDialogButton::kNone;
}

auto MenuWidgetOfFocus(int focus, MenuTab tab) -> MenuWidget {
  const std::span<const MenuFocusItem> chain = MenuFocusChain(tab);
  if (!FocusIndexValid(focus, static_cast<int>(chain.size()))) {
    return MenuWidget::kNone;
  }
  const MenuFocusItem& item = chain[static_cast<std::size_t>(focus)];
  if (item.field != MenuField::kNone) {
    return MenuWidget::kNone;
  }
  if (item.action) {
    return MenuWidget::kActionButton;
  }
  switch (item.tab) {
    case MenuTab::kHost:
      return MenuWidget::kHostTab;
    case MenuTab::kJoin:
      return MenuWidget::kJoinTab;
    case MenuTab::kEditor:
      return MenuWidget::kEditorTab;
  }
  return MenuWidget::kNone;
}

namespace {

[[nodiscard]] auto ButtonVisualOf(
    const std::array<ButtonState, kMenuWidgetCount>& buttons, MenuWidget widget)
    -> ButtonVisual {
  return buttons[static_cast<std::size_t>(widget)].Visual();
}

[[nodiscard]] auto ButtonFocused(
    const std::array<ButtonState, kMenuWidgetCount>& buttons, MenuWidget widget)
    -> bool {
  return buttons[static_cast<std::size_t>(widget)].Focused();
}

// Подпись кнопки действия: вкладка выбирает команду, во время подключения
// кнопка серая и говорит «Подключение…».
[[nodiscard]] auto ActionLabel(const MenuState& state) -> std::string {
  if (state.busy) {
    return std::string(strings::kConnecting);
  }
  switch (state.tab) {
    case MenuTab::kHost:
      return std::string(strings::kStartHost);
    case MenuTab::kEditor:
      return std::string(strings::kOpenEditor);
    case MenuTab::kJoin:
      break;
  }
  return std::string(strings::kConnect);
}

// Строка кампании/партии — тоже кнопка: плашка видна только в hover/pressed,
// цвета берутся из общей палитры кнопок.
auto DrawRowHighlight(SDL_Renderer* renderer, const SDL_FRect& rect,
                      ButtonVisual visual) -> void {
  if (visual != ButtonVisual::kHover && visual != ButtonVisual::kPressed) {
    return;
  }
  const ButtonBox box = ButtonBoxFor(visual, false);
  DrawPanelBox(renderer, rect, box.fill, box.border, kChipRadius);
}

// Плашка строки по высоте её текста: подсказка, которую строка печатает ниже
// себя, в плашку не попадает. Прямоугольник попадания при этом остаётся
// прежним (вся строка целиком).
[[nodiscard]] auto RowHighlightRect(const SDL_FRect& row, float text_height)
    -> SDL_FRect {
  return SDL_FRect{
      .x = row.x - 4.0F,
      .y = row.y - 2.0F,
      .w = row.w + 8.0F,
      .h = text_height + 4.0F,
  };
}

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
// Диалог партии от другой версии кампании: та же ширина, две кнопки в ряд.
constexpr float kPartyDialogWidth = 560.0F;
constexpr float kPartyDialogHeight = 220.0F;
constexpr float kPartyDialogButtonHeight = 40.0F;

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

// Поле меню рисуется общим виджетом поля ввода: рамка по фокусу, наведение,
// каретка с миганием, выделение, маска пароля по code point.
auto DrawField(SDL_Renderer* renderer, TextRenderer* text,
               TextFieldCache& cache, const SDL_FRect& rect,
               std::string_view label, TextFieldState& field, bool password,
               bool hovered, double now) -> void {
  DrawFieldWidget(
      renderer, text, cache, rect, &field, {}, now,
      TextFieldWidgetOptions{
          .hovered = hovered, .password = password, .label = label});
}

// Модальный диалог поверх меню: версии сторон, вердикт и кнопки. Рисуется
// последним, чтобы шапка и поля меню под ним не перекрывали текст.
auto DrawMismatch(SDL_Renderer* renderer, TextRenderer* text,
                  const MenuLayout& layout, const MenuMismatch& mismatch,
                  const std::array<ButtonState, kMenuWidgetCount>& buttons)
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

  DrawButton(renderer, text, layout.mismatch_close, mismatch.close,
             ButtonVisualOf(buttons, MenuWidget::kMismatchClose), false, false);
  if (!mismatch.action.empty()) {
    DrawButton(renderer, text, layout.mismatch_action, mismatch.action,
               ButtonVisualOf(buttons, MenuWidget::kMismatchAction), false,
               false);
  }
}

// Модальный диалог выбора партии: заголовок, пояснение и две кнопки. Кнопки
// рисуются по машинам самого диалога, как у диалога выхода.
auto DrawPartyDialog(SDL_Renderer* renderer, TextRenderer* text,
                     const MenuLayout& layout, const PartyDialogState& dialog)
    -> void {
  if (text == nullptr) {
    return;
  }
  DrawPanelBox(renderer, layout.party_dialog_panel, kBackground, kActive);
  const float left = layout.party_dialog_panel.x + 20.0F;
  const float width = layout.party_dialog_panel.w - 40.0F;
  float y = layout.party_dialog_panel.y + 18.0F;
  text->Draw(strings::kPartyDialogTitle, left, y, kText, width);
  y += 32.0F;
  text->DrawWrapped(strings::kPartyDialogBody, left, y, kHint, width);
  text->Draw(std::string(strings::kPartyDialogHint), left,
             layout.party_accept_button.y - 28.0F, kHint, width);
  const auto draw_button = [&](const SDL_FRect& rect, std::string_view label,
                               PartyDialogButton which) -> void {
    const ButtonState& button = dialog.Button(which);
    DrawButton(renderer, text, rect, label, button.Visual(), false,
               button.Focused());
  };
  draw_button(layout.party_accept_button, strings::kPartyDialogAccept,
              PartyDialogButton::kAccept);
  draw_button(layout.party_new_button, strings::kPartyDialogNew,
              PartyDialogButton::kNewParty);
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
  // Диалог партии тоже по центру окна: он модальный и не зависит от вкладки.
  const float party_x =
      (static_cast<float>(window_width) - kPartyDialogWidth) / 2.0F;
  const float party_y =
      (static_cast<float>(window_height) - kPartyDialogHeight) / 2.0F;
  layout.party_dialog_panel =
      SDL_FRect{party_x, party_y, kPartyDialogWidth, kPartyDialogHeight};
  constexpr float party_button_gap = 12.0F;
  const float party_button_width =
      (kPartyDialogWidth - 40.0F - party_button_gap) / 2.0F;
  const float party_button_y =
      party_y + kPartyDialogHeight - 20.0F - kPartyDialogButtonHeight;
  layout.party_accept_button =
      SDL_FRect{party_x + 20.0F, party_button_y, party_button_width,
                kPartyDialogButtonHeight};
  layout.party_new_button =
      SDL_FRect{party_x + 20.0F + party_button_width + party_button_gap,
                party_button_y, party_button_width, kPartyDialogButtonHeight};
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
              MenuFieldCaches& caches, MenuField hovered_field, double now,
              const std::vector<std::string>& local_addresses,
              const MenuUpdate& update, const MenuMismatch& mismatch,
              const PartyDialogState* party_dialog,
              const std::array<ButtonState, kMenuWidgetCount>& buttons)
    -> void {
  int window_width = 0;
  int window_height = 0;
  if (text == nullptr || !RenderSize(renderer, window_width, window_height)) {
    return;
  }
  SDL_SetRenderDrawColor(renderer, kBackground.r, kBackground.g, kBackground.b,
                         kBackground.a);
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
    DrawButton(renderer, text, layout.update_action, update.action,
               ButtonVisualOf(buttons, MenuWidget::kUpdateAction), false,
               false);
    DrawButton(renderer, text, layout.update_dismiss, update.dismiss,
               ButtonVisualOf(buttons, MenuWidget::kUpdateDismiss), false,
               false);
  }

  DrawButton(renderer, text, layout.host_tab, std::string(strings::kHostTab),
             ButtonVisualOf(buttons, MenuWidget::kHostTab),
             state.tab == MenuTab::kHost,
             ButtonFocused(buttons, MenuWidget::kHostTab));
  DrawButton(renderer, text, layout.join_tab, std::string(strings::kJoinTab),
             ButtonVisualOf(buttons, MenuWidget::kJoinTab),
             state.tab == MenuTab::kJoin,
             ButtonFocused(buttons, MenuWidget::kJoinTab));
  DrawButton(renderer, text, layout.editor_tab,
             std::string(strings::kEditorTab),
             ButtonVisualOf(buttons, MenuWidget::kEditorTab),
             state.tab == MenuTab::kEditor,
             ButtonFocused(buttons, MenuWidget::kEditorTab));

  if (state.tab == MenuTab::kHost) {
    DrawField(renderer, text, caches.port, layout.port_field,
              std::string(strings::kPort), state.port, false,
              hovered_field == MenuField::kPort, now);
    DrawField(renderer, text, caches.password, layout.password_field,
              std::string(strings::kPasswordOptional), state.password, true,
              hovered_field == MenuField::kPassword, now);
    // Что именно начнётся по кнопке: файл кампании, активная сцена и размер.
    const std::string campaign =
        state.campaign_file.empty() ? "—" : state.campaign_file;
    const std::string campaign_text =
        std::string(strings::kCampaignFile) + campaign + " (" +
        std::to_string(state.campaign_count == 0 ? 0
                                                 : state.campaign_index + 1) +
        "/" + std::to_string(state.campaign_count) + ")";
    DrawRowHighlight(
        renderer,
        RowHighlightRect(layout.campaign_line,
                         text->Measure(campaign_text, field_width).height),
        ButtonVisualOf(buttons, MenuWidget::kCampaignLine));
    text->Draw(campaign_text, layout.campaign_line.x, layout.campaign_line.y,
               kText, field_width);
    const std::string scene = state.scene_name.empty() ? "—" : state.scene_name;
    text->Draw(std::string(strings::kCampaignScene) + scene + " | " +
                   std::string(strings::kCampaignSceneCount) +
                   std::to_string(state.scene_count),
               panel_x + 40.0F, layout.campaign_line.y + 22.0F, kText,
               field_width);
    text->Draw(std::string(strings::kCampaignHint), panel_x + 40.0F,
               layout.campaign_line.y + 46.0F, kHint, field_width);
    const bool mismatch = state.party_state == PartyState::kMismatch;
    // Плашка строки партии — только по самому тексту: подсказка под ней
    // (N/R) клика не обещает и в плашку не входит.
    const std::string party_text = PartyText(state);
    const float party_text_height =
        text->Measure(party_text, field_width).height;
    DrawRowHighlight(renderer,
                     RowHighlightRect(layout.party_line, party_text_height),
                     ButtonVisualOf(buttons, MenuWidget::kPartyLine));
    text->Draw(party_text, layout.party_line.x, layout.party_line.y,
               mismatch ? kError : kText, field_width);
    const std::string_view hint =
        mismatch ? strings::kPartyMismatchHint : strings::kPartyHint;
    text->Draw(hint, layout.party_line.x,
               layout.party_line.y + party_text_height + 6.0F, kHint,
               field_width);
  } else if (state.tab == MenuTab::kJoin) {
    DrawField(renderer, text, caches.address, layout.address_field,
              std::string(strings::kAddress), state.address, false,
              hovered_field == MenuField::kAddress, now);
    DrawField(renderer, text, caches.port, layout.port_field,
              std::string(strings::kPort), state.port, false,
              hovered_field == MenuField::kPort, now);
    DrawField(renderer, text, caches.name, layout.name_field,
              std::string(strings::kPlayerName), state.name, false,
              hovered_field == MenuField::kName, now);
    DrawField(renderer, text, caches.password, layout.password_field,
              std::string(strings::kPassword), state.password, true,
              hovered_field == MenuField::kPassword, now);
  } else {
    text->DrawWrapped(std::string(strings::kEditorDescription), panel_x + 40.0F,
                      panel_y + 160.0F, kText, field_width);
  }

  DrawButton(renderer, text, layout.action_button, ActionLabel(state),
             ButtonVisualOf(buttons, MenuWidget::kActionButton), false,
             ButtonFocused(buttons, MenuWidget::kActionButton));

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

  if (party_dialog != nullptr) {
    DrawPartyDialog(renderer, text, layout, *party_dialog);
  }
  DrawMismatch(renderer, text, layout, mismatch, buttons);
}

}  // namespace dnd
