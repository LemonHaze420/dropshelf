#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "preview.h"

#include <wincodec.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum {
    PREVIEW_THUMB_SIZE = 256,
    PREVIEW_FFMPEG_TIMEOUT_MS = 5000,
};

typedef struct PreviewJob {
    wchar_t *path;
    uint64_t item_id;
    uint32_t gen;
    PreviewKind kind;
    bool want_text;
    struct PreviewJob *next;
} PreviewJob;

static CRITICAL_SECTION g_previewCs;
static CONDITION_VARIABLE g_previewCv;
static PreviewJob *g_previewHead;
static PreviewJob *g_previewTail;
static bool g_previewQuit;
static HANDLE g_previewThread;
static HWND g_previewHwnd;

static wchar_t g_ffmpegPath[MAX_PATH];
static bool g_haveFfmpeg;

static wchar_t *WStr_Dup(const wchar_t *s)
{
    if (!s) return NULL;
    size_t len = wcslen(s);
    wchar_t *out = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    memcpy(out, s, (len + 1) * sizeof(wchar_t));
    return out;
}

static const wchar_t *Path_Ext(const wchar_t *path)
{
    if (!path) return NULL;

    size_t len = wcslen(path);
    while (len > 0)
    {
        wchar_t ch = path[len - 1];
        if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L'"')
        {
            len--;
            continue;
        }
        break;
    }
    if (len == 0) return NULL;

    for (size_t i = len; i > 0; i--)
    {
        wchar_t ch = path[i - 1];
        if (ch == L'\\' || ch == L'/') break;
        if (ch == L'.')
        {
            if (i >= len) return NULL;
            return &path[i - 1];
        }
    }
    return NULL;
}

static bool Ext_IsAny(const wchar_t *ext, const wchar_t *const *list)
{
    if (!ext) return false;
    for (size_t i = 0; list[i]; i++)
    {
        if (_wcsicmp(ext, list[i]) == 0) return true;
    }
    return false;
}

static PreviewKind PreviewKind_FromPath(const wchar_t *path)
{
    static const wchar_t *const kImageExts[] = {
        L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff", L".webp", L".ico",
        NULL,
    };
    static const wchar_t *const kVideoExts[] = {
        L".mp4", L".mov", L".mkv", L".avi", L".webm", L".m4v", L".mpg", L".mpeg", L".wmv", L".flv",
        NULL,
    };

    const wchar_t *ext = Path_Ext(path);
    if (Ext_IsAny(ext, kImageExts)) return PREVIEW_KIND_IMAGE;
    if (Ext_IsAny(ext, kVideoExts)) return PREVIEW_KIND_VIDEO;
    return PREVIEW_KIND_NONE;
}

static bool Path_IsTextLike(const wchar_t *path)
{
    static const wchar_t *const kTextExts[] = {
        L".txt", L".md", L".log", L".csv",
        L".json", L".xml", L".yml", L".yaml",
        L".ini", L".cfg",
        L".c", L".h", L".cpp", L".hpp",
        L".py", L".js", L".ts", L".tsx", L".jsx",
        L".css", L".html", L".htm",
        NULL,
    };

    const wchar_t *ext = Path_Ext(path);
    return Ext_IsAny(ext, kTextExts);
}

