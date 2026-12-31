#pragma once

#include <string_view>

#include "core/sheet.h"

namespace dnd {

// Ввод текста в текущее поле листа: правила зависят от поля (кость хитов,
// префикс урона, число в границах, текстовые поля с лимитом). Заблокированные
// поля (характеристики в режиме по характеристикам) ввод не меняют.
auto ApplySheetTextInput(SheetText& text, SheetField field,
                         std::string_view input) -> void;

// Стирает последний символ текстового поля; заблокированное поле не трогает.
auto BackspaceSheetText(SheetText& text, SheetField field) -> void;

// Ctrl+Backspace в поле листа: стирает последнее слово (разделители вместе с
// ним); заблокированное поле не трогает.
auto DeleteWordSheetText(SheetText& text, SheetField field) -> void;

// Переключает «да»/«нет» у поля-переключателя (Авто HP, режим
// характеристик); false — поле не переключатель.
auto ToggleSheetFlag(SheetText& text, SheetField field) -> bool;

}  // namespace dnd
