// Dylan E - 2026

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <objbase.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "app.h"
#include "clipboard.h"
#include "dragdrop_ole.h"
#include "icon_wic.h"
#include "items.h"
#include "preview.h"
#include "ui.h"

#include "clay.h"

#include "../vendor/clay_renderer_gdi.c"

static const wchar_t *g_wnd_class = L"dropspot";
static const wchar_t *g_wnd_title_ws = L"dropspot";
static const char *g_wnd_title = "dropspot";

static AppState g_state;
static HFONT g_fonts[1];
static long g_lastWheelMsgTime;
static HICON g_appIconBig;
static HICON g_appIconSmall;

enum { TIMER_SET_TITLE = 1 };

static int FindItemIndexById(const AppState *s, uint64_t id)
{
    if (!s) return -1;
    for (size_t i = 0; i < s->items_len; i++)
    {
        if (s->items[i].id == id) return (int)i;
    }
    return -1;
}

static void EnableDarkTitleBar(HWND hwnd)
{
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;

    typedef HRESULT (WINAPI *DwmSetWindowAttributeFn)(HWND, DWORD, LPCVOID, DWORD);
    DwmSetWindowAttributeFn fn = (DwmSetWindowAttributeFn)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (!fn)
    {
        FreeLibrary(dwm);
        return;
    }

    BOOL v = TRUE;
    fn(hwnd, 20, &v, sizeof(v));
    fn(hwnd, 19, &v, sizeof(v));
    FreeLibrary(dwm);
}

static void HandleClayErrors(Clay_ErrorData errorData)
{
    (void)errorData;
}

