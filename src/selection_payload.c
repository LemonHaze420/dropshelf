#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "selection_payload.h"

#include <shellapi.h>
#include <shlobj.h>

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static HGLOBAL MakeHDropSingleFile(const wchar_t *path)
{
    if (!path) return NULL;
    size_t len = wcslen(path);
    size_t bytes = sizeof(DROPFILES) + (len + 2) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return NULL;
    DROPFILES *df = (DROPFILES *)GlobalLock(h);
    if (!df)
    {
        GlobalFree(h);
        return NULL;
    }
    memset(df, 0, sizeof(*df));
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    wchar_t *dst = (wchar_t *)((char *)df + sizeof(DROPFILES));
    memcpy(dst, path, len * sizeof(wchar_t));
    dst[len] = L'\0';
    dst[len + 1] = L'\0';
    GlobalUnlock(h);
    return h;
}

static HGLOBAL MakeUnicodeText(const wchar_t *text)
{
    if (!text) text = L"";
    size_t len = wcslen(text);
    size_t bytes = (len + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return NULL;
    void *dst = GlobalLock(h);
    if (!dst)
    {
        GlobalFree(h);
        return NULL;
    }
    memcpy(dst, text, bytes);
    GlobalUnlock(h);
    return h;
}

HGLOBAL Payload_MakeHDropFromSelection(const AppState *s, int start_index)
{
    if (!s) return NULL;

    int sel_count = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (s->items[i].selected && s->items[i].type == ITEM_FILE) sel_count++;
    }

    if (sel_count == 0)
    {
        if (start_index < 0 || (size_t)start_index >= s->items_len) return NULL;
        if (s->items[start_index].type != ITEM_FILE) return NULL;
        return MakeHDropSingleFile(s->items[start_index].path);
    }

    size_t chars = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_FILE) continue;
        chars += wcslen(s->items[i].path) + 1;
    }
    chars += 1;

    size_t bytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return NULL;
    DROPFILES *df = (DROPFILES *)GlobalLock(h);
    if (!df)
    {
        GlobalFree(h);
        return NULL;
    }

    memset(df, 0, sizeof(*df));
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;

    wchar_t *dst = (wchar_t *)((char *)df + sizeof(DROPFILES));
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_FILE) continue;
        const wchar_t *p = s->items[i].path;
        size_t len = wcslen(p);
        memcpy(dst, p, len * sizeof(wchar_t));
        dst += len;
        *dst++ = L'\0';
    }
    *dst++ = L'\0';

    GlobalUnlock(h);
    return h;
}

HGLOBAL Payload_MakeUnicodeTextFromSelectionText(const AppState *s, int start_index)
{
    if (!s) return NULL;

    int sel_count = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (s->items[i].selected && s->items[i].type == ITEM_TEXT) sel_count++;
    }

    if (sel_count == 0)
    {
        if (start_index < 0 || (size_t)start_index >= s->items_len) return NULL;
        if (s->items[start_index].type != ITEM_TEXT) return NULL;
        return MakeUnicodeText(s->items[start_index].text);
    }

    size_t total = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_TEXT) continue;
        total += wcslen(s->items[i].text);
        total += 4;
    }
    if (total >= 4) total -= 4;
    total += 1;

    size_t bytes = total * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return NULL;
    wchar_t *dst = (wchar_t *)GlobalLock(h);
    if (!dst)
    {
        GlobalFree(h);
        return NULL;
    }

    bool first = true;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_TEXT) continue;
        if (!first)
        {
            *dst++ = L'\r';
            *dst++ = L'\n';
            *dst++ = L'\r';
            *dst++ = L'\n';
        }
        first = false;
        const wchar_t *p = s->items[i].text;
        size_t len = wcslen(p);
        memcpy(dst, p, len * sizeof(wchar_t));
        dst += len;
    }
    *dst = L'\0';
    GlobalUnlock(h);
    return h;
}

static HGLOBAL MakeUnicodeTextFromFileSelectionOrFallback(const AppState *s, int start_index)
{
    if (!s) return NULL;

    int sel_count = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (s->items[i].selected && s->items[i].type == ITEM_FILE) sel_count++;
    }

    if (sel_count == 0)
    {
        if (start_index < 0 || (size_t)start_index >= s->items_len) return NULL;
        if (s->items[start_index].type != ITEM_FILE) return NULL;
        return MakeUnicodeText(s->items[start_index].path);
    }

    size_t total = 0;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_FILE) continue;
        total += wcslen(s->items[i].path);
        total += 2;
    }
    if (total >= 2) total -= 2;
    total += 1;

    size_t bytes = total * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h) return NULL;
    wchar_t *dst = (wchar_t *)GlobalLock(h);
    if (!dst)
    {
        GlobalFree(h);
        return NULL;
    }

    bool first = true;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (!s->items[i].selected || s->items[i].type != ITEM_FILE) continue;
        if (!first)
        {
            *dst++ = L'\r';
            *dst++ = L'\n';
        }
        first = false;
        const wchar_t *p = s->items[i].path;
        size_t len = wcslen(p);
        memcpy(dst, p, len * sizeof(wchar_t));
        dst += len;
    }
    *dst = L'\0';
    GlobalUnlock(h);
    return h;
}

HGLOBAL Payload_MakeUnicodeTextFromSelectionFilesOrText(const AppState *s, int start_index)
{
    HGLOBAL files = MakeUnicodeTextFromFileSelectionOrFallback(s, start_index);
    if (files) return files;
    return Payload_MakeUnicodeTextFromSelectionText(s, start_index);
}
