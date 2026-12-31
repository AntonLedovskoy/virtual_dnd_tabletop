#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace dnd {

// Возвращает смещение начала последнего UTF-8 символа. Используется для
// backspace и обрезки, чтобы многобайтовые символы кириллицы не ломались.
[[nodiscard]] auto PreviousCodePointStart(std::string_view text) -> std::size_t;

// Смещение сразу за символом, который начинается в position. На конце строки
// и за ним возвращает размер: каретка не уезжает за текст.
[[nodiscard]] auto NextCodePointStart(std::string_view text,
                                      std::size_t position) -> std::size_t;

// true, если position — начало символа (0, размер строки или не
// continuation-байт). Внутри многобайтового символа false: каретку туда
// ставить нельзя, иначе backspace порвёт кириллицу.
[[nodiscard]] auto IsCodePointBoundary(std::string_view text,
                                       std::size_t position) -> bool;

// Число символов (не байт): по нему считается маска пароля.
[[nodiscard]] auto CountCodePoints(std::string_view text) -> std::size_t;

// Длина самого длинного префикса не длиннее max_bytes, в котором не разрезан
// ни один символ. Так вставка в поле не оставляет битый хвост.
[[nodiscard]] auto Utf8PrefixLength(std::string_view text,
                                    std::size_t max_bytes) -> std::size_t;

// Байт принадлежит слову: цифры, латиница, подчёркивание и любые байты
// не-ASCII (кириллица). Так Ctrl+←/→ останавливается на границе слова и не
// разрывает многобайтовые символы.
[[nodiscard]] auto IsWordByte(unsigned char byte) -> bool;

// Начало предыдущего слова: пропускает разделители назад, затем само слово.
[[nodiscard]] auto PrevWordStart(std::string_view text, std::size_t from)
    -> std::size_t;

// Конец следующего слова: пропускает разделители вперёд, затем слово.
[[nodiscard]] auto NextWordEnd(std::string_view text, std::size_t from)
    -> std::size_t;

// Обрезает по границе символа, никогда внутри UTF-8 последовательности.
auto TruncateUtf8(std::string& text, std::size_t max_bytes) -> void;

// Дописывает текст и обрезает его до max_bytes по границе символа. Так
// набираются поля интерфейса: лимит в байтах не должен резать кириллицу.
auto AppendUtf8(std::string& text, std::string_view suffix,
                std::size_t max_bytes) -> void;

// Удаляет последний UTF-8 символ; пустую строку не трогает.
auto EraseLastCodePoint(std::string& text) -> void;

}  // namespace dnd
