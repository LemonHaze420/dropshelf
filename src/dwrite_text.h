#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool DWriteText_Begin(HDC hdc, const RECT *bind_rc);
void DWriteText_End(void);
bool DWriteText_DrawText(const wchar_t *text, int text_len, const RECT *r, COLORREF color, int font_size);
bool DWriteText_MeasureText(const wchar_t *text, int text_len, int font_size, float *out_w, float *out_h);

#ifdef __cplusplus
}
#endif
