#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

#include "core/button.h"
#include "core/menu_model.h"
#include "core/party_dialog.h"
#include "render/text_field.h"

namespace dnd {

class TextRenderer;

// Кликабельный виджет меню (фаза 3): hit test и отрисовка берут одну геометрию
// из ComputeMenuLayout. Поля ввода в перечисление не входят — у них свой цикл
// попадания (MenuFieldRect), а hover у них — I-beam курсор.
enum class MenuWidget : std::uint8_t {
  kNone,
  kHostTab,
  kJoinTab,
  kEditorTab,
  kActionButton,
  kCampaignLine,
  kPartyLine,
  kUpdateAction,
  kUpdateDismiss,
  kMismatchAction,
  kMismatchClose,
  kCount,
};

inline constexpr std::size_t kMenuWidgetCount =
    static_cast<std::size_t>(MenuWidget::kCount);

struct MenuLayout {
  SDL_FRect host_tab;
  SDL_FRect join_tab;
  SDL_FRect editor_tab;
  SDL_FRect address_field;
  SDL_FRect port_field;
  SDL_FRect name_field;
  SDL_FRect password_field;
  SDL_FRect action_button;
  // Строка выбора кампании на вкладке хоста.
  SDL_FRect campaign_line;
  // Строка партии: продолжение, новая партия или чужая версия кампании.
  SDL_FRect party_line;
  // Баннер обновления в шапке панели: вся полоса и две кнопки.
  SDL_FRect update_banner;
  SDL_FRect update_action;
  SDL_FRect update_dismiss;
  // Модальный диалог несовпадения версий поверх меню.
  SDL_FRect mismatch_panel;
  SDL_FRect mismatch_action;
  SDL_FRect mismatch_close;
  // Модальный диалог партии от другой версии кампании: панель и две кнопки.
  SDL_FRect party_dialog_panel;
  SDL_FRect party_accept_button;
  SDL_FRect party_new_button;
};

// Какой виджет меню под точкой (пиксельные координаты события, та же
// геометрия, что у DrawMenu). Видимость баннера обновления, диалога версий и
// диалога партии проверяет вызывающий (они модальные): прямоугольники в
// раскладке есть всегда, но попадание в них живо только когда виджет на
// экране.
[[nodiscard]] auto MenuHitTest(const MenuLayout& layout, float x, float y,
                               MenuTab tab) -> MenuWidget;

// Кнопка диалога партии под точкой; kNone — мимо обеих кнопок. Геометрия та
// же, что у DrawMenu.
[[nodiscard]] auto MenuPartyDialogHitTest(const MenuLayout& layout, float x,
                                          float y) -> PartyDialogButton;

// Баннер обновления над вкладками. Пока он виден, подзаголовок меню уступает
// место версии и кнопкам: места в шапке ровно на одну строку.
struct MenuUpdate {
  bool visible = false;
  std::string message;
  std::string action;
  std::string dismiss;
  bool action_enabled = true;
};

// Диалог несовпадения версий: появляется, когда хост отверг подключение по
// протоколу, и закрывает меню, пока игрок не обновится или не закроет его.
struct MenuMismatch {
  bool visible = false;
  std::string title;
  // «У вас: …», «У хоста: …», «Последняя: …».
  std::string mine;
  std::string host;
  std::string latest;
  std::string advice;
  // Пусто — обновление не поможет (обновиться должен хост).
  std::string action;
  // true — кнопка открывает страницу релизов, а не запускает обновление.
  bool opens_releases = false;
  std::string close;
};

auto ComputeMenuLayout(int window_width, int window_height, MenuTab tab)
    -> MenuLayout;

// Кэши метрик полей меню: TTF пересчитывается только при смене текста, а не
// каждый кадр ради мигающей каретки. Живут в App между кадрами.
struct MenuFieldCaches {
  TextFieldCache address;
  TextFieldCache port;
  TextFieldCache name;
  TextFieldCache password;
};

// Прямоугольник поля меню: попадание мышью, окно IME, рамка фокуса и
// отрисовка берут одну геометрию из ComputeMenuLayout.
auto MenuFieldRect(const MenuLayout& layout, MenuField field) -> SDL_FRect;

// now — время для мигания каретки. Прокрутка полей правится здесь же: каретка
// не должна уезжать за край, а метрики известны только отрисовке.
// buttons — фаза 3: вид, наведение и фокус кнопок и строк кампании/партии
// берутся из одного массива состояний, который гоняет App по событиям мыши и
// по смене фокуса. У полей фокус живёт в самом поле (`TextFieldState::focused`)
// и виден по его двухпиксельной рамке, поэтому индекс фокуса сюда не
// передаётся. hovered_field — поле под курсором: рамка и подпись светлее
// покоя, фокус при этом остаётся ярче. party_dialog — открытый диалог партии
// (nullptr — закрыт): его кнопки рисуются по своим машинам диалога.
auto DrawMenu(SDL_Renderer* renderer, TextRenderer* text, MenuState& state,
              MenuFieldCaches& caches, MenuField hovered_field, double now,
              const std::vector<std::string>& local_addresses,
              const MenuUpdate& update, const MenuMismatch& mismatch,
              const PartyDialogState* party_dialog,
              const std::array<ButtonState, kMenuWidgetCount>& buttons) -> void;

// Виджет, который сейчас держит фокус цепочки (вкладка или кнопка действия).
// Поля фокуса-виджета не имеют: у них своя рамка. kNone — фокуса нет или он на
// поле.
[[nodiscard]] auto MenuWidgetOfFocus(int focus, MenuTab tab) -> MenuWidget;

}  // namespace dnd
