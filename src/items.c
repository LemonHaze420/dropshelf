#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "items.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t *WStr_Dup(const wchar_t *s)
{
    if (!s) return NULL;
    size_t len = wcslen(s);
    wchar_t *out = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    memcpy(out, s, (len + 1) * sizeof(wchar_t));
    return out;
}

static wchar_t *WStr_DupRange(const wchar_t *s, size_t len)
{
    wchar_t *out = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    memcpy(out, s, len * sizeof(wchar_t));
    out[len] = L'\0';
    return out;
}

static wchar_t *Path_ToAbsolute(const wchar_t *path)
{
    if (!path || !path[0]) return WStr_Dup(L"");

    DWORD needed = GetFullPathNameW(path, 0, NULL, NULL);
    if (needed == 0) return WStr_Dup(path);
    wchar_t *buf = (wchar_t *)malloc((needed + 1) * sizeof(wchar_t));
    if (!buf) return WStr_Dup(path);
    DWORD written = GetFullPathNameW(path, needed + 1, buf, NULL);
    if (written == 0)
    {
        free(buf);
        return WStr_Dup(path);
    }
    return buf;
}

static void Items_EnsureCap(AppState *s, size_t cap)
{
    if (s->items_cap >= cap) return;
    size_t new_cap = s->items_cap ? s->items_cap * 2 : 16;
    if (new_cap < cap) new_cap = cap;
    DropItem *new_items = (DropItem *)realloc(s->items, new_cap * sizeof(DropItem));
    if (!new_items) return;
    s->items = new_items;
    s->items_cap = new_cap;
}

void Items_Init(AppState *s)
{
    memset(s, 0, sizeof(*s));
    s->selected_index = -1;
    s->hover_index = -1;
    s->selection_anchor = -1;
    s->mouse_down_index = -1;
    s->last_click_index = -1;
    s->next_id = 1;
}

void Items_Free(AppState *s)
{
    if (!s) return;
    for (size_t i = 0; i < s->items_len; i++)
    {
        free(s->items[i].path);
        free(s->items[i].text);
        free(s->items[i].file_text_preview);
        if (s->items[i].preview.image.hbmp)
        {
            DeleteObject(s->items[i].preview.image.hbmp);
            s->items[i].preview.image.hbmp = NULL;
        }
    }
    free(s->items);
    s->items = NULL;
    s->items_len = 0;
    s->items_cap = 0;
}

void Items_AddFile(AppState *s, const wchar_t *path)
{
    if (!s || !path) return;
    Items_EnsureCap(s, s->items_len + 1);
    if (s->items_len >= s->items_cap) return;

    DropItem it = {0};
    it.type = ITEM_FILE;
    it.id = s->next_id++;
    it.path = Path_ToAbsolute(path);
    it.selected = false;
    it.preview.kind = PREVIEW_KIND_NONE;
    it.preview.state = PREVIEW_STATE_EMPTY;
    it.preview.gen = 0;
    it.preview.image.hbmp = NULL;
    it.preview.image.w = 0;
    it.preview.image.h = 0;

    it.file_text_state = PREVIEW_STATE_EMPTY;
    it.file_text_gen = 0;
    it.file_text_preview = NULL;

    s->items[s->items_len++] = it;
}

void Items_AddText(AppState *s, const wchar_t *text)
{
    if (!s || !text) return;
    Items_EnsureCap(s, s->items_len + 1);
    if (s->items_len >= s->items_cap) return;

    DropItem it = {0};
    it.type = ITEM_TEXT;
    it.id = s->next_id++;
    it.text = WStr_Dup(text);
    it.selected = false;
    it.preview.kind = PREVIEW_KIND_NONE;
    it.preview.state = PREVIEW_STATE_EMPTY;
    it.preview.gen = 0;
    it.preview.image.hbmp = NULL;
    it.preview.image.w = 0;
    it.preview.image.h = 0;

    it.file_text_state = PREVIEW_STATE_EMPTY;
    it.file_text_gen = 0;
    it.file_text_preview = NULL;

    s->items[s->items_len++] = it;
}

