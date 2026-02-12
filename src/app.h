#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum ItemType {
    ITEM_FILE = 0,
    ITEM_TEXT = 1,
} ItemType;

typedef enum PreviewKind {
    PREVIEW_KIND_NONE = 0,
    PREVIEW_KIND_IMAGE = 1,
    PREVIEW_KIND_VIDEO = 2,
} PreviewKind;

typedef enum PreviewState {
    PREVIEW_STATE_EMPTY = 0,
    PREVIEW_STATE_PENDING = 1,
    PREVIEW_STATE_READY = 2,
    PREVIEW_STATE_FAILED = 3,
} PreviewState;

typedef struct ClayGdiImage {
    HBITMAP hbmp;
    int w;
    int h;
} ClayGdiImage;

typedef struct ItemPreview {
    PreviewKind kind;
    PreviewState state;
    uint32_t gen;
    ClayGdiImage image;
} ItemPreview;

typedef struct DropItem {
    ItemType type;
    uint64_t id;
    bool selected;
    wchar_t *path; // ITEM_FILE
    wchar_t *text; // ITEM_TEXT

    ItemPreview preview;

    PreviewState file_text_state;
    uint32_t file_text_gen;
    wchar_t *file_text_preview;
} DropItem;

typedef struct AppState {
    DropItem *items;
    size_t items_len;
    size_t items_cap;

    int selected_index;
    int hover_index;

    int selection_anchor;

    bool user_resized;

    bool mouse_down;
    POINT mouse_down_pt;
    int mouse_down_index;
    bool drag_in_progress;

    DWORD last_click_time;
    int last_click_index;

    uint64_t next_id;
} AppState;

enum {
    UI_CELL_W = 220,
    UI_CELL_H = 112,
    UI_GRID_GAP = 10,
    UI_PADDING = 10,
    UI_PREVIEW_CHARS = 120,
    UI_MIN_CLIENT_W = 380,
    UI_MIN_CLIENT_H = 200,
    UI_MAX_CLIENT_H = 700,
};
