#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "ui.h"

#include "items.h"

#include <shellapi.h>

#include <stdlib.h>
#include <string.h>

typedef struct UiScratch {
    char *buf;
    size_t cap;
    size_t len;
} UiScratch;

static UiScratch g_scratch;

static void Scratch_Reset(void)
{
    g_scratch.len = 0;
}

static void *Scratch_Alloc(size_t sz)
{
    if (sz == 0) sz = 1;
    size_t need = g_scratch.len + sz;
    if (need > g_scratch.cap)
    {
        size_t new_cap = g_scratch.cap ? g_scratch.cap * 2 : 4096;
        while (new_cap < need) new_cap *= 2;
        char *new_buf = (char *)realloc(g_scratch.buf, new_cap);
        if (!new_buf) return NULL;
        g_scratch.buf = new_buf;
        g_scratch.cap = new_cap;
    }
    void *p = g_scratch.buf + g_scratch.len;
    g_scratch.len += sz;
    return p;
}

static Clay_String ClayString_FromWide(const wchar_t *w)
{
    if (!w) return CLAY_STRING("");
    int bytes = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (bytes <= 1) return CLAY_STRING("");
    char *dst = (char *)Scratch_Alloc((size_t)bytes);
    if (!dst) return CLAY_STRING("");
    WideCharToMultiByte(CP_UTF8, 0, w, -1, dst, bytes, NULL, NULL);
    return (Clay_String){ .length = (int32_t)strlen(dst), .chars = dst };
}

static Clay_String ClayString_FromLiteral(const char *s)
{
    if (!s) return (Clay_String){0};
    return (Clay_String){ .isStaticallyAllocated = true, .length = (int32_t)strlen(s), .chars = s };
}

static Clay_Color C(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (Clay_Color){ .r = r, .g = g, .b = b, .a = a };
}