void Items_Remove(AppState *s, int index)
{
    if (!s) return;
    if (index < 0 || (size_t)index >= s->items_len) return;

    free(s->items[index].path);
    free(s->items[index].text);
    free(s->items[index].file_text_preview);
    if (s->items[index].preview.image.hbmp)
    {
        DeleteObject(s->items[index].preview.image.hbmp);
        s->items[index].preview.image.hbmp = NULL;
    }

    size_t tail = s->items_len - (size_t)index - 1;
    if (tail > 0)
    {
        memmove(&s->items[index], &s->items[index + 1], tail * sizeof(DropItem));
    }
    s->items_len--;

    if (s->selected_index == index) s->selected_index = -1;
    if (s->selected_index > index) s->selected_index--;
}

void Items_ClearSelection(AppState *s)
{
    if (!s) return;
    for (size_t i = 0; i < s->items_len; i++) s->items[i].selected = false;
    s->selected_index = -1;
}

void Items_SelectSingle(AppState *s, int index)
{
    if (!s) return;
    Items_ClearSelection(s);
    if (index < 0 || (size_t)index >= s->items_len) return;
    s->items[index].selected = true;
    s->selected_index = index;
    s->selection_anchor = index;
}

void Items_ToggleSelected(AppState *s, int index)
{
    if (!s) return;
    if (index < 0 || (size_t)index >= s->items_len) return;
    s->items[index].selected = !s->items[index].selected;
    s->selected_index = index;
    s->selection_anchor = index;
}

void Items_SelectRange(AppState *s, int a, int b)
{
    if (!s) return;
    if (s->items_len == 0) return;
    if (a < 0) a = 0;
    if (b < 0) b = 0;
    if ((size_t)a >= s->items_len) a = (int)s->items_len - 1;
    if ((size_t)b >= s->items_len) b = (int)s->items_len - 1;
    if (a > b) { int t = a; a = b; b = t; }

    Items_ClearSelection(s);
    for (int i = a; i <= b; i++) s->items[i].selected = true;
    s->selected_index = b;
}

int Items_CountSelected(const AppState *s)
{
    if (!s) return 0;
    int c = 0;
    for (size_t i = 0; i < s->items_len; i++) if (s->items[i].selected) c++;
    return c;
}

void Items_SelectAll(AppState *s)
{
    if (!s) return;
    if (s->items_len == 0) return;
    for (size_t i = 0; i < s->items_len; i++) s->items[i].selected = true;
    s->selected_index = (int)s->items_len - 1;
    if (s->selection_anchor < 0) s->selection_anchor = 0;
}

int Items_RemoveSelected(AppState *s)
{
    if (!s) return 0;
    int removed = 0;
    for (int i = (int)s->items_len - 1; i >= 0; i--)
    {
        if (s->items[i].selected)
        {
            Items_Remove(s, i);
            removed++;
        }
    }

    if (s->items_len == 0)
    {
        s->selection_anchor = -1;
        s->selected_index = -1;
    }
    else if (s->selection_anchor >= (int)s->items_len)
    {
        s->selection_anchor = (int)s->items_len - 1;
    }

    return removed;
}

const wchar_t *Path_Basename(const wchar_t *path)
{
    if (!path) return L"";
    const wchar_t *last = path;
    for (const wchar_t *p = path; *p; p++)
    {
        if (*p == L'\\' || *p == L'/') last = p + 1;
    }
    return last;
}

void Text_MakePreview(const wchar_t *in, wchar_t *out, size_t out_cap, int max_chars)
{
    if (!out || out_cap == 0) return;
    out[0] = L'\0';
    if (!in) return;

    size_t o = 0;
    int count = 0;
    for (const wchar_t *p = in; *p && o + 1 < out_cap; p++)
    {
        wchar_t ch = *p;
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        out[o++] = ch;
        count++;
        if (count >= max_chars) break;
    }
    out[o] = L'\0';

    if ((int)wcslen(in) > max_chars)
    {
        if (o + 4 < out_cap)
        {
            out[o++] = L'.';
            out[o++] = L'.';
            out[o++] = L'.';
            out[o] = L'\0';
        }
    }
}