static bool FileExistsW(const wchar_t *path)
{
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static bool GetExeDirW(wchar_t *out, size_t out_cap)
{
    if (!out || out_cap == 0) return false;
    out[0] = 0;

    DWORD n = GetModuleFileNameW(NULL, out, (DWORD)out_cap);
    if (n == 0 || n >= out_cap) return false;

    for (DWORD i = n; i > 0; i--)
    {
        wchar_t c = out[i - 1];
        if (c == L'\\' || c == L'/')
        {
            out[i - 1] = 0;
            return true;
        }
    }

    out[0] = 0;
    return false;
}

static bool JoinPath2W(wchar_t *out, size_t out_cap, const wchar_t *a, const wchar_t *b)
{
    if (!out || out_cap == 0) return false;
    if (!a) a = L"";
    if (!b) b = L"";

    int n = _snwprintf_s(out, out_cap, _TRUNCATE, L"%s\\%s", a, b);
    return n > 0;
}

static bool JoinPath3W(wchar_t *out, size_t out_cap, const wchar_t *a, const wchar_t *b, const wchar_t *c)
{
    wchar_t tmp[MAX_PATH];
    if (!JoinPath2W(tmp, sizeof(tmp) / sizeof(tmp[0]), a, b)) return false;
    return JoinPath2W(out, out_cap, tmp, c);
}

static bool FindIconPngPath(wchar_t *out, size_t out_cap)
{
    wchar_t exe_dir[MAX_PATH];
    if (!GetExeDirW(exe_dir, sizeof(exe_dir) / sizeof(exe_dir[0]))) exe_dir[0] = 0;

    if (exe_dir[0])
    {
        if (JoinPath2W(out, out_cap, exe_dir, L"icon.png") && FileExistsW(out)) return true;
        if (JoinPath3W(out, out_cap, exe_dir, L"..", L"icon.png") && FileExistsW(out)) return true;
    }

    if (FileExistsW(L"icon.png"))
    {
        wcsncpy_s(out, out_cap, L"icon.png", _TRUNCATE);
        return true;
    }

    out[0] = 0;
    return false;
}

static int HitTestCellIndex(const AppState *s)
{
    if (!s) return -1;
    for (int i = 0; i < (int)s->items_len; i++)
    {
        if (Clay_PointerOver(CLAY_IDI("Cell", i))) return i;
    }
    return -1;
}

static void SetClayLayoutDimensionsFromClient(HWND hwnd)
{
    RECT r;
    if (!GetClientRect(hwnd, &r)) return;
    Clay_SetLayoutDimensions((Clay_Dimensions){ .width = (float)(r.right - r.left), .height = (float)(r.bottom - r.top) });
}

static void AutoResizeIfAllowed(HWND hwnd, AppState *s)
{
    if (!s || s->user_resized) return;

    RECT cr;
    if (!GetClientRect(hwnd, &cr)) return;
    int client_w = cr.right - cr.left;
    if (client_w < UI_MIN_CLIENT_W) client_w = UI_MIN_CLIENT_W;

    int cols = (client_w - (UI_PADDING * 2) + UI_GRID_GAP) / (UI_CELL_W + UI_GRID_GAP);
    if (cols < 1) cols = 1;

    int count = (int)s->items_len;
    if (count < 1) count = 1;
    int rows = (count + cols - 1) / cols;

    int desired_client_h = UI_PADDING * 2 + rows * UI_CELL_H + (rows - 1) * UI_GRID_GAP;
    if (desired_client_h < UI_MIN_CLIENT_H) desired_client_h = UI_MIN_CLIENT_H;
    if (desired_client_h > UI_MAX_CLIENT_H) desired_client_h = UI_MAX_CLIENT_H;

    RECT wr;
    if (!GetWindowRect(hwnd, &wr)) return;
    int win_w = wr.right - wr.left;

    RECT rc = { 0, 0, client_w, desired_client_h };
    DWORD style = (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE);
    DWORD ex = (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    AdjustWindowRectEx(&rc, style, FALSE, ex);

    int win_h = rc.bottom - rc.top;

    SetWindowPos(hwnd, NULL, 0, 0, win_w, win_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void UpdatePointerFromMessage(LPARAM lParam, WPARAM wParam)
{
    int x = GET_X_LPARAM(lParam);
    int y = GET_Y_LPARAM(lParam);
    bool down = (wParam & MK_LBUTTON) != 0;
    Clay_SetPointerState((Clay_Vector2){ .x = (float)x, .y = (float)y }, down);
}

static HFONT CreateUiFont(HWND hwnd)
{
    HDC hdc = GetDC(hwnd);
    int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);

    int pt = 10;
    int height = -MulDiv(pt, dpi, 72);
    return CreateFontW(height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        Items_Init(&g_state);

        EnableDarkTitleBar(hwnd);

        SetWindowTextW(hwnd, g_wnd_title_ws);
        SetWindowTextA(hwnd, g_wnd_title);

        SetTimer(hwnd, TIMER_SET_TITLE, 100, NULL);

        DragAcceptFiles(hwnd, TRUE);

        if (g_appIconBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_appIconBig);
        if (g_appIconSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_appIconSmall);

        uint64_t mem = Clay_MinMemorySize();
        Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(mem, malloc((size_t)mem));
        Clay_Initialize(arena, (Clay_Dimensions){ .width = 800, .height = 500 }, (Clay_ErrorHandler){ HandleClayErrors });

        Clay_Win32_SetRendererFlags(CLAYGDI_RF_ALPHABLEND | CLAYGDI_RF_SMOOTHCORNERS);

        g_fonts[0] = CreateUiFont(hwnd);
        Clay_SetMeasureTextFunction(Clay_Win32_MeasureText, g_fonts);

        SetClayLayoutDimensionsFromClient(hwnd);

        Preview_Init(hwnd);
        return 0;
    }

    case WM_TIMER:
        if (wParam == TIMER_SET_TITLE)
        {
            KillTimer(hwnd, TIMER_SET_TITLE);
            SetWindowTextW(hwnd, g_wnd_title_ws);
            SetWindowTextA(hwnd, g_wnd_title);
            return 0;
        }
        break;

    case WM_DESTROY:
        Preview_Shutdown();
        Items_Free(&g_state);
        if (g_fonts[0]) DeleteObject(g_fonts[0]);
        PostQuitMessage(0);
        return 0;

    case WM_APP_PREVIEW_READY:
    {
        PreviewResult *res = (PreviewResult *)lParam;
        if (!res) return 0;

        int idx = FindItemIndexById(&g_state, res->item_id);
        if (idx >= 0 && (size_t)idx < g_state.items_len)
        {
            DropItem *it = &g_state.items[idx];
            if (it->preview.gen == res->gen)
            {
                if (it->preview.image.hbmp)
                {
                    DeleteObject(it->preview.image.hbmp);
                    it->preview.image.hbmp = NULL;
                }

                it->preview.kind = res->kind;
                if (res->ok && res->bmp)
                {
                    it->preview.image.hbmp = res->bmp;
                    it->preview.image.w = res->w;
                    it->preview.image.h = res->h;
                    it->preview.state = PREVIEW_STATE_READY;
                    res->bmp = NULL;
                }
                else
                {
                    it->preview.state = PREVIEW_STATE_FAILED;
                }
            }
        }

        if (res->bmp) DeleteObject(res->bmp);
        free(res);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO *mmi = (MINMAXINFO *)lParam;
        RECT rc = { 0, 0, UI_MIN_CLIENT_W, UI_MIN_CLIENT_H };
        DWORD style = (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE);
        DWORD ex = (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE);
        AdjustWindowRectEx(&rc, style, FALSE, ex);
        mmi->ptMinTrackSize.x = rc.right - rc.left;
        mmi->ptMinTrackSize.y = rc.bottom - rc.top;
        return 0;
    }

    case WM_SIZE:
        SetClayLayoutDimensionsFromClient(hwnd);
        SetWindowTextW(hwnd, g_wnd_title_ws);
        SetWindowTextA(hwnd, g_wnd_title);
        if (wParam == SIZE_RESTORED && g_state.items_len > 0)
        {
            g_state.user_resized = true;
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_DROPFILES:
    {
        size_t before = g_state.items_len;
        HDROP hdrop = (HDROP)wParam;
        UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, NULL, 0);
        for (UINT i = 0; i < count; i++)
        {
            UINT len = DragQueryFileW(hdrop, i, NULL, 0);
            if (len == 0) continue;
            wchar_t *buf = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
            if (!buf) continue;
            DragQueryFileW(hdrop, i, buf, len + 1);
            Items_AddFile(&g_state, buf);
            free(buf);
        }
        DragFinish(hdrop);

        for (size_t i = before; i < g_state.items_len; i++)
        {
            Preview_RequestForItem(&g_state, (int)i);
        }

        AutoResizeIfAllowed(hwnd, &g_state);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_KEYDOWN:
    {
        if (wParam == VK_ESCAPE)
        {
            DestroyWindow(hwnd);
            return 0;
        }

        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && (wParam == 'A'))
        {
            Items_SelectAll(&g_state);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (ctrl && (wParam == 'V'))
        {
            size_t before = g_state.items_len;
            if (Clipboard_HandlePaste(hwnd, &g_state))
            {
                for (size_t i = before; i < g_state.items_len; i++)
                {
                    Preview_RequestForItem(&g_state, (int)i);
                }
                AutoResizeIfAllowed(hwnd, &g_state);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        if (ctrl && (wParam == 'C'))
        {
            Clipboard_CopySelection(hwnd, &g_state, g_state.hover_index);
            return 0;
        }

        if (wParam == VK_DELETE)
        {
            int removed = Items_RemoveSelected(&g_state);
            if (removed == 0 && g_state.hover_index >= 0 && (size_t)g_state.hover_index < g_state.items_len)
            {
                Items_Remove(&g_state, g_state.hover_index);
            }
            AutoResizeIfAllowed(hwnd, &g_state);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        return 0;
    }

    case WM_LBUTTONDOWN:
    {
        SetFocus(hwnd);
        SetCapture(hwnd);
        g_state.mouse_down = true;
        g_state.drag_in_progress = false;
        g_state.mouse_down_pt.x = GET_X_LPARAM(lParam);
        g_state.mouse_down_pt.y = GET_Y_LPARAM(lParam);

        UpdatePointerFromMessage(lParam, wParam);

        g_state.hover_index = -1;
        UI_BuildLayout(&g_state, hwnd, false);
        int idx = HitTestCellIndex(&g_state);
        g_state.hover_index = idx;
        g_state.mouse_down_index = idx;

        if (idx >= 0 && (size_t)idx < g_state.items_len)
        {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (shift)
            {
                int anchor = g_state.selection_anchor;
                if (anchor < 0) anchor = idx;
                Items_SelectRange(&g_state, anchor, idx);
            }
            else if (ctrl)
            {
                Items_ToggleSelected(&g_state, idx);
            }
            else
            {
                if (!g_state.items[idx].selected)
                {
                    Items_SelectSingle(&g_state, idx);
                }
            }
        }

        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_LBUTTONDBLCLK:
    {
        UpdatePointerFromMessage(lParam, wParam);
        g_state.hover_index = -1;
        UI_BuildLayout(&g_state, hwnd, false);
        int idx = HitTestCellIndex(&g_state);
        g_state.hover_index = idx;
        if (idx >= 0 && (size_t)idx < g_state.items_len)
        {
            if (g_state.items[idx].type == ITEM_FILE)
            {
                ShellExecuteW(hwnd, L"open", g_state.items[idx].path, NULL, NULL, SW_SHOWNORMAL);
            }
            else
            {
                Clipboard_SetUnicodeText(hwnd, g_state.items[idx].text);
            }
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_LBUTTONUP:
        ReleaseCapture();
        g_state.mouse_down = false;
        g_state.mouse_down_index = -1;
        g_state.drag_in_progress = false;
        UpdatePointerFromMessage(lParam, wParam);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_MOUSEMOVE:
    {
        UpdatePointerFromMessage(lParam, wParam);

        if (g_state.mouse_down && !g_state.drag_in_progress && g_state.mouse_down_index >= 0)
        {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int dx = abs(x - g_state.mouse_down_pt.x);
            int dy = abs(y - g_state.mouse_down_pt.y);
            int thresh_x = GetSystemMetrics(SM_CXDRAG);
            int thresh_y = GetSystemMetrics(SM_CYDRAG);

            if (dx >= thresh_x || dy >= thresh_y)
            {
                g_state.drag_in_progress = true;
                ReleaseCapture();

                int idx = g_state.mouse_down_index;
                if (idx >= 0 && (size_t)idx < g_state.items_len)
                {
                    DragDrop_BeginSelection(hwnd, &g_state, idx);
                }

                g_state.mouse_down = false;
                g_state.mouse_down_index = -1;
                g_state.drag_in_progress = false;
            }
        }

        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_MOUSEWHEEL:
    {
        short zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        long now = GetMessageTime();
        float dt = (g_lastWheelMsgTime == 0) ? 0.016f : (now - g_lastWheelMsgTime) / 1000.0f;
        g_lastWheelMsgTime = now;
        Clay_UpdateScrollContainers(true, (Clay_Vector2){ .x = 0, .y = (float)zDelta }, dt);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_PAINT:
    {
        g_state.hover_index = -1;
        UI_BuildLayout(&g_state, hwnd, false);
        Clay_RenderCommandArray cmds = UI_BuildLayout(&g_state, hwnd, true);
        Clay_Win32_Render(hwnd, cmds, g_fonts);
        return 0;
    }
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, PWSTR cmdLine, int showCmd)
{
    OleInitialize(NULL);

    wchar_t icon_path[MAX_PATH];
    if (FindIconPngPath(icon_path, sizeof(icon_path) / sizeof(icon_path[0])))
    {
        g_appIconBig = Icon_LoadPngAsHicon(icon_path, 256);
        g_appIconSmall = Icon_LoadPngAsHicon(icon_path, 32);

        if (!g_appIconBig || !g_appIconSmall)
        {
            OutputDebugStringW(L"dropspot: failed to load icon.png via WIC\n");
        }
    }

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = g_wnd_class;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = g_appIconBig ? g_appIconBig : LoadIcon(NULL, IDI_APPLICATION);
    wc.hIconSm = g_appIconSmall ? g_appIconSmall : LoadIcon(NULL, IDI_APPLICATION);
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (!RegisterClassExW(&wc))
    {
        return 1;
    }

    RECT rc = { 0, 0, 720, 380 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hwnd = CreateWindowW(
        g_wnd_class,
        g_wnd_title_ws,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left,
        rc.bottom - rc.top,
        NULL,
        NULL,
        hInstance,
        NULL);

    if (!hwnd)
    {
        OleUninitialize();
        return 1;
    }

    SetWindowTextW(hwnd, g_wnd_title_ws);
    SetWindowTextA(hwnd, g_wnd_title);

    {
        RECT cr = { 0, 0, 720, 380 };
        DWORD style = (DWORD)GetWindowLongPtr(hwnd, GWL_STYLE);
        DWORD ex = (DWORD)GetWindowLongPtr(hwnd, GWL_EXSTYLE);
        AdjustWindowRectEx(&cr, style, FALSE, ex);
        SetWindowPos(hwnd, NULL, 0, 0, cr.right - cr.left, cr.bottom - cr.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_appIconBig) DestroyIcon(g_appIconBig);
    if (g_appIconSmall) DestroyIcon(g_appIconSmall);
    OleUninitialize();
    return (int)msg.wParam;
}
