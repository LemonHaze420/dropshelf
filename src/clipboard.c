#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "clipboard.h"

#include "items.h"
#include "selection_payload.h"

#include <shellapi.h>

#include <stdlib.h>
#include <string.h>

static bool Clipboard_AddFilesFromHDROP(AppState *s, HDROP hdrop)
{
    UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, NULL, 0);
    if (count == 0) return false;

    bool added = false;
    for (UINT i = 0; i < count; i++)
    {
        UINT len = DragQueryFileW(hdrop, i, NULL, 0);
        if (len == 0) continue;
        wchar_t *buf = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
        if (!buf) continue;
        DragQueryFileW(hdrop, i, buf, len + 1);
        Items_AddFile(s, buf);
        free(buf);
        added = true;
    }
    return added;
}

bool Clipboard_HandlePaste(HWND hwnd, AppState *s)
{
    if (!OpenClipboard(hwnd)) return false;

    bool added = false;

    if (IsClipboardFormatAvailable(CF_HDROP))
    {
        HANDLE h = GetClipboardData(CF_HDROP);
        if (h)
        {
            added = Clipboard_AddFilesFromHDROP(s, (HDROP)h);
        }
    }
    else if (IsClipboardFormatAvailable(CF_UNICODETEXT))
    {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h)
        {
            const wchar_t *text = (const wchar_t *)GlobalLock(h);
            if (text)
            {
                Items_AddText(s, text);
                GlobalUnlock(h);
                added = true;
            }
        }
    }

    CloseClipboard();
    return added;
}

bool Clipboard_SetUnicodeText(HWND hwnd, const wchar_t *text)
{
    if (!text) text = L"";

    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();

    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem)
    {
        CloseClipboard();
        return false;
    }

    void *dst = GlobalLock(hmem);
    if (!dst)
    {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }

    memcpy(dst, text, bytes);
    GlobalUnlock(hmem);

    if (!SetClipboardData(CF_UNICODETEXT, hmem))
    {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }

    CloseClipboard();
    return true;
}

bool Clipboard_CopySelection(HWND hwnd, const AppState *s, int fallback_index)
{
    if (!s) return false;

    HGLOBAL hdrop = Payload_MakeHDropFromSelection(s, fallback_index);
    HGLOBAL htext = Payload_MakeUnicodeTextFromSelectionFilesOrText(s, fallback_index);
    if (!hdrop && !htext) return false;

    if (!OpenClipboard(hwnd))
    {
        if (hdrop) GlobalFree(hdrop);
        if (htext) GlobalFree(htext);
        return false;
    }

    EmptyClipboard();

    bool ok_any = false;
    if (hdrop)
    {
        if (SetClipboardData(CF_HDROP, hdrop))
        {
            ok_any = true;
            hdrop = NULL; // clipboard owns it
        }
    }

    if (htext)
    {
        if (SetClipboardData(CF_UNICODETEXT, htext))
        {
            ok_any = true;
            htext = NULL; // clipboard owns it
        }
    }

    CloseClipboard();

    if (hdrop) GlobalFree(hdrop);
    if (htext) GlobalFree(htext);
    return ok_any;
}
