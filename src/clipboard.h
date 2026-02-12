#pragma once

#include "app.h"

bool Clipboard_HandlePaste(HWND hwnd, AppState *s);
bool Clipboard_SetUnicodeText(HWND hwnd, const wchar_t *text);

bool Clipboard_CopySelection(HWND hwnd, const AppState *s, int fallback_index);