Clay_RenderCommandArray UI_BuildLayout(AppState *s, HWND hwnd, bool interactive)
{
    Scratch_Reset();

    int client_w = 800;
    int client_h = 500;
    if (hwnd)
    {
        RECT cr;
        if (GetClientRect(hwnd, &cr))
        {
            client_w = cr.right - cr.left;
            client_h = cr.bottom - cr.top;
        }
    }

    int available_w = client_w - (UI_PADDING * 4);
    int available_h = client_h - (UI_PADDING * 4);
    if (available_w < 1) available_w = 1;
    if (available_h < 1) available_h = 1;

    int count_for_grid = (s && s->items_len > 0) ? (int)s->items_len : 1;

    int best_cols = 1;
    int best_rows = count_for_grid;
    int best_cell_w = available_w;
    int best_cell_h = (available_h - (best_rows - 1) * UI_GRID_GAP) / best_rows;
    if (best_cell_h < 1) best_cell_h = 1;

    int max_cols = count_for_grid;
    if (max_cols > 12) max_cols = 12;
    for (int cols = 1; cols <= max_cols; cols++)
    {
        int rows = (count_for_grid + cols - 1) / cols;
        int cell_w = (available_w - (cols - 1) * UI_GRID_GAP) / cols;
        int cell_h = (available_h - (rows - 1) * UI_GRID_GAP) / rows;
        if (cell_w < 1 || cell_h < 1) continue;
        long long area = (long long)cell_w * (long long)cell_h;
        long long best_area = (long long)best_cell_w * (long long)best_cell_h;
        if (area > best_area)
        {
            best_cols = cols;
            best_rows = rows;
            best_cell_w = cell_w;
            best_cell_h = cell_h;
        }
    }

    int cell_w = best_cell_w;
    int cell_h = best_cell_h;
    int cols = best_cols;
    int rows = best_rows;

    if (cell_w < 1) cell_w = 1;
    if (cell_h < 1) cell_h = 1;

    Clay_TextElementConfig *textBody = CLAY_TEXT_CONFIG({
        .fontId = 0,
        .fontSize = 16,
        .textColor = C(232, 238, 246, 255),
    });

    Clay_TextElementConfig *textSmall = CLAY_TEXT_CONFIG({
        .fontId = 0,
        .fontSize = 13,
        .textColor = C(171, 184, 201, 255),
    });

    Clay_TextElementConfig *textPreview = CLAY_TEXT_CONFIG({
        .fontId = 0,
        .fontSize = 14,
        .lineHeight = 18,
        .textColor = C(206, 216, 228, 255),
        .wrapMode = CLAY_TEXT_WRAP_WORDS,
    });

    Clay_TextElementConfig *textWhite = CLAY_TEXT_CONFIG({
        .fontId = 0,
        .fontSize = 14,
        .textColor = C(255, 255, 255, 255),
    });

    Clay_BeginLayout();

    CLAY(CLAY_ID("Root"), (Clay_ElementDeclaration){
        .layout = {
            .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
            .padding = CLAY_PADDING_ALL(UI_PADDING),
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .childGap = UI_GRID_GAP,
        },
        .backgroundColor = C(12, 16, 22, 255),
    }) {
        CLAY(CLAY_ID("ListOuter"), (Clay_ElementDeclaration){
            .layout = {
                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                .padding = CLAY_PADDING_ALL(UI_PADDING),
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .childGap = UI_GRID_GAP,
            },
            .backgroundColor = C(18, 25, 34, 255),
            .cornerRadius = CLAY_CORNER_RADIUS(12),
            .border = { .width = { .left = 1, .right = 1, .top = 1, .bottom = 1 }, .color = C(40, 55, 74, 255) },
            .clip = { .vertical = true, .childOffset = Clay_GetScrollOffset() },
        }) {
            if (!s || s->items_len == 0)
            {
                CLAY(CLAY_ID("Empty"), (Clay_ElementDeclaration){
                    .layout = {
                        .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                        .padding = CLAY_PADDING_ALL(24),
                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                        .childGap = 12,
                        .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER },
                    },
                }) {
                    CLAY_TEXT(CLAY_STRING("Drop files here"), textBody);
                    CLAY_TEXT(CLAY_STRING("Ctrl+V paste text  •  Ctrl+C copy selection  •  Del remove from shelf"), textSmall);
                    CLAY_TEXT(CLAY_STRING("Drag out to export to Explorer/other apps"), textSmall);
                }
            }
            else
            {
                int count = (int)s->items_len;
                rows = (count + cols - 1) / cols;
                int idx = 0;
                for (int row = 0; row < rows; row++)
                {
                    CLAY(CLAY_IDI("GridRow", row), (Clay_ElementDeclaration){
                        .layout = {
                            .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED((float)cell_h) },
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .childGap = UI_GRID_GAP,
                        },
                    }) {
                        for (int col = 0; col < cols && idx < count; col++, idx++)
                        {
                            DropItem *it = &s->items[idx];
                            bool selected = it->selected;

                            bool hasPreview = (it->type == ITEM_FILE) && (it->preview.state == PREVIEW_STATE_READY) && it->preview.image.hbmp;
                            bool hasFileText = (it->type == ITEM_FILE) && (it->file_text_state == PREVIEW_STATE_READY) && it->file_text_preview;

                            CLAY(CLAY_IDI("Cell", idx), (Clay_ElementDeclaration){
                                .layout = {
                                    .sizing = { CLAY_SIZING_FIXED((float)cell_w), CLAY_SIZING_FIXED((float)cell_h) },
                                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                    .childGap = 6,
                                },
                                .backgroundColor = hasPreview ? C(0, 0, 0, 0) : C(22, 30, 41, 255),
                                .cornerRadius = CLAY_CORNER_RADIUS(14),
                                .border = { .width = { .left = 1, .right = 1, .top = 1, .bottom = 1 }, .color = selected ? C(110, 178, 255, 255) : C(45, 62, 84, 255) },
                                .clip = { .horizontal = true, .vertical = true },
                            }) {
                                if (Clay_Hovered()) s->hover_index = idx;

                                if (hasPreview)
                                {
                                    CLAY(CLAY_IDI("CellPreview", idx), (Clay_ElementDeclaration){
                                        .layout = {
                                            .sizing = { CLAY_SIZING_FIXED((float)cell_w), CLAY_SIZING_FIXED((float)cell_h) },
                                        },
                                        .floating = {
                                            .attachTo = CLAY_ATTACH_TO_PARENT,
                                            .attachPoints = { .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP },
                                            .offset = { .x = 0, .y = 0 },
                                            .zIndex = 0,
                                            .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH,
                                            .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                        },
                                        .cornerRadius = CLAY_CORNER_RADIUS(14),
                                        .image = { .imageData = &it->preview.image },
                                    }) {}
                                }

                                if (selected)
                                {
                                    CLAY(CLAY_IDI("CellSel", idx), (Clay_ElementDeclaration){
                                        .layout = { .sizing = { CLAY_SIZING_FIXED((float)cell_w), CLAY_SIZING_FIXED((float)cell_h) } },
                                        .floating = {
                                            .attachTo = CLAY_ATTACH_TO_PARENT,
                                            .attachPoints = { .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP },
                                            .offset = { .x = 0, .y = 0 },
                                            .zIndex = 1,
                                            .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH,
                                            .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                        },
                                        .backgroundColor = C(110, 178, 255, 34),
                                        .cornerRadius = CLAY_CORNER_RADIUS(14),
                                    }) {}
                                }

                                CLAY(CLAY_IDI("CellContent", idx), (Clay_ElementDeclaration){
                                    .layout = {
                                        .sizing = { CLAY_SIZING_FIXED((float)cell_w), CLAY_SIZING_FIXED((float)cell_h) },
                                        .padding = CLAY_PADDING_ALL(12),
                                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                        .childGap = 8,
                                    },
                                    .floating = {
                                        .attachTo = CLAY_ATTACH_TO_PARENT,
                                        .attachPoints = { .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP },
                                        .offset = { .x = 0, .y = 0 },
                                        .zIndex = 10,
                                        .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH,
                                        .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                    },
                                }) {

                                    const char *badge = "FILE";
                                    Clay_Color badgeBg = C(60, 112, 188, 255);
                                    if (it->type == ITEM_TEXT)
                                    {
                                        badge = "TEXT";
                                        badgeBg = C(120, 132, 148, 255);
                                    }
                                    else if (hasFileText)
                                    {
                                        badge = "TXT";
                                        badgeBg = C(120, 132, 148, 255);
                                    }
                                    else if (it->preview.kind == PREVIEW_KIND_IMAGE)
                                    {
                                        badge = "IMG";
                                        badgeBg = C(37, 168, 122, 255);
                                    }
                                    else if (it->preview.kind == PREVIEW_KIND_VIDEO)
                                    {
                                        badge = "VID";
                                        badgeBg = C(202, 112, 54, 255);
                                    }

                                    CLAY(CLAY_IDI("TopRow", idx), (Clay_ElementDeclaration){
                                        .layout = {
                                            .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(40) },
                                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                            .childGap = 10,
                                            .childAlignment = { .y = CLAY_ALIGN_Y_CENTER },
                                        },
                                    }) {
                                        CLAY(CLAY_IDI("Badge", idx), (Clay_ElementDeclaration){
                                            .layout = {
                                                .sizing = { CLAY_SIZING_FIXED(54), CLAY_SIZING_FIXED(22) },
                                                .padding = CLAY_PADDING_ALL(4),
                                                .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER },
                                            },
                                            .backgroundColor = badgeBg,
                                            .cornerRadius = CLAY_CORNER_RADIUS(11),
                                        }) {
                                            CLAY_TEXT(ClayString_FromLiteral(badge), textWhite);
                                        }

                                        if (it->type == ITEM_FILE)
                                        {
                                            Clay_String main = ClayString_FromWide(Path_Basename(it->path));
                                            CLAY(CLAY_IDI("TitlePlate", idx), (Clay_ElementDeclaration){
                                                .layout = {
                                                    .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(34) },
                                                    .padding = CLAY_PADDING_ALL(8),
                                                    .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                                                },
                                                .backgroundColor = hasPreview ? C(8, 10, 14, 170) : C(12, 16, 22, 255),
                                                .cornerRadius = CLAY_CORNER_RADIUS(10),
                                                .border = { .width = { .left = 1, .right = 1, .top = 1, .bottom = 1 }, .color = C(44, 60, 80, 255) },
                                                .clip = { .horizontal = true },
                                            }) {
                                                CLAY_TEXT(main, textBody);
                                            }
                                        }
                                    }

                                    if (it->type == ITEM_TEXT || hasFileText)
                                    {
                                        Clay_String body = CLAY_STRING("");
                                        if (it->type == ITEM_TEXT)
                                        {
                                            body = ClayString_FromWide(it->text);
                                        }
                                        else if (hasFileText)
                                        {
                                            body = ClayString_FromWide(it->file_text_preview);
                                        }
                                        CLAY(CLAY_IDI("BodyPlate", idx), (Clay_ElementDeclaration){
                                            .layout = {
                                                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                                                .padding = CLAY_PADDING_ALL(10),
                                            },
                                            .backgroundColor = hasPreview ? C(8, 10, 14, 120) : C(12, 16, 22, 255),
                                            .cornerRadius = CLAY_CORNER_RADIUS(10),
                                            .border = { .width = { .left = 1, .right = 1, .top = 1, .bottom = 1 }, .color = C(44, 60, 80, 255) },
                                            .clip = { .vertical = true },
                                        }) {
                                            CLAY_TEXT(body, textPreview);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

    }

    return Clay_EndLayout();
}
