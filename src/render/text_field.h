#pragma once

#include <SDL3/SDL.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/text_field.h"

namespace dnd {

class TextRenderer;

// Отступ текста внутри поля и толщина каретки: по ним считают и отрисовку, и
// попадание мышью, поэтому числа живут в одном месте.
inline constexpr float kTextFieldPaddingX = 10.0F;

inline constexpr float kTextFieldCaretWidth = 1.5F;

// Внутренний прямоугольник поля: текст обрезается по нему, каретка не выходит
// за его края.
[[nodiscard]] auto TextFieldTextRect(const SDL_FRect& rect) -> SDL_FRect;

// x каждой границы символа в координатах текста (0..N) и байтовое смещение той
// же границы. Пароль маскируется звёздочками: одна граница на символ, ширина
// у всех одинаковая.
struct TextFieldMetrics {
  std::vector<float> boundary_x;
  std::vector<std::size_t> boundary_byte;
};

[[nodiscard]] auto MeasureTextField(TextRenderer& text, std::string_view value,
                                    bool password) -> TextFieldMetrics;

// Индекс границы под x в координатах текста: ближайшая граница, поэтому клик в
// середину буквы ставит каретку туда, куда ждёт игрок.
[[nodiscard]] auto BoundaryIndexAtX(const TextFieldMetrics& metrics, float x)
    -> std::size_t;

// Индекс границы для каретки на байтовом смещении; смещение всегда на границе.
[[nodiscard]] auto BoundaryIndexOfByte(const TextFieldMetrics& metrics,
                                       std::size_t byte) -> std::size_t;

// Метрики поля пересчитываются только при смене текста: на кадр приходится
// один Measure на символ, а поле перерисовывается каждый кадр ради каретки.
class TextFieldCache {
 public:
  [[nodiscard]] auto Get(TextRenderer& text, std::string_view value,
                         bool password) -> const TextFieldMetrics&;
  auto Invalidate() -> void;

 private:
  std::string text_;
  bool password_ = false;
  bool valid_ = false;
  TextFieldMetrics metrics_;
};

struct TextFieldStyle {
  SDL_Color background{};
  SDL_Color border{};
  SDL_Color border_hovered{};
  SDL_Color border_focused{};
  SDL_Color text{};
  SDL_Color placeholder{};
  SDL_Color selection{};
  SDL_Color caret{};
};

// Палитра полей: та же семья, что у панелей и кнопок меню.
[[nodiscard]] auto DefaultTextFieldStyle() -> TextFieldStyle;

// Что нарисовать в поле. Текст и каретка — в байтах UTF-8, как в TextEdit.
struct TextFieldView {
  std::string_view text;
  std::size_t caret = 0;
  std::size_t anchor = 0;
  float scroll_x = 0.0F;
  bool focused = false;
  // Курсор над полем: рамка светлее покоя и подпись тем же цветом.
  bool hovered = false;
  bool caret_visible = true;
  bool password = false;
  std::string_view placeholder;
  std::string_view label;
  // Состав IME (preedit): рисуется на месте каретки с подчёркиванием; текст и
  // выделение остаются прежними, в текст поля композиция не входит.
  std::string_view composition;
  // Расстояние от рамки до подписи над полем: у листа сетка плотнее, там 20.
  float label_offset = 24.0F;
};

// Скруглённое поле: фон и рамка (в фокусе рамка толще и ярче, под курсором
// светлее покоя), подпись сверху,
// текст с обрезкой по внутреннему прямоугольнику, плашка выделения и каретка
// с миганием. Выделение и каретка рисуются только в фокусе.
auto DrawTextField(SDL_Renderer* renderer, TextRenderer* text,
                   TextFieldCache& cache, const SDL_FRect& rect,
                   const TextFieldView& view, const TextFieldStyle& style)
    -> void;

// Настройки общего виджета поля ввода: одинаковые для всех окон и панелей.
struct TextFieldWidgetOptions {
  // Курсор над полем: рамка и подпись светлее покоя, фокус ярче наведения.
  bool hovered = false;
  bool password = false;
  // Подпись над полем; пустая — без подписи.
  std::string_view label;
  float label_offset = 24.0F;
  // Текст-заглушка пустого поля.
  std::string_view placeholder;
};

// Единый виджет поля ввода для всех окон и панелей: собирает TextFieldView
// (фокус, hover, прокрутка каретки, мигание, IME) и рисует DrawTextField.
// field — состояние редактируемого поля; nullptr рисует поле только для
// показа value (просмотр, неактивное поле листа). cache используется для
// метрик, когда поле сфокусировано.
auto DrawFieldWidget(SDL_Renderer* renderer, TextRenderer* text,
                     TextFieldCache& cache, const SDL_FRect& rect,
                     TextFieldState* field, std::string_view value, double now,
                     const TextFieldWidgetOptions& options = {}) -> void;

// Байтовое смещение каретки под точкой внутри поля: клик ставит каретку, не
// выходя за текст.
[[nodiscard]] auto CaretByteAt(TextFieldCache& cache, TextRenderer& text,
                               const SDL_FRect& rect, const TextFieldView& view,
                               float px) -> std::size_t;

}  // namespace dnd