static bool ReadFilePreviewText(const wchar_t *path, wchar_t **out_text)
{
    if (out_text) *out_text = NULL;
    if (!path || !path[0] || !out_text) return false;

    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;

    enum { MAX_BYTES = 8192 };
    uint8_t buf[MAX_BYTES];
    DWORD got = 0;
    BOOL ok = ReadFile(h, buf, MAX_BYTES, &got, NULL);
    CloseHandle(h);
    if (!ok || got == 0) return false;

    const uint8_t *src = buf;
    size_t src_len = (size_t)got;

    if (src_len >= 2 && src[0] == 0xFF && src[1] == 0xFE)
    {
        src += 2;
        src_len -= 2;
        size_t wchars = src_len / 2;
        if (wchars == 0) return false;
        size_t cap = wchars + 1;
        wchar_t *w = (wchar_t *)malloc(cap * sizeof(wchar_t));
        if (!w) return false;
        memcpy(w, src, wchars * 2);
        w[wchars] = 0;
        *out_text = w;
        return true;
    }

    if (src_len >= 3 && src[0] == 0xEF && src[1] == 0xBB && src[2] == 0xBF)
    {
        src += 3;
        src_len -= 3;
    }

    int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)src, (int)src_len, NULL, 0);
    UINT cp = CP_UTF8;
    if (needed <= 0)
    {
        cp = CP_ACP;
        needed = MultiByteToWideChar(cp, 0, (const char *)src, (int)src_len, NULL, 0);
    }
    if (needed <= 0) return false;

    wchar_t *w = (wchar_t *)malloc(((size_t)needed + 1) * sizeof(wchar_t));
    if (!w) return false;
    int written = MultiByteToWideChar(cp, (cp == CP_UTF8) ? MB_ERR_INVALID_CHARS : 0,
        (const char *)src, (int)src_len, w, needed);
    if (written <= 0)
    {
        free(w);
        return false;
    }
    w[written] = 0;

    if (written > 2000)
    {
        w[2000] = 0;
    }
    *out_text = w;
    return true;
}

static HBITMAP CreateBgraDib(int w, int h, void **out_bits)
{
    if (out_bits) *out_bits = NULL;
    if (w <= 0 || h <= 0) return NULL;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP hbmp = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!hbmp) return NULL;
    if (out_bits) *out_bits = bits;
    return hbmp;
}

static void Bgra_Clear(void *bits, int w, int h)
{
    if (!bits || w <= 0 || h <= 0) return;
    memset(bits, 0, (size_t)w * (size_t)h * 4);
}

