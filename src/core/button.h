#pragma once

#include <cstdint>

namespace dnd {

// Вид кнопки для отрисовки (render/button.h). Машина состояний живёт в ядре
// без SDL: отрисовка получает только этот вид, а переходы приходят из событий
// мыши (наведение, нажатие, отпускание, уход курсора) и из состояния виджета
// (включена ли кнопка). Фокус цепочки Tab в вид не входит: кольцо рисуется
// отдельно и при наведении не исчезает.
enum class ButtonVisual : std::uint8_t {
  kIdle,            // курсор не над кнопкой
  kHover,           // курсор над кнопкой, нажатия нет
  kPressed,         // нажатие началось внутри, курсор над кнопкой
  kPressedOutside,  // нажатие началось внутри, курсор ушёл: жест отменяется
  kDisabled,        // серая кнопка, захват не берётся
};

// Машина кнопки: наведение, захват, отмена и включённость. Без SDL и без
// отрисовки — только переходы, поэтому их проверяют core_tests. Один экземпляр
// на виджет: App держит массив кнопок меню и гоняет его через hit test.
class ButtonState {
 public:
  // Курсор вошёл/вышел (MOUSE_MOTION): увод курсора из нажатой кнопки
  // даёт kPressedOutside, возврат — снова kPressed.
  auto Hover(bool inside) -> void;
  // ЛКМ нажата: inside — внутри кнопки. true — жест захвачен, кнопка
  // «продавлена»; у выключенной кнопки захват не берётся.
  auto Press(bool inside) -> bool;
  // ЛКМ отпущена: inside — внутри кнопки. true — клик: нажатие началось
  // внутри и отпускание тоже внутри. Отпускание снаружи — отмена без клика.
  auto Release(bool inside) -> bool;
  // Фокус цепочки Tab: отдельный признак для кольца. Вид заливки от фокуса не
  // зависит, поэтому hover не гасит кольцо. Активацию (`Enter`/`Space`)
  // обрабатывает App на стороне цепочки фокуса.
  auto Focus(bool focused) -> void;
  // false — серая кнопка без захвата: отпускание не кликает. Выключение во
  // время нажатия снимает захват.
  auto SetEnabled(bool enabled) -> void;
  // Потеря фокуса окна или Esc: нажатие отменяется, клик не случается.
  auto CancelPress() -> void;
  // Текущий вид для отрисовки (заливка и рамка).
  [[nodiscard]] auto Visual() const -> ButtonVisual;
  [[nodiscard]] auto Focused() const -> bool;
  [[nodiscard]] auto Pressed() const -> bool;

 private:
  bool enabled_ = true;
  bool hovered_ = false;
  bool pressed_ = false;
  bool outside_ = false;
  bool focused_ = false;
};

}  // namespace dnd
