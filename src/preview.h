#pragma once

#include "app.h"

#define WM_APP_PREVIEW_READY (WM_APP + 20)

#define WM_APP_TEXT_PREVIEW_READY (WM_APP + 21)

typedef struct PreviewResult {
    uint64_t item_id;
    uint32_t gen;
    PreviewKind kind;
    HBITMAP bmp;
    int w;
    int h;
    bool ok;
} PreviewResult;

typedef struct TextPreviewResult {
    uint64_t item_id;
    uint32_t gen;
    bool ok;
    wchar_t *text;
} TextPreviewResult;

bool Preview_Init(HWND hwnd);
void Preview_Shutdown(void);

void Preview_RequestForItem(AppState *s, int index);
