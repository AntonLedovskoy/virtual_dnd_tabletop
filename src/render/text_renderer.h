#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dnd {

struct TextMetrics {
  float width = 0.0F;
  float height = 0.0F;
};

// Владеет TTF-движком текста и пулом переиспользуемых TTF_Text. Вызывайте
// BeginFrame() раз в кадр перед отрисовкой текста.
class TextRenderer {
 public:
  TextRenderer(SDL_Renderer* renderer, TTF_Font* font);
  ~TextRenderer();

  TextRenderer(const TextRenderer&) = delete;
  auto operator=(const TextRenderer&) -> TextRenderer& = delete;

  [[nodiscard]] auto Valid() const -> bool;
  [[nodiscard]] auto LineHeight() const -> float;

  auto BeginFrame() -> void;

  // Курсор мыши в координатах отрисовки и время интерфейса: по ним строка,
  // не влезающая в max_width, бежит влево-вправо, пока под курсором.
  auto SetMouse(float x, float y, double now) -> void;

  // Однострочный текст. max_width > 0 обрезает текст по ширине (без
  // многоточия); пока курсор над обрезанной строкой, она бежит влево-вправо.
  // Передайте 0, чтобы не ограничивать ширину.
  auto Draw(std::string_view text, float x, float y, SDL_Color color,
            float max_width = 0.0F) -> void;

  // Текст с переносом по словам. Возвращает y под нарисованным блоком.
  auto DrawWrapped(std::string_view text, float x, float y, SDL_Color color,
                   float max_width) -> float;

  auto DrawCentered(std::string_view text, const SDL_FRect& bounds,
                    SDL_Color color) -> void;

  [[nodiscard]] auto Measure(std::string_view text, float wrap_width = 0.0F)
      -> TextMetrics;

 private:
  struct Slot {
    TTF_Text* text = nullptr;
    std::string content;
    int wrap_width = -1;
    SDL_Color color{};
    bool color_set = false;
  };

  // Строка прошлого и текущего кадра для бегущей строки: вызовы Draw в
  // кадре идут в одном порядке, поэтому запись сопоставляется по номеру.
  struct MarqueeEntry {
    std::string text;
    float x = 0.0F;
    float y = 0.0F;
    float max_width = 0.0F;
    bool overflow = false;
    bool hovered = false;
    double start = 0.0;
  };

  auto Acquire() -> Slot&;
  static auto Update(Slot& slot, std::string_view text, int wrap_width,
                     SDL_Color color) -> void;
  static auto MeasureText(TTF_Text* text) -> TextMetrics;

  SDL_Renderer* renderer_ = nullptr;
  TTF_Font* font_ = nullptr;
  TTF_TextEngine* engine_ = nullptr;
  std::vector<Slot> slots_;
  std::size_t next_slot_ = 0;
  TTF_Text* measure_text_ = nullptr;
  std::vector<MarqueeEntry> marquee_previous_;
  std::vector<MarqueeEntry> marquee_current_;
  std::size_t draw_call_ = 0;
  float mouse_x_ = 0.0F;
  float mouse_y_ = 0.0F;
  double now_ = 0.0;
  bool mouse_set_ = false;
};

}  // namespace dnd