static HBITMAP LoadImageThumb_WIC(const wchar_t *path, int outSize, int *out_w, int *out_h)
{
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (!path || !path[0]) return NULL;

    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
        &IID_IWICImagingFactory, (LPVOID *)&factory);
    if (FAILED(hr) || !factory) return NULL;

    IWICBitmapDecoder *decoder = NULL;
    hr = factory->lpVtbl->CreateDecoderFromFilename(factory, path, NULL, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder)
    {
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    IWICBitmapFrameDecode *frame = NULL;
    hr = decoder->lpVtbl->GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame)
    {
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    UINT sw = 0, sh = 0;
    frame->lpVtbl->GetSize(frame, &sw, &sh);
    if (sw == 0 || sh == 0)
    {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    int tw = outSize;
    int th = outSize;
    if (sw >= sh)
    {
        th = (int)((double)sh * (double)outSize / (double)sw);
        if (th < 1) th = 1;
    }
    else
    {
        tw = (int)((double)sw * (double)outSize / (double)sh);
        if (tw < 1) tw = 1;
    }

    IWICBitmapScaler *scaler = NULL;
    hr = factory->lpVtbl->CreateBitmapScaler(factory, &scaler);
    if (FAILED(hr) || !scaler)
    {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    hr = scaler->lpVtbl->Initialize(scaler, (IWICBitmapSource *)frame, (UINT)tw, (UINT)th,
        WICBitmapInterpolationModeFant);
    if (FAILED(hr))
    {
        scaler->lpVtbl->Release(scaler);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    IWICFormatConverter *conv = NULL;
    hr = factory->lpVtbl->CreateFormatConverter(factory, &conv);
    if (FAILED(hr) || !conv)
    {
        scaler->lpVtbl->Release(scaler);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    hr = conv->lpVtbl->Initialize(conv, (IWICBitmapSource *)scaler, &GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone, NULL, 0.0f, WICBitmapPaletteTypeMedianCut);
    if (FAILED(hr))
    {
        conv->lpVtbl->Release(conv);
        scaler->lpVtbl->Release(scaler);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    void *bits = NULL;
    HBITMAP hbmp = CreateBgraDib(tw, th, &bits);
    if (!hbmp)
    {
        conv->lpVtbl->Release(conv);
        scaler->lpVtbl->Release(scaler);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    const UINT stride = (UINT)tw * 4;
    const UINT bytes = stride * (UINT)th;
    hr = conv->lpVtbl->CopyPixels(conv, NULL, stride, bytes, (BYTE *)bits);
    if (FAILED(hr))
    {
        DeleteObject(hbmp);
        conv->lpVtbl->Release(conv);
        scaler->lpVtbl->Release(scaler);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return NULL;
    }

    if (out_w) *out_w = tw;
    if (out_h) *out_h = th;

    conv->lpVtbl->Release(conv);
    scaler->lpVtbl->Release(scaler);
    frame->lpVtbl->Release(frame);
    decoder->lpVtbl->Release(decoder);
    factory->lpVtbl->Release(factory);
    return hbmp;
}

static bool FindFfmpegPath(wchar_t *out, size_t out_cap)
{
    if (!out || out_cap == 0) return false;
    out[0] = 0;

    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
    {
        wchar_t *slash = wcsrchr(exe, L'\\');
        if (slash)
        {
            slash[1] = 0;
            wchar_t candidate[MAX_PATH];
            _snwprintf_s(candidate, MAX_PATH, _TRUNCATE, L"%sffmpeg.exe", exe);
            DWORD attr = GetFileAttributesW(candidate);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
            {
                wcsncpy_s(out, out_cap, candidate, _TRUNCATE);
                return true;
            }
        }
    }

    DWORD r = SearchPathW(NULL, L"ffmpeg.exe", NULL, (DWORD)out_cap, out, NULL);
    if (r > 0 && r < out_cap) return true;

    out[0] = 0;
    return false;
}

static bool RunFfmpegThumbnail(const wchar_t *ffmpeg_path, const wchar_t *video_path, int size, uint8_t *out_bgra, size_t out_bytes)
{
    if (!ffmpeg_path || !ffmpeg_path[0]) return false;
    if (!video_path || !video_path[0]) return false;
    if (!out_bgra || out_bytes < (size_t)size * (size_t)size * 4) return false;

    SECURITY_ATTRIBUTES sa;
    memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE out_read = NULL;
    HANDLE out_write = NULL;
    if (!CreatePipe(&out_read, &out_write, &sa, 0)) return false;
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);

    HANDLE hNul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hNul == INVALID_HANDLE_VALUE) hNul = NULL;

    wchar_t cmd[4096];
    _snwprintf_s(cmd, sizeof(cmd) / sizeof(cmd[0]), _TRUNCATE,
        L"\"%s\" -hide_banner -loglevel error -ss 1 -i \"%s\" -frames:v 1 "
        L"-vf \"scale=%d:%d:force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:color=0x00000000\" "
        L"-f rawvideo -pix_fmt bgra pipe:1",
        ffmpeg_path, video_path, size, size, size, size);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_write;
    si.hStdInput = NULL;
    si.hStdError = hNul ? hNul : out_write;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));

    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(out_write);
    if (hNul) CloseHandle(hNul);

    if (!ok)
    {
        CloseHandle(out_read);
        return false;
    }

    size_t need = (size_t)size * (size_t)size * 4;
    size_t got = 0;
    DWORD start = GetTickCount();
    while (got < need)
    {
        DWORD now = GetTickCount();
        if (now - start > PREVIEW_FFMPEG_TIMEOUT_MS)
        {
            TerminateProcess(pi.hProcess, 1);
            break;
        }

        DWORD avail = 0;
        if (!PeekNamedPipe(out_read, NULL, 0, NULL, &avail, NULL))
        {
            break;
        }

        if (avail == 0)
        {
            DWORD w = WaitForSingleObject(pi.hProcess, 0);
            if (w == WAIT_OBJECT_0) break;
            Sleep(5);
            continue;
        }

        DWORD chunk = 0;
        DWORD to_read = (DWORD)((need - got) > 65536 ? 65536 : (need - got));
        if (!ReadFile(out_read, out_bgra + got, to_read, &chunk, NULL) || chunk == 0)
        {
            break;
        }
        got += (size_t)chunk;
    }

    WaitForSingleObject(pi.hProcess, 200);
    CloseHandle(out_read);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return got == need;
}

static HBITMAP LoadVideoThumb_FFmpeg(const wchar_t *ffmpeg_path, const wchar_t *path, int outSize, int *out_w, int *out_h)
{
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;

    void *bits = NULL;
    HBITMAP hbmp = CreateBgraDib(outSize, outSize, &bits);
    if (!hbmp) return NULL;
    Bgra_Clear(bits, outSize, outSize);

    size_t bytes = (size_t)outSize * (size_t)outSize * 4;
    if (!RunFfmpegThumbnail(ffmpeg_path, path, outSize, (uint8_t *)bits, bytes))
    {
        DeleteObject(hbmp);
        return NULL;
    }

    if (out_w) *out_w = outSize;
    if (out_h) *out_h = outSize;
    return hbmp;
}

static DWORD WINAPI PreviewThreadProc(LPVOID lp)
{
    (void)lp;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool com_ok = SUCCEEDED(hr);

    for (;;)
    {
        EnterCriticalSection(&g_previewCs);
        while (!g_previewQuit && !g_previewHead)
        {
            SleepConditionVariableCS(&g_previewCv, &g_previewCs, INFINITE);
        }
        if (g_previewQuit)
        {
            LeaveCriticalSection(&g_previewCs);
            break;
        }

        PreviewJob *job = g_previewHead;
        if (job)
        {
            g_previewHead = job->next;
            if (!g_previewHead) g_previewTail = NULL;
        }
        LeaveCriticalSection(&g_previewCs);

        if (!job) continue;

        if (job->want_text)
        {
            TextPreviewResult *t = (TextPreviewResult *)calloc(1, sizeof(*t));
            if (t)
            {
                t->item_id = job->item_id;
                t->gen = job->gen;
                t->ok = ReadFilePreviewText(job->path, &t->text);
                if (!PostMessageW(g_previewHwnd, WM_APP_TEXT_PREVIEW_READY, 0, (LPARAM)t))
                {
                    free(t->text);
                    free(t);
                }
            }
        }
        else
        {
            PreviewResult *res = (PreviewResult *)calloc(1, sizeof(*res));
            if (res)
            {
                res->item_id = job->item_id;
                res->gen = job->gen;
                res->kind = job->kind;
                res->ok = false;
                res->bmp = NULL;
                res->w = 0;
                res->h = 0;

                if (!com_ok && job->kind == PREVIEW_KIND_IMAGE)
                {
                }
                else if (job->kind == PREVIEW_KIND_IMAGE)
                {
                    res->bmp = LoadImageThumb_WIC(job->path, PREVIEW_THUMB_SIZE, &res->w, &res->h);
                    res->ok = (res->bmp != NULL);
                }
                else if (job->kind == PREVIEW_KIND_VIDEO)
                {
                    res->bmp = LoadVideoThumb_FFmpeg(g_ffmpegPath, job->path, PREVIEW_THUMB_SIZE, &res->w, &res->h);
                    res->ok = (res->bmp != NULL);
                }

                if (!PostMessageW(g_previewHwnd, WM_APP_PREVIEW_READY, 0, (LPARAM)res))
                {
                    if (res->bmp) DeleteObject(res->bmp);
                    free(res);
                }
            }
        }

        free(job->path);
        free(job);
    }

    if (com_ok) CoUninitialize();
    return 0;
}

bool Preview_Init(HWND hwnd)
{
    g_previewHwnd = hwnd;

    InitializeCriticalSection(&g_previewCs);
    InitializeConditionVariable(&g_previewCv);
    g_previewHead = NULL;
    g_previewTail = NULL;
    g_previewQuit = false;

    g_haveFfmpeg = FindFfmpegPath(g_ffmpegPath, sizeof(g_ffmpegPath) / sizeof(g_ffmpegPath[0]));
    if (!g_haveFfmpeg) g_ffmpegPath[0] = 0;

    g_previewThread = CreateThread(NULL, 0, PreviewThreadProc, NULL, 0, NULL);
    if (!g_previewThread)
    {
        DeleteCriticalSection(&g_previewCs);
        return false;
    }
    return true;
}

void Preview_Shutdown(void)
{
    if (g_previewThread)
    {
        EnterCriticalSection(&g_previewCs);
        g_previewQuit = true;
        WakeAllConditionVariable(&g_previewCv);
        LeaveCriticalSection(&g_previewCs);

        WaitForSingleObject(g_previewThread, INFINITE);
        CloseHandle(g_previewThread);
        g_previewThread = NULL;
    }

    EnterCriticalSection(&g_previewCs);
    PreviewJob *j = g_previewHead;
    g_previewHead = NULL;
    g_previewTail = NULL;
    LeaveCriticalSection(&g_previewCs);

    while (j)
    {
        PreviewJob *next = j->next;
        free(j->path);
        free(j);
        j = next;
    }

    DeleteCriticalSection(&g_previewCs);
    g_previewHwnd = NULL;
}

void Preview_RequestForItem(AppState *s, int index)
{
    if (!s) return;
    if (index < 0 || (size_t)index >= s->items_len) return;

    DropItem *it = &s->items[index];
    if (it->type != ITEM_FILE) return;
    if (!it->path || !it->path[0]) return;

    PreviewKind kind = PreviewKind_FromPath(it->path);
    if (kind == PREVIEW_KIND_NONE)
    {
        if (!Path_IsTextLike(it->path)) return;
        if (it->file_text_state == PREVIEW_STATE_READY) return;

        it->file_text_gen++;
        free(it->file_text_preview);
        it->file_text_preview = NULL;

        wchar_t *text = NULL;
        bool ok = ReadFilePreviewText(it->path, &text);
        if (ok && text)
        {
            it->file_text_preview = text;
            it->file_text_state = PREVIEW_STATE_READY;
        }
        else
        {
            free(text);
            it->file_text_state = PREVIEW_STATE_FAILED;
        }

        if (g_previewHwnd) InvalidateRect(g_previewHwnd, NULL, FALSE);
        return;
    }
    if (kind == PREVIEW_KIND_VIDEO && !g_haveFfmpeg)
    {
        it->preview.kind = PREVIEW_KIND_VIDEO;
        it->preview.state = PREVIEW_STATE_FAILED;
        return;
    }

    if (it->preview.state == PREVIEW_STATE_PENDING || it->preview.state == PREVIEW_STATE_READY)
    {
        return;
    }

    it->preview.kind = kind;
    it->preview.state = PREVIEW_STATE_PENDING;
    it->preview.gen++;
    uint32_t gen = it->preview.gen;

    PreviewJob *job = (PreviewJob *)calloc(1, sizeof(*job));
    if (!job)
    {
        it->preview.state = PREVIEW_STATE_FAILED;
        return;
    }
    job->path = WStr_Dup(it->path);
    if (!job->path)
    {
        free(job);
        it->preview.state = PREVIEW_STATE_FAILED;
        return;
    }
    job->item_id = it->id;
    job->gen = gen;
    job->kind = kind;
    job->want_text = false;

    EnterCriticalSection(&g_previewCs);
    if (g_previewTail) g_previewTail->next = job;
    else g_previewHead = job;
    g_previewTail = job;
    WakeConditionVariable(&g_previewCv);
    LeaveCriticalSection(&g_previewCs);
}
