#pragma once

#include "app.h"

void Items_Init(AppState *s);
void Items_Free(AppState *s);

void Items_AddFile(AppState *s, const wchar_t *path);
void Items_AddText(AppState *s, const wchar_t *text);

void Items_Remove(AppState *s, int index);

void Items_ClearSelection(AppState *s);
void Items_SelectSingle(AppState *s, int index);
void Items_ToggleSelected(AppState *s, int index);
void Items_SelectRange(AppState *s, int a, int b);
void Items_SelectAll(AppState *s);
int Items_CountSelected(const AppState *s);

int Items_RemoveSelected(AppState *s);

const wchar_t *Path_Basename(const wchar_t *path);
void Text_MakePreview(const wchar_t *in, wchar_t *out, size_t out_cap, int max_chars);
